#include "media/sourcenativepcmclock48.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QTextStream>
#include <cmath>

namespace {
void check(bool pass,const char *label){if(!pass)throw std::runtime_error(label);}
QByteArray le16(quint16 n){return QByteArray(1,char(n))+QByteArray(1,char(n>>8));}
QByteArray le32(quint32 n){return le16(n&65535)+le16(n>>16);}
QByteArray chunk(const QByteArray &kind,const QByteArray &body){
    return kind+le32(body.size())+body+(body.size()%2?QByteArray(1,'\0'):QByteArray{});
}
QByteArray makeFile(const QByteArray &payload,const QByteArray &extra={},quint16 channels=1){
    const auto fmt=le16(1)+le16(channels)+le32(48000)+le32(96000*channels)+le16(2*channels)+le16(16);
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
        bytes+=QByteArray::fromHex("3412").repeated(48000);
        bytes+=QByteArray::fromHex("ab89").repeated(48000);
        put(path,makeFile(bytes,chunk("JUNK","abc")));
        auto digest=SourceAudioCache::fileDigest(path);
        const auto current=[] {return true;};
        auto result=SourceNativePcmClock48::observe(path,digest,current);
        check(result.has_value(),"canonical RIFF PCM observed");
        check(result->frames()==96000&&result->durationMs()==2000&&result->dataOffset()==56,"literal RIFF offset, sample count and duration");
        // Synthetic metadata contract only; the independent real probe and
        // native decoder are separately gated, not represented by this fixture.
        const QJsonObject stream{{"index",0},{"type","audio"},{"codec","pcm_s16le"},{"demuxTypeOrdinal",0},
            {"sampleRate",48000},{"channels",1},{"timeBase",QJsonObject{{"numerator",1},{"denominator",48000}}},
            {"startPts",QJsonValue::Null},{"startTimeReportedMicros",QJsonValue::Null},
            {"startPtsMicrosFloor",QJsonValue::Null},{"startOffsetMs",QJsonValue::Null},
            {"durationPts",96000},{"durationReportedMicros",2000000},{"durationPtsMicrosFloor",2000000},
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
        check(boundary==QByteArray::fromHex("3412").repeated(48)+QByteArray::fromHex("ab89").repeated(48),"exact crossing sample bytes");
        check(result->window(1999,2000,current)==QByteArray::fromHex("ab89").repeated(48),"terminal sample bytes retained");
        check(result->window(1999,2001,current).isEmpty(),"uncovered interval not padded");
        check(result->window(0,1,[] {return false;}).isEmpty(),"retired scope blocks window");
        // Real FFmpeg invocation is optional: supply an independently pinned
        // local absolute executable and digest, plus an independently decoded
        // full native PCM reference from this exact deterministic fixture.
        // With no argument this executable reports only synthetic parser cases.
        if(argc==4){
            const QString ffmpeg=QString::fromLocal8Bit(argv[1]);
            const QString ffmpegSha=QString::fromLocal8Bit(argv[2]);
            const auto makeRaw=[&](auto sample){
                QByteArray pcm;pcm.reserve(96000*2);
                for(int i=0;i<96000;++i)pcm+=le16(quint16(sample(i)));
                return pcm;
            };
            const auto impulse=makeRaw([](int i){return i==24000||i==72000?24000:0;});
            put(path,makeFile(impulse));
            const auto actual=SourceAudioCache::fileDigest(path);
            const auto native=SourceNativePcmClock48::observe(path,actual,current);
            auto probe=raw;probe["sourceSha256"]=actual;
            check(native.has_value(),"real impulse fixture admitted");
            QFile reference(QString::fromLocal8Bit(argv[3]));
            check(reference.open(QIODevice::ReadOnly)&&reference.readAll()==native->window(0,2000,current),
                "full native bytes agree with independently decoded reference");
            const auto converted=native->derive(ffmpeg,ffmpegSha,probe,2000,current);
            check(converted.has_value()&&converted->asrPcm.size()==64000,"real full-source resample count");
            check(converted->evidence["nativePcmSha256"]==SourceAudioCache::hash(impulse)&&
                  converted->evidence["derivedPcmSha256"]==SourceAudioCache::hash(converted->asrPcm)&&
                  converted->evidence["phaseStatus"]=="unverified","distinct hashes and unclaimed phase");
            const auto sampleAt=[](const QByteArray &pcm,int i){
                return int(qFromLittleEndian<qint16>(pcm.constData()+2*i));
            };
            for(const int center:{8000,24000}){
                int maxIndex=center-32;
                for(int i=center-31;i<=center+32;++i)
                    if(std::abs(sampleAt(converted->asrPcm,i))>std::abs(sampleAt(converted->asrPcm,maxIndex)))maxIndex=i;
                check(maxIndex==center,"independent impulse center oracle");
                check(std::abs(sampleAt(converted->asrPcm,center))>5000,"nonzero impulse peak");
            }
            check(sampleAt(converted->asrPcm,100)==0&&sampleAt(converted->asrPcm,31900)==0,
                "no unexpected nonzero boundary padding");
            const auto step=makeRaw([](int i){return i<48000?-10000:10000;});
            put(path,makeFile(step));
            const auto stepSha=SourceAudioCache::fileDigest(path);
            auto stepNative=SourceNativePcmClock48::observe(path,stepSha,current);
            probe["sourceSha256"]=stepSha;
            check(stepNative.has_value(),"transition fixture observed");
            auto stepDerived=stepNative->derive(ffmpeg,ffmpegSha,probe,2000,current);
            check(stepDerived.has_value(),"transition fixture converted");
            int firstPositive=15968;
            while(firstPositive<16032&&sampleAt(stepDerived->asrPcm,firstPositive)<=0)++firstPositive;
            check(std::abs(firstPositive-16000)<=1,"analytic step transition position");
            check(std::abs(sampleAt(stepDerived->asrPcm,15900)+10000)<100&&
                  std::abs(sampleAt(stepDerived->asrPcm,16100)-10000)<100,"step settles on both sides");
            const auto wave=makeRaw([](int i){return int(std::lround(10000*std::sin(2*3.14159265358979323846*300*i/48000.0)));});
            put(path,makeFile(wave));
            const auto waveSha=SourceAudioCache::fileDigest(path);
            auto waveNative=SourceNativePcmClock48::observe(path,waveSha,current);
            probe["sourceSha256"]=waveSha;
            check(waveNative.has_value(),"low-frequency fixture observed");
            auto waveDerived=waveNative->derive(ffmpeg,ffmpegSha,probe,2000,current);
            check(waveDerived.has_value(),"low-frequency conversion");
            double squaredError=0;
            for(int i=128;i<31872;++i){
                const double expected=10000*std::sin(2*3.14159265358979323846*300*i/16000.0);
                const double error=sampleAt(waveDerived->asrPcm,i)-expected;
                squaredError+=error*error;
            }
            check(std::sqrt(squaredError/(31872-128))<100,"low-frequency independent analytic RMS error");
            check(!waveNative->derive(ffmpeg,QString(64,'0'),probe,2000,current),"wrong runtime digest refused");
            check(!waveNative->derive(ffmpeg,ffmpegSha,probe,2000,[]{return false;}),"retired conversion refused");
            QTextStream(stdout)<<"actual FFmpeg impulse/native reference/300Hz oracle passed (synthetic metadata only)\n";
        }else check(argc==1,"expected optional absolute FFmpeg, SHA, and independent impulse PCM");
        // Same-length change cannot remain an admitted file.
        put(path,makeFile(QByteArray(bytes.size(),'x'),chunk("JUNK","abc")));
        check(result->window(0,1,current).isEmpty(),"same-length source mutation rejected");
        check(!SourceNativePcmClock48::observe(path,digest,current),"changed SHA rejected");
        const auto rejects=[&](const QByteArray &f){
            put(path,f);return !SourceNativePcmClock48::observe(path,SourceAudioCache::fileDigest(path),current);
        };
        check(rejects(makeFile(bytes).chopped(1)),"truncated source");
        check(rejects(makeFile(bytes)+"extra"),"trailing bytes outside declared RIFF");
        check(rejects(makeFile(bytes,chunk("data",bytes))),"duplicate data");
        check(rejects(makeFile(bytes,chunk("LIST","wavl"))),"virtual list rejected");
        check(rejects(makeFile(bytes,{},2)),"stereo unsupported until independent proof");
        check(rejects(makeFile(bytes+QByteArray::fromHex("00"))),"partial frame");
        check(rejects(makeFile(bytes+QByteArray::fromHex("0000"))),"fractional ms endpoint not rounded complete");
        check(rejects(makeFile(bytes,chunk("JUNK","abc")).replace(47,1,"x")),"non-canonical chunk pad");
        QTextStream(stdout)<<"native 48k PCM sample-clock cases passed\n";
        return 0;
    } catch(const std::exception &e){QTextStream(stderr)<<e.what()<<'\n';return 1;}
}
