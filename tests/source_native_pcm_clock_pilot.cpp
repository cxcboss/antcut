#include "media/sourcenativepcmclock.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QTextStream>

namespace {
void check(bool pass,const char *label){if(!pass)throw std::runtime_error(label);}
QByteArray le16(quint16 n){return QByteArray(1,char(n))+QByteArray(1,char(n>>8));}
QByteArray le32(quint32 n){return le16(n&65535)+le16(n>>16);}
QByteArray chunk(const QByteArray &kind,const QByteArray &body){
    return kind+le32(body.size())+body+(body.size()%2?QByteArray(1,'\0'):QByteArray{});
}
QByteArray makeFile(const QByteArray &payload,const QByteArray &extra={},quint16 channels=1){
    const auto fmt=le16(1)+le16(channels)+le32(16000)+le32(32000*channels)+le16(2*channels)+le16(16);
    const auto contents=QByteArray("WAVE")+chunk("fmt ",fmt)+extra+chunk("data",payload);
    return QByteArray("RIFF")+le32(contents.size())+contents;
}
void put(const QString &p,const QByteArray &bytes){QFile f(p);check(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size(),"write synthetic bytes");}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try {
        QTemporaryDir dir;check(dir.isValid(),"scratch");
        const auto path=dir.filePath("observed.wav");
        QByteArray bytes;
        // Hand-authored sample phases; expected window byte strings are literal.
        bytes+=QByteArray::fromHex("3412").repeated(16000);
        bytes+=QByteArray::fromHex("ab89").repeated(16000);
        put(path,makeFile(bytes,chunk("JUNK","abc")));
        auto digest=SourceAudioCache::fileDigest(path);
        const auto current=[] {return true;};
        auto result=SourceNativePcmClock::observe(path,digest,current);
        check(result.has_value(),"canonical RIFF PCM observed");
        check(result->frames()==32000&&result->durationMs()==2000&&result->dataOffset()==56,"literal RIFF offset, sample count and duration");
        // Synthetic metadata contract only; the independent real probe and
        // native decoder are separately gated, not represented by this fixture.
        const QJsonObject stream{{"index",0},{"type","audio"},{"codec","pcm_s16le"},{"demuxTypeOrdinal",0},
            {"sampleRate",16000},{"channels",1},{"timeBase",QJsonObject{{"numerator",1},{"denominator",16000}}},
            {"startPts",QJsonValue::Null},{"startTimeReportedMicros",QJsonValue::Null},
            {"startPtsMicrosFloor",QJsonValue::Null},{"startOffsetMs",QJsonValue::Null},
            {"durationPts",32000},{"durationReportedMicros",2000000},{"durationPtsMicrosFloor",2000000},
            {"offsetProvenance","unknown"},{"durationStatus","reported_pts"}};
        const QJsonObject raw{{"version",1},{"status","metadata_observed"},{"hostFreshnessObserved",true},
            {"sourceSha256",digest},{"probeFingerprint",QString(64,'a')},{"formatName","wav"},
            {"formatOriginMicros",QJsonValue::Null},{"formatDurationMicros",2000000},
            {"streams",QJsonArray{stream}},{"audio",QJsonObject{{"status","confirmed_selection_metadata"},
            {"selectionKind","absolute_index"},{"stream",stream}}},{"video",QJsonObject{{"status","confirmed_absent"}}}};
        const auto evidence=result->corroborate(raw,1932);
        check(evidence["sourceDurationMs"]==2000&&evidence["editorNominalMs"]==1932&&
              evidence["originProvenance"]=="riff_pcm_data_first_complete_frame"&&
              raw["formatOriginMicros"].isNull(),"native clock is separate from editor and raw unknown origin");
        auto contradictory=raw;contradictory["formatDurationMicros"]=1999999;
        check(result->corroborate(contradictory,1932).isEmpty(),"metadata disagreement refused");
        contradictory=raw;contradictory["streams"]=QJsonArray{stream,stream};
        check(result->corroborate(contradictory,1932).isEmpty(),"extra stream refused");
        check(result->corroborate(raw,2001).isEmpty(),"nominal exceeds qualified source");
        auto boundary=result->window(999,1001,current);
        check(boundary==QByteArray::fromHex("3412").repeated(16)+QByteArray::fromHex("ab89").repeated(16),"exact crossing sample bytes");
        check(result->window(1999,2000,current)==QByteArray::fromHex("ab89").repeated(16),"terminal sample bytes retained");
        check(result->window(1999,2001,current).isEmpty(),"uncovered interval not padded");
        check(result->window(0,1,[] {return false;}).isEmpty(),"retired scope blocks window");
        // Same-length change cannot remain an admitted file.
        put(path,makeFile(QByteArray(bytes.size(),'x'),chunk("JUNK","abc")));
        check(result->window(0,1,current).isEmpty(),"same-length source mutation rejected");
        check(!SourceNativePcmClock::observe(path,digest,current),"changed SHA rejected");
        const auto rejects=[&](const QByteArray &f){
            put(path,f);return !SourceNativePcmClock::observe(path,SourceAudioCache::fileDigest(path),current);
        };
        check(rejects(makeFile(bytes).chopped(1)),"truncated source");
        check(rejects(makeFile(bytes)+"extra"),"trailing bytes outside declared RIFF");
        check(rejects(makeFile(bytes,chunk("data",bytes))),"duplicate data");
        check(rejects(makeFile(bytes,chunk("LIST","wavl"))),"virtual list rejected");
        check(rejects(makeFile(bytes,{},2)),"stereo unsupported until independent proof");
        check(rejects(makeFile(bytes+QByteArray::fromHex("00"))),"partial frame");
        check(rejects(makeFile(bytes+QByteArray::fromHex("0000"))),"fractional ms endpoint not rounded complete");
        check(rejects(makeFile(bytes,chunk("JUNK","abc")).replace(47,1,"x")),"non-canonical chunk pad");
        QTextStream(stdout)<<"native PCM sample-clock synthetic cases passed\n";
        return 0;
    } catch(const std::exception &e){QTextStream(stderr)<<e.what()<<'\n';return 1;}
}
