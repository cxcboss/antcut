#include "core/sourceprofileprobe.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTextStream>
#include <cstdlib>

using namespace SourceProfileProbe;
namespace {
void check(bool ok, const char *what) {
    if (!ok) { qCritical("%s",what); std::exit(1); }
}
QByteArray json(const QJsonObject &o) {return QJsonDocument(o).toJson(QJsonDocument::Compact);}
QJsonObject modality() {
    QJsonObject m;
    int i=0;
    for (auto k:{"decoderFingerprint","samplingFingerprint","visualFingerprint","asrFingerprint",
                 "asrParamsFingerprint","diarizerFingerprint","resampleFingerprint"})
        m[k]=QString(64, QLatin1Char('0'+i++));
    return m;
}
QString digest(const QString &path) {
    QFile f(path);
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!f.open(QIODevice::ReadOnly)||!h.addData(&f)||f.error()!=QFileDevice::NoError) return {};
    return QString::fromLatin1(h.result().toHex());
}
QJsonObject qualifiedFixture(QJsonObject r,const QString &source) {
    // Pure test-only shape, NOT a real tool/byte proof. Actual test below
    // invokes inspect() and independently hashes the generated synthetic file.
    r["sourceSha256"]=source; r["probeFingerprint"]=QString(64,'e');
    r["hostFreshnessObserved"]=true;
    return r;
}
QJsonObject selectedStream(const QJsonObject &r, const QString &type) {
    return r[type].toObject()["stream"].toObject();
}
void pure() {
    const QByteArray fixture=R"JSON({
     "streams":[
      {"index":5,"codec_type":"audio","codec_name":"aac","time_base":"1/48000","start_pts":72000,"start_time":"1.500000","duration_ts":96000,"duration":"2.000000","sample_rate":"48000","channels":2,"tags":{"private":"/private/hidden"}},
      {"index":0,"codec_type":"video","codec_name":"mjpeg","disposition":{"attached_pic":1}},
      {"index":3,"codec_type":"video","codec_name":"h264","time_base":"1/90000","start_pts":90000,"start_time":"1.000000","duration_ts":270000,"duration":"3.000000","avg_frame_rate":"24000/1001","r_frame_rate":"30/1","width":1920,"height":1080,"disposition":{"attached_pic":0}},
      {"index":8,"codec_type":"audio","codec_name":"aac","time_base":"1/44100"}
     ],
     "format":{"format_name":"mov,mp4,m4a","start_time":"1.000000","duration":"3.000000","filename":"/private/hidden","tags":{"name":"Private Name"}},
     "program_version":{"version":"8.1.2","configuration":"SECRET"}
    })JSON";
    const auto first=inventory(fixture);
    check(first["status"]=="metadata_observed","parse metadata");
    check(first["video"].toObject()["status"]=="selection_unconfirmed","unconfirmed no fabricated video");
    const auto bound=select(first,{SelectionMode::DemuxOrdinal,1},{SelectionMode::AbsoluteIndex,5});
    const auto v=selectedStream(bound,"video"), a=selectedStream(bound,"audio");
    check(v["index"]==3&&v["demuxTypeOrdinal"]==1,"video demux ordinal differs absolute");
    check(v["frameRateMode"]=="unknown_without_frame_pts"&&v["declaredRatesDiffer"]==true,"rate disagreement not VFR assertion");
    check(a["index"]==5&&a["demuxTypeOrdinal"]==0&&a["startOffsetMs"]==500,"audio actual origin relative offset");
    check(json(bound).indexOf("/private/hidden")==-1&&json(bound).indexOf("SECRET")==-1&&
          json(bound).indexOf("Private Name")==-1,"whitelist no paths tags or runtime configuration");
    check(select(first,{SelectionMode::DemuxOrdinal,0},{} )["video"].toObject()["status"]=="selection_conflict","reject attached cover");
    check(select(first,{SelectionMode::AbsoluteIndex,8},{} )["video"].toObject()["status"]=="selection_conflict","reject wrong kind");
    check(select(first,{}, {SelectionMode::NoStream})["audio"].toObject()["status"]=="selection_conflict","can't assert absent audio tracks");
    const QString source(64,'d');
    const auto p=profile(qualifiedFixture(bound,source),source,modality());
    check(p.size()==17&&p["videoStream"]==3&&p["audioStream"]==5&&p["audioStartOffsetMs"]==500&&
          p["videoTimebaseDenominator"]==90000,"strict profile exact schema absolute indexes");
    check(profile(bound,source,modality()).isEmpty(),"parser alone not actual stamp");
    check(profile(qualifiedFixture(bound,source),QString(64,'f'),modality()).isEmpty(),"source identity mismatch");
    auto invalidFingerprints=modality();invalidFingerprints["visualFingerprint"]="private token";
    check(profile(qualifiedFixture(bound,source),source,invalidFingerprints).isEmpty(),"reject unqualified runtime fingerprint");
    invalidFingerprints=modality(); invalidFingerprints["resampleFingerprint"]=QString(64,'g');
    check(profile(qualifiedFixture(bound,source),source,invalidFingerprints).isEmpty(),"reject nonhex fingerprint at exact length");
    const auto omitted=select(first,{SelectionMode::AbsoluteIndex,3},{SelectionMode::Omitted});
    const auto op=profile(qualifiedFixture(omitted,source),source,modality());
    check(op.size()==17&&op["audioStream"].isNull()&&op["audioStartOffsetMs"].isNull()&&
          op["streamDescriptorFingerprint"]!=p["streamDescriptorFingerprint"],"omitted distinct profile");
    const auto unknown=select(first,{SelectionMode::AbsoluteIndex,3},{SelectionMode::AbsoluteIndex,8});
    check(profile(qualifiedFixture(unknown,source),source,modality()).isEmpty(),"unknown audio offset not zero");
    auto root=QJsonDocument::fromJson(fixture).object();
    auto streamList=root["streams"].toArray();
    auto aRow=streamList.at(0).toObject();aRow["start_time"]="1.500100";streamList.replace(0,aRow);root["streams"]=streamList;
    auto conflict=inventory(json(root),{SelectionMode::AbsoluteIndex,3},{SelectionMode::AbsoluteIndex,5});
    check(selectedStream(conflict,"audio")["offsetProvenance"]=="timestamp_conflict"&&
          profile(qualifiedFixture(conflict,source),source,modality()).isEmpty(),"conflicting stream start metadata refuses profile");
    aRow["start_pts"]=47999; aRow["start_time"]="0.999979"; streamList.replace(0,aRow);root["streams"]=streamList;
    const auto negative=inventory(json(root),{SelectionMode::AbsoluteIndex,3},{SelectionMode::AbsoluteIndex,5});
    check(selectedStream(negative,"audio")["startOffsetMs"]==-1,"negative fractional ms floors (no truncation)");
    streamList.append(aRow);root["streams"]=streamList;
    check(inventory(json(root))["status"]=="invalid_stream_inventory","duplicate native index rejected");
    const auto audioOnly=inventory(R"({"streams":[{"index":2,"codec_type":"audio","codec_name":"pcm_s16le","time_base":"1/48000"}],"format":{"format_name":"wav","duration":"1.000000"}})",
                                   {SelectionMode::NoStream},{SelectionMode::DemuxOrdinal,0});
    check(audioOnly["video"].toObject()["status"]=="confirmed_absent"&&selectedStream(audioOnly,"audio")["startOffsetMs"].isNull()&&
          profile(qualifiedFixture(audioOnly,source),source,modality()).isEmpty(),"actual WAV metadata unknown not invented");
    check(inventory(QByteArray(512*1024+1,' '))["status"]=="invalid_report","bounded report");
    check(inventory("{}")["status"]=="invalid_report","malformed inventory");
}
void actual(const QStringList &args) {
    // Supplied only by independent synthetic fixture launcher; never user files.
    check(args.size()==8,"actual args: --actual ffprobe binarySHA source sourceSHA videoAbs|-1|-2 audioAbs|-1|-2");
    bool okV=false,okA=false;
    const auto v=args.at(6).toInt(&okV),a=args.at(7).toInt(&okA);
    check(okV&&okA&&v>=-2&&a>=-2,"actual stream choices");
    const auto choice=[](int i) { return Selection{i==-1?SelectionMode::NoStream:i==-2?SelectionMode::Omitted:SelectionMode::AbsoluteIndex,i};};
    const auto path=args.at(4),sha=args.at(5);
    check(digest(path)==sha&&digest(args.at(2))==args.at(3),"independent source/runtime SHA");
    Options o{args.at(2),args.at(3),sha,[&]{return digest(path)==sha;},{},15000,512*1024};
    const auto result=inspect(path,o,choice(v),choice(a));
    check(result["status"]=="metadata_observed","actual exact FFprobe metadata observed");
    check(result["sourceSha256"]==sha&&result["hostFreshnessObserved"]==true,"actual source receipt");
    if (v>=0) check(selectedStream(result,"video")["index"]==v,"actual selected video");
    if (a>=0) check(selectedStream(result,"audio")["index"]==a,"actual selected audio");
    if (v==-1) check(result["video"].toObject()["status"]=="confirmed_absent","actual absent video");
    if (a==-1) check(result["audio"].toObject()["status"]=="confirmed_absent","actual absent audio");
    // Actual probe must never return source path or raw provider metadata.
    check(!json(result).contains(path.toUtf8()),"actual probe path private");
    auto limited=o;limited.maxOutputBytes=32;
    check(inspect(path,limited,choice(v),choice(a))["status"]=="output_limit","actual output cap");
    auto wrong=o;wrong.ffprobeSha256=QString(64,'0');
    check(inspect(path,wrong,choice(v),choice(a))["status"]=="unqualified_probe","actual wrong runtime digest");
    auto stopped=o;stopped.cancelled=[] { return true; };
    check(inspect(path,stopped,choice(v),choice(a))["status"]=="cancelled","cancel before spawn");
    int aliveChecks=0;
    auto inFlight=o;inFlight.current=[&]{++aliveChecks;return digest(path)==sha;};
    inFlight.cancelled=[&]{return aliveChecks>=2;};
    check(inspect(path,inFlight,choice(v),choice(a))["status"]=="cancelled","cancel after final prelaunch check");
    auto stale=o;int checks=0;
    stale.current=[&]{return ++checks<3&&digest(path)==sha;};
    check(inspect(path,stale,choice(v),choice(a))["status"]=="scope_or_source_changed","postprobe stale authority");
    check(digest(path)==sha,"actual source not changed");
    QTextStream(stdout)<<json(QJsonObject{{"inventory",result},{"profile",profile(result,sha,modality())}})<<"\n";
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    pure();
    if (argc>1) actual(app.arguments());
    return 0;
}
