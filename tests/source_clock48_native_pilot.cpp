#include "media/sourceclock48.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>

namespace {
using namespace SourceClock48;
void check(bool ok,const char *why){if(!ok)throw std::runtime_error(why);}
QByteArray json(const QJsonObject&o){return QJsonDocument(o).toJson(QJsonDocument::Compact);}
QJsonObject frame(int stream,qint64 pts,int n){
    return {{"media_type","audio"},{"stream_index",stream},{"pts",pts},{"best_effort_timestamp",pts},
        {"nb_samples",n},{"sample_fmt","s16"},{"channels",1},{"sample_rate","48000"}};
}
QByteArray info(int n,int pts,int count){
    return QString("[Parsed_ashowinfo_1 @ private] n:%1 pts:%2 pts_time:0 fmt:s16 channels:1 chlayout:mono rate:48000 nb_samples:%3 checksum:00000000\n")
        .arg(n).arg(pts).arg(count).toLatin1();
}
QByteArray packet(int pts,int n,const QByteArray&b){
    return QString("0, %1, %1, %2, %3, %4\n").arg(pts).arg(n).arg(b.size()).arg(SourceAudioCache::hash(b)).toLatin1();
}
void pure(){
    const V1::LedgerSpec p{2,96,48000,1,1000,1000000000};
    const QByteArray a=QByteArray::fromHex("00000000"),b=QByteArray::fromHex("0100ffff0500"),data=a+b;
    const auto frames=json({{"frames",QJsonArray{frame(2,0,2),frame(2,1,3)}}});
    const auto filter=info(0,0,2)+info(1,48,3);
    const auto ledger=QByteArray("#hash: SHA256\n#tb 0: 1/48000\n")+packet(0,2,a)+packet(48,3,b);
    const auto e=V1::reconcileFor(p,frames,filter,ledger,data);
    check(e["version"]==2&&e["kind"]=="native_matroska_pcm48_clock"&&e["sampleRate"]==48000&&e["streamIndex"]==2&&
        e["durationSamplesReported"]==96&&e["decodedSamples"]==5&&e["speechTiming"]=="not_observed"&&
        e["sampleSpans"]==QJsonArray{QJsonObject{{"startSample",0},{"endSampleExclusive",2}},QJsonObject{{"startSample",48},{"endSampleExclusive",51}}},
        "native 48k zero bytes observed, missing interval not silent");
    const auto c=e["chunks"].toArray().first().toObject();
    check(c["decodedSamples"]==5&&c["exactSumSquares"]==27&&c["absolutePeak"]==5&&c["status"]=="partial_or_unknown","native metrics only on observed bytes");
    check(V1::reconcileFor(p,frames,info(0,0,2)+info(1,2,3),ledger,data).isEmpty(),"retimed gap rejected");
    check(V1::reconcileFor(p,frames,filter,ledger,data+"xx").isEmpty(),"extra PCM rejected");
    check(V1::reconcileFor(p,frames,filter,ledger,QByteArray(data.size(),'x')).isEmpty(),"mismatched bytes rejected");
    check(V1::reconcileFor(p,json({{"frames",QJsonArray{frame(1,0,2),frame(2,1,3)}}}),filter,ledger,data).isEmpty(),"foreign stream rejected");
    check(V1::reconcileFor(p,json({{"frames",QJsonArray{frame(2,0,2),frame(2,0,3)}}}),filter,ledger,data).isEmpty(),"overlap rejected");
    check(V1::reconcileFor(p,json({{"frames",QJsonArray{frame(2,-1,2),frame(2,1,3)}}}),filter,ledger,data).isEmpty(),"negative clock unsupported");
    QByteArray bad=ledger;bad.replace("#tb 0: 1/48000","#tb 0: 1/16000");
    check(V1::reconcileFor(p,frames,filter,bad,data).isEmpty(),"wrong rate time base rejected");
    const V1::LedgerSpec rational{2,96,48000,1,90000,1000000000};
    check(V1::exactSampleTick(15,rational)==std::optional<qint64>{8}&&!V1::exactSampleTick(1,rational),"exact rational only");
    const V1::LedgerSpec odd{2,96,48000,999983,999999937,1000000000};
    check(!V1::exactSampleTick(999999999,odd),"large non-exact or overflowing tick denied");
    check(!Result{}.verify([]{return true;}),"synthetic parse cannot mint native Result");
}
void actual(const QStringList&args){
    // Independently generated/verified synthetic source and gold are sealed
    // before first execution. Gold is not consumed by profile/worker.
    check(args.size()==7,"--actual <synthetic-mkv> <source-sha> <A|B|C> <gold-json> <gold-sha>");
    const auto path=args[2],digest=args[3],mode=args[4],runtime=V1::configured();
    check(mode=="A"||mode=="B"||mode=="C","exact test mode");
    QFile f(args[5]);check(f.open(QIODevice::ReadOnly)&&f.size()>0&&f.size()<=65536,"independent gold file");
    const auto bytes=f.read(65537);check(f.atEnd()&&f.error()==QFileDevice::NoError&&bytes.size()<=65536&&
        SourceAudioCache::hash(bytes)==args[6],"independent presealed gold SHA");
    QJsonParseError err;const auto raw=QJsonDocument::fromJson(bytes,&err);const auto gold=raw.object();
    check(err.error==QJsonParseError::NoError&&raw.isObject()&&gold["mode"]==mode&&gold["sourceSha256"]==digest&&
        SourceAudioCache::digestValid(gold["pcmSha256"].toString()),"sealed independent gold shape");
    const int index=mode=="C"?2:1;const qint64 ms=mode=="A"?7400:mode=="B"?65000:7400;
    check(gold["selectedIndex"]==index&&gold["durationMs"]==ms&&SourceAudioCache::fileDigest(path)==digest,"source and authorized scope");
    const auto live=[] {return true;};
    const auto pins=load(runtime,live);check(bool(pins),"actual existing pinned runtime");
    SourceProfileProbe::Options o;o.ffprobe=pins->probe;o.ffprobeSha256=pins->hashes.value(pins->probe);o.sourceSha256=digest;o.current=live;
    const auto unselected=SourceProfileProbe::inspect(path,o);
    check(unselected["status"]=="metadata_observed"&&unselected["streams"].toArray().size()==(mode=="C"?3:2),"actual stream inventory");
    using SM=SourceProfileProbe::SelectionMode;
    const auto report=SourceProfileProbe::select(unselected,{SM::AbsoluteIndex,0},{SM::AbsoluteIndex,index});
    const auto invoke=[&](const QJsonObject&r,int i,qint64 duration,const Current &owner){
        return observe(path,digest,r,i,pins->probe,pins->hashes.value(pins->probe),runtime,duration,owner);
    };
    check(invoke(report,999,ms,live).evidence().isEmpty()&&invoke(report,index,ms-1,live).evidence().isEmpty()&&
        invoke(report,index,ms,[]{return false;}).evidence().isEmpty(),"unselected/wrong duration/revoked owner denied");
    if(mode=="C"){
        const auto first=SourceProfileProbe::select(unselected,{SM::AbsoluteIndex,0},{SM::AbsoluteIndex,1});
        check(invoke(first,2,ms,live).evidence().isEmpty(),"different metadata stream cannot use external selected authority");
        check(SourceAudioCache::digestValid(gold["otherTrackPcmSha256"].toString())&&gold["otherTrackPcmSha256"]!=gold["pcmSha256"],"distinct independent track truth");
    }
    const auto result=invoke(report,index,ms,live);const auto &e=result.evidence();
    check(!e.isEmpty()&&result.verify(live)&&!result.current([]{return false;}),"actual current 48k result");
    check(e["kind"]=="native_matroska_pcm48_clock"&&e["version"]==2&&e["sampleRate"]==48000&&e["streamIndex"]==index&&
        e["sourceOriginMicros"]==0&&e["streamSelection"]=="explicit_host_absolute_index"&&e["sourceSha256"]==digest&&
        e["runtimeManifestSha256"]==runtime&&e["speechTiming"]=="not_observed"&&
        e["decodedPcmSha256"]==gold["pcmSha256"]&&e["durationSamplesReported"]==ms*48,"actual native selected byte provenance");
    const QJsonArray expected=mode=="B"?QJsonArray{QJsonObject{{"startSample",0},{"endSampleExclusive",1430400}},QJsonObject{{"startSample",1468800},{"endSampleExclusive",3110400}}}:
        QJsonArray{QJsonObject{{"startSample",0},{"endSampleExclusive",355200}}};
    check(e["sampleSpans"]==expected&&e["decodedSamples"]==(mode=="B"?3072000:355200),"predeclared native coverage and gaps");
    const auto chunks=e["chunks"].toArray(),truth=gold["chunks"].toArray();
    check(!truth.isEmpty()&&chunks==truth,"independently precomputed exact per-chunk counts/intervals/peak/squares");
    if(mode=="B")check(chunks.size()==3&&chunks.at(0).toObject()["status"]=="partial_or_unknown"&&
        chunks.at(1).toObject()["status"]=="partial_or_unknown"&&chunks.at(2).toObject()["status"]=="partial_or_unknown","gap spans cross boundary and tail");
    if(mode=="C")check(e["decodedPcmSha256"]!=gold["otherTrackPcmSha256"],"no first audio fallback");
    check(SourceAudioCache::fileDigest(path)==digest,"source unchanged");
}
}
int main(int argc,char**argv){QCoreApplication app(argc,argv);try{
    if(app.arguments().size()>1)actual(app.arguments());else pure();
    std::cout<<"SOURCE_CLOCK48_NATIVE_PILOT PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<"SOURCE_CLOCK48_NATIVE_PILOT failure: "<<e.what()<<"\n";return 1;}}
