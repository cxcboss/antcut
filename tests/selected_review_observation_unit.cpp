// Synthetic pure selected-observation receipt specification, unregistered.
// No actual helper, transport receipt, user authorization or provider call.
#define main selected_review_frame_fixture_main
#include "selected_review_frame_process_actual.cpp"
#undef main
#include "selectedreviewobservation.h"
namespace O=SelectedReviewObservation;
namespace A=SelectedReviewAcquisition;
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"fixture directory");
        const auto source=QDir(QFileInfo(tmp.path()).canonicalFilePath()).filePath("synthetic.mp4");
        {QFile f(source);require(f.open(QIODevice::WriteOnly)&&f.write("mock source only")==16,"synthetic local file");}
        const QString digest=fileHash(source),profile(64,'a'),binding(64,'b'),receipt(64,'c'),record(64,'d'),post(64,'e'),route(64,'f'),model(64,'1'),authorization(64,'2'),transport(64,'3');
        A::Selection selection;selection.valid=true;selection.project="private-project";selection.job="private-job";selection.owner="private-owner";selection.step="private-step";
        selection.bindingHash=binding;selection.nativeReceiptHash=receipt;selection.recordHash=record;selection.postProof=post;selection.revision=2;selection.epoch=1;
        selection.groups={{"private-clip-0","private-asset-0",digest,profile,1000,3000,1,100,{{1000,1500,1200}}},
                          {"private-clip-1","private-asset-1",digest,profile,1000,3000,1,100,{{1000,1500,1200}}}};
        QList<A::Capture> captures;
        for(const auto&g:selection.groups){const R::Batch batch{source,g.begin,g.end,g.cells};const auto parsed=R::parse(batch,data(response(R::request(batch))));
            require(parsed.valid&&parsed.points.size()==1&&parsed.points.first().exact,"actual synthetic JPEG parser");captures.append({g.clip,g.asset,g.digest,parsed.points.first()});}
        O::Permit permit;permit.project=selection.project;permit.job=selection.job;permit.owner=selection.owner;permit.step=selection.step;
        permit.bindingHash=binding;permit.nativeReceiptHash=receipt;permit.recordHash=record;permit.postProof=post;permit.routeHash=route;permit.modelHash=model;permit.authorizationHash=authorization;
        permit.scopeHash=O::scopeHash(selection);permit.purpose="selected_review_observation";permit.epoch=1;permit.additionalFrames=2;permit.explicitlyAuthorized=true;
        const auto permitJson=O::permitIdentity(permit);const QString nonce="d0123456789abcdef0123456789abcdef";
        bool live=true,transportLive=true;auto current=[&](const QJsonObject&p){return live&&p==permitJson;};
        auto captureCurrent=[](const A::Capture&){return true;}; // synthetic shape only
        auto prepare=[&](O::Frozen&f){return f.prepare(selection,permit,captures,nonce,{source},current,captureCurrent);};
        qunsetenv(O::flag);{O::Frozen f;require(!prepare(f),"default off");}
        qputenv(O::flag,"1");
        {O::Frozen f;auto denied=permit;denied.explicitlyAuthorized=false;require(!f.prepare(selection,denied,captures,nonce,{},current,captureCurrent),"explicit new consent required");}
        {O::Frozen f;auto denied=permit;denied.additionalFrames=1;require(!f.prepare(selection,denied,captures,nonce,{},[](const QJsonObject&){return true;},captureCurrent),"whole budget rejects no truncation");}
        {O::Frozen f;auto wrong=selection;wrong.groups[0].cells[0].target=1300;require(!f.prepare(wrong,permit,captures,nonce,{},current,captureCurrent),"authorized exact capture scope cannot be broadened");}
        {O::Frozen f;auto bad=captures;bad[0].sourceDigest=profile;require(!f.prepare(selection,permit,bad,nonce,{},current,captureCurrent),"foreign source denied");}
        {O::Frozen f;auto bad=captures;bad[0].point.pixelHash=profile;require(!f.prepare(selection,permit,bad,nonce,{},current,captureCurrent),"different decoded pixels denied");}
        // Inject inert APP and COM bytes, including embedded SOI/EOI inside
        // a stripped metadata payload. Coding/entropy bytes must be exactly
        // the same as the unmodified synthetic image, with no re-encoding.
        auto metadataCapture=captures;
        const auto rawBase=O::sanitizeCapture(captures[0].point);require(rawBase&&O::cleanJpeg(rawBase->bytes),"base transport clean");
        const auto marker=[](uchar code,QByteArray body){QByteArray b;b.append(char(0xff));b.append(char(code));
            const auto len=body.size()+2;b.append(char(len>>8));b.append(char(len&0xff));b+=body;return b;};
        const QByteArray privateMetadata="fixture-private-hidden-text";
        auto &embedded=metadataCapture[0].point;
        embedded.jpeg.insert(2,marker(0xe1,"opaque APP1")+marker(0xe2,"opaque APP2")+marker(0xed,"opaque APP13")+
            marker(0xfe,privateMetadata+QByteArray::fromHex("ffd8ffd9")));
        embedded.jpegHash=R::sha(embedded.jpeg);
        const auto stripped=O::sanitizeCapture(embedded);
        require(stripped&&O::cleanJpeg(stripped->bytes)&&stripped->bytes==rawBase->bytes&&stripped->jpegHash==rawBase->jpegHash&&
            stripped->jpegHash!=embedded.jpegHash&&!stripped->bytes.contains(privateMetadata)&&!O::cleanJpeg(embedded.jpeg),"APP/COM stripped, exact coding stream and RGB identity retained");
        for(const auto&badBytes:{embedded.jpeg+QByteArray::fromHex("ffd9"),embedded.jpeg+embedded.jpeg,
            QByteArray::fromHex("ffd8ffd8")+embedded.jpeg.mid(2),embedded.jpeg.left(embedded.jpeg.size()-2),
            embedded.jpeg.left(2)+QByteArray::fromHex("ffe1ffff")+embedded.jpeg.mid(2)}){
            auto bad=embedded;bad.jpeg=badBytes;bad.jpegHash=R::sha(bad.jpeg);require(!O::sanitizeCapture(bad),"malformed/trailing/multiple structural JPEG denied");
        }
        {auto bad=embedded;bad.dimensions=QSize(1,1);require(!O::sanitizeCapture(bad),"changed geometry denied");}
        {auto bad=embedded;bad.pixelHash=profile;require(!O::sanitizeCapture(bad),"exact canonical decoded RGB mismatch denied");}
        // Deliberately attach a different valid color-space profile to an
        // independently encoded midtone image. Exact canonical bytes are
        // not enough if color-managed presentation would change.
        {QImage im(24,16,QImage::Format_RGB888);im.fill(QColor(210,75,90));QByteArray jpeg;QBuffer buffer(&jpeg);
            require(buffer.open(QIODevice::WriteOnly)&&im.save(&buffer,"JPEG",80),"synthetic color test JPEG");buffer.close();
            const auto icc=QColorSpace(QColorSpace::DisplayP3).iccProfile();require(!icc.isEmpty()&&icc.size()<65000,"synthetic non-sRGB ICC profile");
            jpeg.insert(2,marker(0xe2,QByteArray("ICC_PROFILE\0",12)+QByteArray::fromHex("0101")+icc));
            const auto identity=O::decodedIdentity(jpeg);require(identity.has_value(),"raw ICC image canonical decode");
            R::Point p=embedded;p.jpeg=jpeg;p.jpegHash=R::sha(jpeg);p.pixelHash=identity->rgbHash;p.dimensions=identity->dimensions;
            bool declared=false;const auto coding=O::jpegRewrite(jpeg,true,&declared);require(declared&&O::cleanJpeg(coding),"ICC declared and removed structurally");
            const auto managed=O::decodedIdentity(jpeg,true,true),managedStripped=O::decodedIdentity(coding,true);
            require(!managed||!managedStripped||managed->rgbHash!=managedStripped->rgbHash,"independent managed-color mismatch or unknown");
            require(!O::sanitizeCapture(p),"ICC visual change/unknown not silently accepted");}
        {O::Frozen f;auto bad=captures;bad[0].point.pts=1201;require(!f.prepare(selection,permit,bad,nonce,{},current,captureCurrent),"clock not representable in sealed profile");}
        {O::Frozen f;require(!f.prepare(selection,permit,captures,nonce,{},current,[](const A::Capture&){return false;}),"capture host proof required");}
        auto returned=[&](const QJsonObject&payload){QJsonArray rows;for(auto v:payload.value("frames").toArray())rows.append(QJsonObject{
                {"frameId",v.toObject().value("frameId")},{"scene","red square"},{"events",QJsonArray{"visible red"}},
                {"visibleText",QJsonArray{QJsonObject{{"text","sample"},{"role","sign"},{"box",QJsonValue::Null},{"uncertain",false}}}}});return QJsonObject{{"frames",rows}};};
        auto transportCheck=[&](const QJsonObject&proof,const QJsonObject&payload,const QByteArray&raw){return transportLive&&proof.value("routeHash")==route&&
            proof.value("modelHash")==model&&proof.value("permitHash")==O::C::hash(permitJson)&&proof.value("requestHash")==R::sha(data(payload))&&
            proof.value("responseHash")==R::sha(raw)&&proof.value("transportReceiptHash")==transport;};
        {O::Frozen f;require(prepare(f),"valid frozen synthetic selection");require(f.currentRecords().isEmpty(),"capture alone has no semantic receipt");
            const auto payload=f.takePayload();require(R::keys(payload,{"version","coverage","frames"})&&payload.value("frames").toArray().size()==2,"exact opaque payload");
            for(auto v:payload.value("frames").toArray())require(R::keys(v.toObject(),{"frameId","sampleMs","timestamp","jpegBase64"})&&O::cleanJpeg(QByteArray::fromBase64(v.toObject().value("jpegBase64").toString().toLatin1())),"only opaque time and metadata-free JPEG");
            const auto bytes=data(payload);for(auto m:{source,selection.project,selection.job,selection.owner,selection.step,digest,profile,binding,receipt,record,post,route,model,authorization,permit.scopeHash})require(!bytes.contains(m.toUtf8()),"no private metadata egress");
            require(f.takePayload().isEmpty(),"one dispatch");const auto raw=data(returned(payload));
            require(f.seal(raw,transport,[&](const QJsonObject&p){return transportCheck(p,payload,raw);}),"exact synthetic response receipt");
            const auto rows=f.currentRecords();require(rows.size()==2,"two exact semantic observations");
            for(auto r:rows){require(f.verifiedPoint(r.clip,r.point)&&r.point.value("observationReceipt")==O::C::hash(r.privateReceipt)&&
                    r.point.value("timestamp").toObject().value("pts")==120&&r.privateReceipt.value("rawTimestamp").toObject().value("pts")==1200&&
                    r.privateReceipt.value("rawJpegHash")==captures[0].point.jpegHash&&r.privateReceipt.value("transportJpegHash")==rawBase->jpegHash&&
                    r.privateReceipt.value("representation")=="jpeg_metadata_stripped_rgb_exact_v1"&&
                    r.privateReceipt.value("continuousActionVerified")==false&&r.privateReceipt.value("creativeGoalVerified")==false,"exact normalization and private receipt only");
                auto mutate=r.point;mutate["sampleMs"]=1201;require(!f.verifiedPoint(r.clip,mutate),"mutation cannot qualify");}
            require(!f.seal(raw,transport,[](const QJsonObject&){return true;}),"no second response receipt");
            transportLive=false;require(f.currentRecords().isEmpty(),"withdrawn actual transport");transportLive=true;require(f.currentRecords().isEmpty(),"observed revocation never revived");}
        {O::Frozen f;require(f.prepare(selection,permit,metadataCapture,nonce,{source},current,captureCurrent),"actual metadata-bearing selected capture sanitized");
            const auto payload=f.takePayload();const auto firstWire=payload.value("frames").toArray().first().toObject();
            const auto delivered=QByteArray::fromBase64(firstWire.value("jpegBase64").toString().toLatin1());
            require(delivered==stripped->bytes&&R::sha(delivered)==stripped->jpegHash,"exact sanitized representation delivered");
            const auto raw=data(returned(payload));require(f.seal(raw,transport,[&](const QJsonObject&p){return transportCheck(p,payload,raw);}),"selected response binds sanitized upload");
            const auto privateReceipt=f.currentRecords().first().privateReceipt;
            require(privateReceipt.value("rawJpegHash")==embedded.jpegHash&&privateReceipt.value("transportJpegHash")==stripped->jpegHash&&privateReceipt.value("pixelHash")==embedded.pixelHash&&
                privateReceipt.value("rawTimestamp").toObject().value("pts")==embedded.pts,"raw and sanitized SHA plus exact RGB/PTS independently linked");}
        for(const auto&mode:{QString("duplicate"),QString("unknown-id"),QString("extra-command"),QString("bad-text"),QString("private-leak"),QString("raw-key-duplicate"),QString("transport-denied")}){
            O::Frozen f;require(prepare(f),"fixture prepare");const auto payload=f.takePayload();auto body=returned(payload);auto rows=body.value("frames").toArray();auto first=rows.first().toObject();
            if(mode=="duplicate")rows[1]=first;
            if(mode=="unknown-id")first["frameId"]="unassigned";
            if(mode=="extra-command")first["commands"]=QJsonArray{};
            if(mode=="private-leak")first["scene"]=source;
            if(mode=="bad-text"){auto ts=first.value("visibleText").toArray();auto t=ts.first().toObject();t["uncertain"]=1;ts[0]=t;first["visibleText"]=ts;}
            rows[0]=first;body["frames"]=rows;auto raw=data(body);
            if(mode=="raw-key-duplicate")raw.replace("\"scene\":\"red square\"","\"scene\":\"red square\",\"sc\\u0065ne\":\"red square\"");
            require(!f.seal(raw,transport,[&](const QJsonObject&p){return mode!="transport-denied"&&transportCheck(p,payload,raw);})&&f.currentRecords().isEmpty(),"invalid transport/observation denied atomically");
        }
        {O::Frozen f;require(prepare(f),"prepare before withdrawal");live=false;require(f.takePayload().isEmpty(),"withdrawn consent no egress");live=true;require(f.takePayload().isEmpty(),"no restored dispatch");}
        {O::Frozen f;require(prepare(f),"prepare unknown observations");const auto payload=f.takePayload();QJsonArray rows;for(auto v:payload.value("frames").toArray())rows.append(QJsonObject{{"frameId",v.toObject().value("frameId")},{"scene",""},{"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
            const auto raw=data({{"frames",rows}});require(f.seal(raw,transport,[&](const QJsonObject&p){return transportCheck(p,payload,raw);})&&f.currentRecords().isEmpty(),"honest empty semantic observations fill no cell");}
        {O::Frozen f;auto missing=captures;auto cell=missing[0].point.cell;missing[0].point=R::Point{};missing[0].point.cell=cell;
            require(f.prepare(selection,permit,missing,nonce,{source},current,captureCurrent),"missing cell not fabricated");
            const auto payload=f.takePayload();require(payload.value("frames").toArray().size()==1,"only actual exact image sent");const auto raw=data(returned(payload));
            require(f.seal(raw,transport,[&](const QJsonObject&p){return transportCheck(p,payload,raw);})&&f.currentRecords().size()==1&&f.currentRecords().first().clip==selection.groups[1].clip,"missing cell stays unknown");}
        qunsetenv(O::flag);return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
