//! Exact v1 canonical JSON equality/hash without cloning the entire Value.
//! Do not change the canonical format: the host's existing receipts use it.
use serde::ser::{Serialize, SerializeMap, SerializeSeq, Serializer};
use serde_json::{Number, Value};
use sha2::{Digest, Sha256};
use std::{io::{self, BufWriter, Write}};

fn as_exact_i64(n: &Number) -> Option<i64> {
    // Match numeric_canonical (including negative zero and the exact boundary).
    if !n.is_f64() { return None; }
    let f = n.as_f64()?;
    (f.fract() == 0.0 && f.abs() <= 9_007_199_254_740_992.0).then(|| f as i64)
}
fn excluded(key: &str, root: bool) -> bool {
    root && matches!(key, "openedAt" | "updatedAt")
}
struct Canon<'a> { value: &'a Value, root: bool }
impl Serialize for Canon<'_> {
    fn serialize<S: Serializer>(&self, serializer: S) -> Result<S::Ok,S::Error> {
        match self.value {
            Value::Number(n) => {
                if let Some(x)=as_exact_i64(n) { serializer.serialize_i64(x) } else { n.serialize(serializer) }
            }
            Value::Array(items) => {
                let mut out=serializer.serialize_seq(Some(items.len()))?;
                for item in items { out.serialize_element(&Canon { value:item, root:false })?; }
                out.end()
            }
            Value::Object(fields) => {
                let mut out=serializer.serialize_map(Some(fields.iter().filter(|(k,_)| !excluded(k,self.root)).count()))?;
                for (key,item) in fields {
                    if !excluded(key,self.root) { out.serialize_entry(key,&Canon { value:item, root:false })?; }
                }
                out.end()
            }
            _ => self.value.serialize(serializer)
        }
    }
}
struct HashSink(Sha256);
impl Write for HashSink {
    fn write(&mut self,bytes:&[u8])->io::Result<usize> { self.0.update(bytes); Ok(bytes.len()) }
    fn flush(&mut self)->io::Result<()> { Ok(()) }
}
pub(crate) fn fingerprint(value:&Value)->String {
    let mut writer=BufWriter::with_capacity(32768, HashSink(Sha256::new()));
    serde_json::to_writer(&mut writer, &Canon { value,root:true }).expect("Value serializable");
    writer.flush().expect("HashSink infallible");
    format!("{:x}",writer.get_ref().0.clone().finalize())
}
fn normalized_number(a:&Number,b:&Number)->bool {
    let ax=as_exact_i64(a).map(Number::from);
    let bx=as_exact_i64(b).map(Number::from);
    ax.as_ref().unwrap_or(a)==bx.as_ref().unwrap_or(b)
}
fn eq(a:&Value,b:&Value,root:bool)->bool {
    match (a,b) {
        (Value::Number(x),Value::Number(y))=>normalized_number(x,y),
        (Value::Array(x),Value::Array(y)) => x.len()==y.len()&&x.iter().zip(y).all(|(i,j)|eq(i,j,false)),
        (Value::Object(x),Value::Object(y))=>{
            let mut i=x.iter().filter(|(k,_)|!excluded(k,root));
            let mut j=y.iter().filter(|(k,_)|!excluded(k,root));
            loop {
                match (i.next(),j.next()) {
                    (Some((kx,vx)),Some((ky,vy))) if kx==ky&&eq(vx,vy,false)=>{},
                    (None,None)=>return true,
                    _=>return false,
                }
            }
        }
        _=>a==b,
    }
}
pub(crate) fn equal(a:&Value,b:&Value)->bool { eq(a,b,false) }
pub(crate) fn semantic_equal(a:&Value,b:&Value)->bool { eq(a,b,true) }

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{semantic_doc,numeric_canonical};
    use serde_json::json;
    #[test]
    fn exact_existing_format_regression() {
        let mut vals=vec![
            json!({"openedAt":"ignored","updatedAt":"ignored too","x":{"openedAt":"preserve","updatedAt":null},"array":[1.0,-0.0,0,-1.0,"甲😀\u{2028}\n\"\\"]}),
            json!({"a":9007199254740992.0,"b":9007199254740994.0,"c":-9007199254740992.0,"d":1e-300,"e":18446744073709551615u64,"f":-9223372036854775808i64}),
            json!({"z":null,"a":1,"s":"中","o":{"x":2.0,"b":"\u{0000}"}}),json!(null),json!(3.0),json!([null,{},-0.0]),
        ];
        let mut seed=0xabcde_u64;
        for i in 0..512 {
            seed=seed.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407);
            vals.push(json!({"revision":i,"tags":[seed,(seed as i64), (seed%10000) as f64, ((seed%10000) as f64)/3.0,
                {"openedAt":"nested","updatedAt":seed,"nil":null}],"openedAt":"root","updatedAt":i,"text":format!("混合-😀-{seed}")}));
        }
        for v in &vals {
            let old=format!("{:x}",Sha256::digest(serde_json::to_vec(&semantic_doc(v)).unwrap()));
            assert_eq!(fingerprint(v),old);
            let mut normalized=v.clone();numeric_canonical(&mut normalized);
            assert!(equal(v,&normalized));
        }
        for a in &vals[..25] { for b in &vals[..25] {
            let mut x=a.clone(); let mut y=b.clone();numeric_canonical(&mut x);numeric_canonical(&mut y);
            assert_eq!(equal(a,b),x==y);assert_eq!(semantic_equal(a,b),semantic_doc(a)==semantic_doc(b));
        }}
        let a=json!({"clips":[{"id":"x","value":null}],"openedAt":1});
        let mut b=a.clone();b["openedAt"]=json!(2.0);
        assert!(semantic_equal(&a,&b));assert_eq!(fingerprint(&a),fingerprint(&b));
        b["clips"][0].as_object_mut().unwrap().remove("value");
        assert!(!semantic_equal(&a,&b));assert_ne!(fingerprint(&a),fingerprint(&b));
    }
}
