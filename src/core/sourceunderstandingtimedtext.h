#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QList>
#include <QString>
#include <algorithm>
#include <functional>
#include <optional>
#include <utility>

// Host-private authored source evidence. This is independent of Edit::subtitle,
// native import's permissive parser, ASR, visual OCR, and media duration.
// Never treat authored text as instructions or use this module to edit a draft.
// A host must supply an immutable staged byte snapshot and enforce the explicit
// imported SRT row identity, consent, current physical source bytes, lease and
// generation on every freshness check, including immediately before publish.
// This pure module neither opens files nor sends evidence to a model.
namespace AuthoredTimedText {
inline constexpr qsizetype maxFileBytes=4*1024*1024;
inline constexpr qsizetype maxCueBytes=16*1024;
inline constexpr qsizetype maxCues=10000;
inline constexpr qsizetype maxLines=200000;
inline constexpr qsizetype maxCueLines=128;
inline constexpr qint64 maxClockMs=359999999; // 99:59:59,999 (not media duration)
inline constexpr qsizetype maxLexicalUnits=1024;

enum class Currentness { Current, Stale, Cancelled };
enum class Status { Ok, PartialContext, InvalidScope, DigestMismatch, Stale, Cancelled,
                    Malformed, UnsupportedEncoding, LimitExceeded };
struct Binding {
    QString projectId, assetId, rowId;
    quint64 epoch=0;
    QByteArray expectedSha256; // exactly 32 binary bytes, host-owned
    bool operator==(const Binding&o) const {
        return projectId==o.projectId&&assetId==o.assetId&&rowId==o.rowId&&
            epoch==o.epoch&&expectedSha256==o.expectedSha256;
    }
};
using Freshness=std::function<Currentness(const Binding&)>;
struct Interval {qint64 start=0,end=0;}; // source-file clock, half-open
struct Cue {
    qsizetype ordinal=0; // receipt-scoped identity, not a timeline caption id
    quint64 authoredIndex=0;
    Interval interval;
    QString literal; // only newline normalization, no markup evaluation
    qsizetype byteBegin=0,byteEnd=0; // [index line start,last literal line end), original bytes
};
struct Request {
    Interval allowed,requested; // host-granted full context, requested search/range
    QString lexical; // empty means range; exact case-sensitive literal substring otherwise
};
// Host-owned authorization must qualify the exact requested and allowed scopes,
// current source binding, and local turn/generation on each invocation. A
// current asset alone never authorizes a model-selected query.
using QueryAuthority=std::function<Status(const Binding&,const Request&)>;
struct QueryResult {
    Status status=Status::InvalidScope;
    QList<Cue> cues; // original authored order
    bool overlapPresent=false; // positive overlap among delivered cues only
};
class Receipt;
struct ParseResult;
inline ParseResult parse(const QByteArray&,const Binding&,const Freshness&);
inline QueryResult query(const Receipt&,const Binding&,const Request&,const QueryAuthority&);

class Receipt {
public:
    Receipt(const Receipt&)=default;
    Receipt(Receipt&&)=default;
    Receipt&operator=(const Receipt&)=default;
    Receipt&operator=(Receipt&&)=default;
    static QString schema(){return QStringLiteral("authored_timed_text_v1");}
    qint64 maxCueEndMs() const{return maxEnd_;}
    qsizetype cueCount() const{return cues_.size();}
    // The binding and cue bytes are private; only a binding-current query
    // can observe cues. No model-facing projection or pairing is provided.
private:
    Receipt(Binding b,QList<Cue> cues,qint64 end):binding_(std::move(b)),cues_(std::move(cues)),maxEnd_(end){}
    Binding binding_;
    QList<Cue> cues_;
    qint64 maxEnd_=0;
    friend ParseResult parse(const QByteArray&,const Binding&,const Freshness&);
    friend QueryResult query(const Receipt&,const Binding&,const Request&,const QueryAuthority&);
};
struct ParseResult {Status status=Status::InvalidScope;std::optional<Receipt> receipt;};

namespace Detail {
inline bool validId(const QString&s){return !s.isEmpty()&&s.size()<=512&&!s.contains(QChar(0));}
inline bool validBinding(const Binding&b){
    return validId(b.projectId)&&validId(b.assetId)&&validId(b.rowId)&&b.expectedSha256.size()==32;
}
inline Status current(const Binding&b,const Freshness&f){
    if(!f||!validBinding(b))return Status::InvalidScope;
    switch(f(b)){
    case Currentness::Current:return Status::Ok;
    case Currentness::Cancelled:return Status::Cancelled;
    case Currentness::Stale:return Status::Stale;
    }
    return Status::InvalidScope;
}
inline bool digit(char c){return c>='0'&&c<='9';}
inline int digitAt(const QByteArray&v,qsizetype i){return v.at(i)-'0';}
inline bool decimalIndex(const QByteArray&v,quint64&value){
    // Positive, canonical decimal, intentionally bounded. Sparse increasing
    // numbering allowed; repeated or backward numbers are ambiguous.
    if(v.isEmpty()||v.size()>9||v.at(0)=='0')return false;
    value=0;
    for(char c:v){if(!digit(c))return false;value=value*10+quint64(c-'0');}
    return true;
}
inline bool timeAt(const QByteArray&v,qsizetype i,qint64&ms){
    for(int j:{0,1,3,4,6,7,9,10,11})if(!digit(v.at(i+j)))return false;
    if(v.at(i+2)!=':'||v.at(i+5)!=':'||v.at(i+8)!=',')return false;
    const auto h=10*digitAt(v,i)+digitAt(v,i+1);
    const auto m=10*digitAt(v,i+3)+digitAt(v,i+4);
    const auto s=10*digitAt(v,i+6)+digitAt(v,i+7);
    if(m>=60||s>=60)return false;
    ms=((qint64(h)*60+m)*60+s)*1000+100*digitAt(v,i+9)+10*digitAt(v,i+10)+digitAt(v,i+11);
    return true;
}
inline bool timing(const QByteArray&v,Interval&out){
    return v.size()==29&&v.mid(12,5)==" --> "&&timeAt(v,0,out.start)&&timeAt(v,17,out.end)&&
        out.start<out.end&&out.end<=maxClockMs;
}
// Independently validate RFC 3629 scalar encoding; QString::fromUtf8 alone
// can silently replace corrupt bytes. A leading UTF8 BOM is removed before
// this check, interior BOM and unsafe invisible controls are unsupported.
inline bool validUtf8(const QByteArray&v,qsizetype start){
    const auto *p=reinterpret_cast<const unsigned char*>(v.constData());
    for(qsizetype i=start;i<v.size();){
        unsigned int cp=p[i++],minimum=0;int extra=0;
        if(cp<=0x7f){}
        else if(cp>=0xc2&&cp<=0xdf){cp&=0x1f;extra=1;minimum=0x80;}
        else if(cp>=0xe0&&cp<=0xef){cp&=0x0f;extra=2;minimum=0x800;}
        else if(cp>=0xf0&&cp<=0xf4){cp&=0x07;extra=3;minimum=0x10000;}
        else return false;
        if(extra>v.size()-i)return false;
        for(int j=0;j<extra;++j){const auto c=p[i++];if((c&0xc0)!=0x80)return false;cp=(cp<<6)|(c&0x3f);}
        if(cp<minimum||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff)||
           (cp<0x20&&cp!=9&&cp!=10&&cp!=13)||(cp>=0x7f&&cp<=0x9f)||
           cp==0xfeff||cp==0x2028||cp==0x2029||(cp>=0x202a&&cp<=0x202e)||
           (cp>=0x2066&&cp<=0x2069)||
           (cp>=0xfdd0&&cp<=0xfdef)||(cp&0xffff)==0xfffe||(cp&0xffff)==0xffff)return false;
    }
    return true;
}
struct Line{qsizetype begin=0,end=0;};
inline QByteArray lineBytes(const QByteArray&v,Line l){return v.mid(l.begin,l.end-l.begin);}
inline bool validInterval(Interval r){return r.start>=0&&r.start<r.end&&r.end<=maxClockMs;}
inline bool contains(Interval a,Interval b){return a.start<=b.start&&b.end<=a.end;}
inline bool intersects(Interval a,Interval b){return a.start<b.end&&b.start<a.end;}
inline Status authorized(const Binding&b,const Request&r,const QueryAuthority&a){
    if(!a||!validBinding(b))return Status::InvalidScope;
    const auto status=a(b,r);
    return status==Status::Ok||status==Status::Stale||status==Status::Cancelled?status:Status::InvalidScope;
}
inline bool overlap(const QList<Cue>&cues){
    QList<Interval> ordered;ordered.reserve(cues.size());
    for(const auto&c:cues)ordered.append(c.interval);
    std::sort(ordered.begin(),ordered.end(),[](Interval a,Interval b){return a.start<b.start;});
    qint64 end=0;
    for(const auto&r:ordered){if(r.start<end)return true;end=qMax(end,r.end);}
    return false;
}
}

inline ParseResult parse(const QByteArray&staged,const Binding&binding,const Freshness&fresh){
    using namespace Detail;
    const Binding b=binding;
    if(auto status=current(b,fresh);status!=Status::Ok)return {status,{}};
    if(staged.size()>maxFileBytes)return {Status::LimitExceeded,{}};
    if(staged.isEmpty())return {Status::Malformed,{}};
    // Force an owned copy even for QByteArray::fromRawData.
    const QByteArray bytes(staged.constData(),staged.size());
    if(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256)!=b.expectedSha256)return {Status::DigestMismatch,{}};
    const qsizetype start=bytes.startsWith("\xef\xbb\xbf")?3:0;
    if(!validUtf8(bytes,start))return {Status::UnsupportedEncoding,{}};
    QList<Line> lines;
    for(qsizetype at=start;at<bytes.size();){
        if(lines.size()>=maxLines)return {Status::LimitExceeded,{}};
        if(auto lf=bytes.indexOf('\n',at);lf>=0){
            auto end=lf;
            if(end>at&&bytes.at(end-1)=='\r')--end;
            if(end-at>maxCueBytes)return {Status::LimitExceeded,{}};
            if(bytes.mid(at,end-at).contains('\r'))return {Status::Malformed,{}};
            lines.append({at,end});at=lf+1;
        }else{
            const auto end=bytes.size();
            if(end-at>maxCueBytes)return {Status::LimitExceeded,{}};
            if(bytes.mid(at,end-at).contains('\r'))return {Status::Malformed,{}};
            lines.append({at,end});break;
        }
    }
    QList<Cue> cues;
    quint64 previousIndex=0;
    qint64 endMs=0;
    qsizetype i=0;
    while(i<lines.size()){
        if(auto status=current(b,fresh);status!=Status::Ok)return {status,{}};
        if(cues.size()>=maxCues)return {Status::LimitExceeded,{}};
        if(lines.size()-i<3)return {Status::Malformed,{}};
        Cue cue;cue.ordinal=cues.size()+1;cue.byteBegin=lines[i].begin;
        if(!decimalIndex(lineBytes(bytes,lines[i]),cue.authoredIndex)||
           cue.authoredIndex<=previousIndex||
           !timing(lineBytes(bytes,lines[i+1]),cue.interval))return {Status::Malformed,{}};
        previousIndex=cue.authoredIndex;i+=2;
        qsizetype literalBytes=0,literalLines=0;
        while(i<lines.size()&&lines[i].begin<lines[i].end){
            const auto line=lineBytes(bytes,lines[i]);
            const auto literal=QString::fromUtf8(line);
            if(literal.trimmed().isEmpty())return {Status::Malformed,{}};
            // Never swallow a missing cue separator as authored literal.
            // Timestamp-looking text is intentionally unsupported in v1.
            if(!line.isEmpty()&&digit(line[0])&&line.contains(':')&&line.contains("-->"))
                return {Status::Malformed,{}};
            if(++literalLines>maxCueLines)return {Status::LimitExceeded,{}};
            literalBytes+=line.size()+(literalLines>1?1:0);
            if(literalBytes>maxCueBytes)return {Status::LimitExceeded,{}};
            if(literalLines>1)cue.literal.append(QLatin1Char('\n'));
            cue.literal.append(literal);cue.byteEnd=lines[i].end;++i;
        }
        if(!literalLines)return {Status::Malformed,{}};
        endMs=qMax(endMs,cue.interval.end);
        cues.append(std::move(cue));
        // One empty line between blocks. Trailing blank lines are harmless,
        // but multiple inter-block separators are unsupported.
        if(i<lines.size()){
            ++i;
            if(i<lines.size()&&lines[i].begin==lines[i].end){
                while(i<lines.size()&&lines[i].begin==lines[i].end)++i;
                if(i<lines.size())return {Status::Malformed,{}};
            }
        }
    }
    if(cues.isEmpty())return {Status::Malformed,{}};
    if(auto status=current(b,fresh);status!=Status::Ok)return {status,{}};
    return {Status::Ok,Receipt(b,std::move(cues),endMs)};
}

inline QueryResult query(const Receipt&r,const Binding&candidate,const Request&request,const QueryAuthority&authority){
    using namespace Detail;
    const Binding b=candidate;
    const Request req=request;
    if(!(r.binding_==b)||!validInterval(req.allowed)||!validInterval(req.requested)||
       !contains(req.allowed,req.requested)||req.lexical.size()>maxLexicalUnits||req.lexical.contains(QChar(0)))
        return {Status::InvalidScope,{},false};
    if(auto status=authorized(b,req,authority);status!=Status::Ok)return {status,{},false};
    QueryResult result{Status::Ok,{},false};
    for(const auto &cue:r.cues_){
        if(!intersects(req.requested,cue.interval))continue;
        if(!contains(req.allowed,cue.interval)){result.status=Status::PartialContext;continue;}
        if(req.lexical.isEmpty()||cue.literal.contains(req.lexical,Qt::CaseSensitive))result.cues.append(cue);
    }
    result.overlapPresent=overlap(result.cues);
    if(auto status=authorized(b,req,authority);status!=Status::Ok)return {status,{},false};
    return result;
}
}
