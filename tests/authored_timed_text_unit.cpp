// Synthetic authored-file evidence only: no native import, media, ASR or provider.
#include "core/sourceunderstandingtimedtext.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <iostream>
#include <stdexcept>
using namespace AuthoredTimedText;
namespace {
void check(bool ok,const char *why){if(!ok)throw std::runtime_error(why);}
QByteArray sha(const QByteArray &bytes){return QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);}
QByteArray fixture(){
    return QByteArray("\xEF\xBB\xBF")+
        "2\r\n00:00:03,125 --> 00:00:05,000\r\n"
        "梨花\r\n  <b>evening</b>  \r\n\r\n"
        "8\r\n00:00:04,900 --> 00:00:07,020\r\n梨花\r\n\r\n"
        "9\r\n00:00:10,000 --> 00:00:10,250\r\n梨花\r\n";
}
Binding binding(const QByteArray& bytes){return {"project-A","asset-SRT","row-SRT",17,sha(bytes)};}
const Freshness fresh=[](const Binding&){return Currentness::Current;};
const QueryAuthority queryFresh=[](const Binding&,const Request&){return Status::Ok;};
Request range(qint64 a,qint64 b,qint64 lo,qint64 hi,QString text={}){
    return {{lo,hi},{a,b},std::move(text)};
}
void invalid(const QByteArray &raw,Status status){
    auto out=parse(raw,binding(raw),fresh);
    check(out.status==status&&!out.receipt,"strict failure produces no receipt");
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        const auto bytes=fixture();const auto b=binding(bytes);
        auto parsed=parse(bytes,b,fresh);
        check(parsed.status==Status::Ok&&parsed.receipt.has_value(),"valid BOM CRLF authored file");
        const auto &r=*parsed.receipt;
        auto zeroEpoch=b;zeroEpoch.epoch=0;
        auto initialEpoch=parse(bytes,zeroEpoch,fresh);
        check(initialEpoch.status==Status::Ok&&initialEpoch.receipt.has_value(),"native initial epoch zero is valid with independent current authority");
        check(query(*initialEpoch.receipt,b,range(0,11000,0,11000),queryFresh).status==Status::InvalidScope,"current generation must match exact initial epoch");
        check(r.schema()==QStringLiteral("authored_timed_text_v1")&&r.maxCueEndMs()==10250&&r.cueCount()==3,
              "file-clock endpoint is max cue end, not media duration");
        const auto all=query(r,b,range(0,11000,0,11000),queryFresh);
        check(all.status==Status::Ok&&all.cues.size()==3&&all.overlapPresent,"preserve overlapping and repeated authored cues");
        const auto &first=all.cues[0];
        check(first.authoredIndex==2&&first.ordinal==1&&first.interval.start==3125&&first.interval.end==5000,
              "nonzero original interval and authored index preserved");
        check(first.literal==QStringLiteral("梨花\n  <b>evening</b>  "),"exact text and literal markup with normalized newline");
        check(first.byteBegin==3&&bytes.mid(first.byteBegin,first.byteEnd-first.byteBegin)==
              QByteArray("2\r\n00:00:03,125 --> 00:00:05,000\r\n梨花\r\n  <b>evening</b>  "),
              "exact raw byte span without BOM or separator");
        check(all.cues[1].authoredIndex==8&&all.cues[2].authoredIndex==9&&
              all.cues[1].literal==all.cues[2].literal,"duplicate text remains independent evidence");
        auto pointEnd=query(r,b,range(5000,5001,0,11000),queryFresh);
        check(pointEnd.status==Status::Ok&&pointEnd.cues.size()==1&&pointEnd.cues[0].authoredIndex==8,
              "half-open boundary excludes finishing cue");
        auto gap=query(r,b,range(7020,10000,0,11000),queryFresh);
        check(gap.status==Status::Ok&&gap.cues.isEmpty(),"no recorded authored cues in gap");
        auto search=query(r,b,range(0,11000,0,11000,QStringLiteral("梨花")),queryFresh);
        check(search.status==Status::Ok&&search.cues.size()==3,"literal case-sensitive search preserves repeated occurrences");
        auto restricted=query(r,b,range(4900,5000,4900,7020),queryFresh);
        check(restricted.status==Status::PartialContext&&restricted.cues.size()==1&&restricted.cues[0].authoredIndex==8,
              "overlap cannot disclose partially authorized cue");
        check(query(r,b,range(0,100,1,100),queryFresh).status==Status::InvalidScope,"request must stay within host authorization");
        auto peer=b;peer.assetId="same-name-peer";
        check(query(r,peer,range(0,100,0,100),queryFresh).status==Status::InvalidScope,"no automatic peer association");
        auto bad=b;bad.expectedSha256.fill('x');
        check(parse(bytes,bad,fresh).status==Status::DigestMismatch,"same-length stale bytes rejected");
        auto changed=bytes;changed.replace("evening","morning");
        check(parse(changed,b,fresh).status==Status::DigestMismatch,"same-size replacement cannot reuse receipt");
        int count=0;
        Freshness change=[&](const Binding&){return ++count==1?Currentness::Current:Currentness::Stale;};
        check(parse(bytes,b,change).status==Status::Stale,"mid-operation stale binding");
        count=0;
        QueryAuthority cancel=[&](const Binding&,const Request&){return ++count==1?Status::Ok:Status::Cancelled;};
        check(query(r,b,range(0,11000,0,11000),cancel).status==Status::Cancelled,"cancel discards query results");
        check(query(r,b,range(0,11000,0,11000),[](const Binding&,const Request&req){
            return req.allowed.end<=7000?Status::Ok:Status::InvalidScope;
        }).status==Status::InvalidScope,"host rejects wider model-selected query");
        check(query(r,b,range(0,11000,0,11000),{}).status==Status::InvalidScope,"query requires exact host authorization");
        check(parse(bytes,b,{}).status==Status::InvalidScope,"no host freshness seam cannot parse");
        const QByteArray lf="1\n00:00:00,000 --> 00:00:00,001\nfinish";
        const auto shortFile=parse(lf,binding(lf),fresh);
        check(shortFile.status==Status::Ok&&shortFile.receipt->maxCueEndMs()==1,"valid LF and no terminal newline");
        auto outOfOrder=QByteArray("1\n00:00:02,000 --> 00:00:03,000\nlate\n\n2\n00:00:00,100 --> 00:00:00,400\nearly");
        auto order=parse(outOfOrder,binding(outOfOrder),fresh);
        check(order.status==Status::Ok&&query(*order.receipt,binding(outOfOrder),range(0,4000,0,4000),queryFresh).cues[0].literal=="late",
              "author order independent of chronological order");
        for(const auto &t:QList<QByteArray>{
            "1\n00:60:00,000 --> 01:00:00,100\nbad",
            "1\n00:00:00,100 --> 00:00:00,100\nzero",
            "1\n00:00:01,000 --> 00:00:00,100\nreverse",
            "1\n000:00:00,000 --> 00:00:00,100\nwidth",
            "1\n00:00:00,000 --> 00:00:00,100 X1:2\nposition",
            "1\n00:00:00.000 --> 00:00:00,100\nseparator",
            "1\n00:00:00,000 --> 00:00:00,100\n   ",
            "1\n00:00:00,000 --> 00:00:00,100\nfirst\n2\n00:00:01,000 --> 00:00:02,000\nsecond",
            "1\n00:00:00,000 --> 00:00:00,100\nfirst\n\n1\n00:00:01,000 --> 00:00:02,000\nsecond",
            "1\r00:00:00,000 --> 00:00:00,100\rwrong"})
            invalid(t,Status::Malformed);
        invalid(QByteArray("\xFF\xFE")+"broken",Status::UnsupportedEncoding);
        invalid(lf+QByteArray("\xC0\xAF"),Status::UnsupportedEncoding);
        invalid(lf+QByteArray("\xE2\x82"),Status::UnsupportedEncoding);
        invalid(lf+QByteArray("\xED\xA0\x80"),Status::UnsupportedEncoding);
        invalid(lf+QByteArray("\xF4\x90\x80\x80"),Status::UnsupportedEncoding);
        invalid(lf+QByteArray("\0",1),Status::UnsupportedEncoding);
        invalid(lf+QByteArray("\xEF\xBB\xBF"),Status::UnsupportedEncoding);
        invalid(QByteArray(maxFileBytes+1,'a'),Status::LimitExceeded);
        invalid(lf+QByteArray(maxCueBytes,'a'),Status::LimitExceeded);
        std::cout<<"authored timed text unit: passed\n";return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
