// Independent test-only Objective-C++ standalone. Mac actual feasibility;
// no Store/product ingestion, no provider, no permanent feature flag.
#include "media/sourceclockmov.h"
#include "media/mediaengine.h"
#include <QGuiApplication>
#include <QCryptographicHash>
#include <QImage>
#include <QColor>
#include <QScopeGuard>
#include <iostream>
#include <stdexcept>
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreGraphics/CoreGraphics.h>
namespace {
void need(bool ok,const char *why){if(!ok)throw std::runtime_error(why);}
bool exactTime(CMTime actual,qint64 value,int scale){
    return CMTIME_IS_NUMERIC(actual)&&actual.epoch==0&&!((actual.flags & kCMTimeFlags_HasBeenRounded)!=0)&&
        CMTimeCompare(actual,CMTimeMake(value,scale))==0;
}
QJsonObject readGold(const QString&p,const QString&sha){
    QFile f(p);need(f.open(QIODevice::ReadOnly)&&f.size()>0&&f.size()<=65536,"sealed small gold file");
    const auto b=f.read(65537);need(f.atEnd()&&f.error()==QFileDevice::NoError&&SourceAudioCache::hash(b)==sha,"gold byte SHA");
    QJsonParseError e;const auto j=QJsonDocument::fromJson(b,&e);need(e.error==QJsonParseError::NoError&&j.isObject(),"gold json");
    return j.object();
}
bool rgbDominant(const QImage&i,int channel){
    if(i.isNull())return false;
    const auto p=i.pixelColor(i.width()/2,i.height()/2);
    const int v[3]={p.red(),p.green(),p.blue()};
    return v[channel]>=200&&v[(channel+1)%3]<=45&&v[(channel+2)%3]<=45;
}
QImage nativeImage(CGImageRef i){
    if(!i)return {};
    QImage b(1,1,QImage::Format_RGBA8888);
    auto cs=CGColorSpaceCreateDeviceRGB();
    CGContextRef c=CGBitmapContextCreate(b.bits(),1,1,8,b.bytesPerLine(),cs,
        kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if(!c)return {};
    CGContextDrawImage(c,CGRectMake(0,0,1,1),i);CGContextRelease(c);
    return b;
}
void pureLedgerGuards(){
    using namespace SourceClock16;
    const auto frames=QJsonDocument(QJsonObject{{"frames",QJsonArray{QJsonObject{{"media_type","audio"},{"stream_index",1},
        {"pts",0},{"best_effort_timestamp",0},{"nb_samples",2},{"sample_fmt","s16"},{"channels",1}}}}}).toJson(QJsonDocument::Compact);
    const QByteArray filter("[Parsed_ashowinfo_1 @ private] n:0 pts:0 pts_time:0 fmt:s16 channels:1 chlayout:mono rate:16000 nb_samples:2 checksum:00000000\n");
    const LedgerSpec legacy{1,32,16000,1,1000,65000};
    const LedgerSpec mov{1,32,16000,1,16000,1000000000,true};
    need(sourceRowsFor(frames,legacy).has_value()&&filterRowsFor(filter,legacy).has_value()&&
         sourceRowsFor(frames,mov).has_value()&&filterRowsFor(filter,mov).has_value(),"valid direct parser gates");
    auto bad=mov;bad.rate=std::numeric_limits<qint64>::max();
    need(bad.maxSamples()==0&&!sourceRowsFor(frames,bad)&&!filterRowsFor(filter,bad)&&!exactSampleTick(0,bad),"extreme unsupported rate denied before arithmetic");
    bad=mov;bad.rate=std::numeric_limits<qint64>::min();
    need(bad.maxSamples()==0&&!sourceRowsFor(frames,bad)&&!filterRowsFor(filter,bad),"negative extreme unsupported rate denied");
    bad=mov;bad.denominator=std::numeric_limits<qint64>::max();
    need(!sourceRowsFor(frames,bad)&&!filterRowsFor(filter,bad)&&!exactSampleTick(0,bad),"extreme denominator denied even at zero");
    bad=mov;bad.denominator=0;
    need(!sourceRowsFor(frames,bad)&&!filterRowsFor(filter,bad),"zero denominator denied");
    need(!exactSampleTick(std::numeric_limits<qint64>::max(),mov)&&!exactSampleTick(-1,mov),"extreme or negative PTS denied");
    bad=mov;bad.numerator=1000000;bad.denominator=999999937;
    need(!exactSampleTick(999999999,bad),"nonintegral or overflow candidate denied");
    // Both MOV rates require the native sample-tick base in its canonical
    // exact spelling, even at zero PTS. A mathematically equivalent but
    // unreduced or Matroska millisecond rational is not the admitted source.
    for(qint64 nativeRate:{qint64(16000),qint64(48000)}){
        auto native=mov;native.rate=nativeRate;native.denominator=nativeRate;
        auto correct=filter;correct.replace("rate:16000",QByteArray("rate:")+QByteArray::number(nativeRate));
        need(native.valid()&&sourceRowsFor(frames,native)&&filterRowsFor(correct,native),"actual canonical MOV native ticks");
        for(auto malformed:{LedgerSpec{1,32,nativeRate,1,1000,1000000000,true},
                            LedgerSpec{1,32,nativeRate,2,2*nativeRate,1000000000,true}}){
            need(!malformed.valid()&&!sourceRowsFor(frames,malformed)&&!filterRowsFor(correct,malformed)&&
                 !exactSampleTick(0,malformed),"MOV non-native or unreduced rational denied at zero");
        }
    }
    bad=legacy;bad.denominator=16000;
    need(!sourceRowsFor(frames,bad)&&!filterRowsFor(filter,bad),"legacy Matroska16 cannot acquire MOV rational");
    const auto pcm=QByteArray::fromHex("0100ffff");
    const auto hash=SourceAudioCache::hash(pcm);
    const auto packets=(QString("#hash: SHA256\n#tb 0: 1/16000\n0, 0, 0, 2, 4, %1\n").arg(hash)).toLatin1();
    const auto old=reconcile(Profile{1,32,QString(64,'a')},frames,filter,packets,pcm);
    const auto now=reconcileFor(mov,frames,filter,packets,pcm);
    need(old["version"]==1&&old["kind"]=="native_matroska_pcm16_clock"&&old["sourceTimeBase"]==QJsonObject{{"numerator",1},{"denominator",1000}}&&
        now["version"]==2&&now["kind"]=="native_mov_pcm_clock"&&now["sourceTimeBase"]==QJsonObject{{"numerator",1},{"denominator",16000}}&&
        old["decodedPcmSha256"]==hash&&now["decodedPcmSha256"]==hash,"legacy vs distinct MOV v2 schema");
}
void checkApple(const QString&path,qint64 duration,int rate,const QString&expected){
    @autoreleasepool{
        const auto utf=path.toUtf8();
        NSURL *url=[NSURL fileURLWithPath:[NSString stringWithUTF8String:utf.constData()]];
        AVURLAsset *asset=[AVURLAsset URLAssetWithURL:url options:@{
            AVURLAssetPreferPreciseDurationAndTimingKey:@YES,
            AVURLAssetReferenceRestrictionsKey:@(AVAssetReferenceRestrictionForbidAll)}];
        NSArray<AVAssetTrack*> *a=[asset tracksWithMediaType:AVMediaTypeAudio];
        NSArray<AVAssetTrack*> *v=[asset tracksWithMediaType:AVMediaTypeVideo];
        need(a.count==1&&v.count==1,"actual AVFoundation one audio+video track");
        need(exactTime(asset.duration,duration,1000)&&exactTime(a.firstObject.timeRange.start,0,rate)&&
             exactTime(a.firstObject.timeRange.duration,duration,1000)&&exactTime(v.firstObject.timeRange.start,0,1000),
             "actual AVFoundation native source track clocks");
        NSError *error=nil;
        AVAssetReader *reader=[[AVAssetReader alloc] initWithAsset:asset error:&error];
        need(reader!=nil,"native AVAssetReader");
        // Nil outputSettings requests source-format LPCM, not a resampler.
        AVAssetReaderTrackOutput *audio=[[AVAssetReaderTrackOutput alloc] initWithTrack:a.firstObject outputSettings:nil];
        audio.alwaysCopiesSampleData=NO;
        need([reader canAddOutput:audio],"native audio output");[reader addOutput:audio];
        need([reader startReading],"native AVFoundation start");
        QByteArray bytes;qint64 samples=0;
        while(CMSampleBufferRef buf=[audio copyNextSampleBuffer]){
            auto release=qScopeGuard([&]{CFRelease(buf);});
            auto fmt=CMSampleBufferGetFormatDescription(buf);
            const auto d=fmt?CMAudioFormatDescriptionGetStreamBasicDescription(fmt):nullptr;
            const auto n=CMSampleBufferGetNumSamples(buf);
            need(d&&d->mFormatID==kAudioFormatLinearPCM&&d->mSampleRate==rate&&d->mChannelsPerFrame==1&&d->mBitsPerChannel==16&&
                d->mBytesPerFrame==2&&(d->mFormatFlags&kAudioFormatFlagIsSignedInteger)&&!(d->mFormatFlags&kAudioFormatFlagIsBigEndian)&&
                !(d->mFormatFlags&kAudioFormatFlagIsFloat)&&n>0&&n<=duration*rate/1000-samples,
                "actual native signed little-endian PCM shape");
            need(exactTime(CMSampleBufferGetPresentationTimeStamp(buf),samples,rate),"actual native AV sample timestamp");
            CMBlockBufferRef block=CMSampleBufferGetDataBuffer(buf);
            need(block&&CMBlockBufferGetDataLength(block)==size_t(n)*2,"actual native AV sample bytes");
            const auto offset=bytes.size();bytes.resize(offset+qsizetype(n)*2);
            need(CMBlockBufferCopyDataBytes(block,0,size_t(n)*2,bytes.data()+offset)==kCMBlockBufferNoErr,"actual native AV raw audio");
            samples+=n;
        }
        need(reader.status==AVAssetReaderStatusCompleted&&samples==duration*rate/1000&&SourceAudioCache::hash(bytes)==expected,
            "actual Apple native PCM equals independent source bytes");
        AVAssetImageGenerator *gen=[AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
        gen.appliesPreferredTrackTransform=YES;gen.requestedTimeToleranceBefore=kCMTimeZero;gen.requestedTimeToleranceAfter=kCMTimeZero;
        for(int k=0;k<3;k++){
            // Predeclared inside each exact 1/3-duration color region.
            const qint64 t=duration/3*k+200; // 2400/3 and 7400/3: B use exact video frames below
            const qint64 frame=((t+20)/40);const qint64 at=frame*40;
            CMTime actual=kCMTimeInvalid;
            CGImageRef image=[gen copyCGImageAtTime:CMTimeMake(at,1000) actualTime:&actual error:&error];
            const auto pix=nativeImage(image);if(image)CGImageRelease(image);
            need(exactTime(actual,at,1000)&&rgbDominant(pix,k),"real native AV exact image PTS/color");
            need(rgbDominant(MediaEngine::sourceVideoFrame(path,at,160),k),"normal MediaEngine actual frame decode");
        }
        const auto probe=MediaEngine::probe(path);
        need(probe["kind"]=="video"&&probe["durationMs"]==duration&&probe["hasAudio"]==true&&probe["width"]==160&&probe["height"]==90,
            "normal Mac MediaEngine actual admission");
        std::cout<<"NATIVE_AVFOUNDATION_PCM_AND_FRAME_PASS rate="<<rate<<" samples="<<samples<<" frame_points=3\n";
    }
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        const auto args=app.arguments();pureLedgerGuards();
        if(args.size()==1){std::cout<<"SOURCE_MOV_PCM_PURE_GUARDS_PASS\n";return 0;}
        need(args.size()==6,"<A|B> <synthetic-mov> <source-sha> <gold-json> <gold-sha>");
        const auto mode=args[1],path=args[2],digest=args[3];
        need(mode=="A"||mode=="B","exact predeclared role");const int rate=mode=="A"?16000:48000;
        const qint64 duration=mode=="A"?2400:7400,samples=duration*rate/1000;
        const auto gold=readGold(args[4],args[5]);const auto expected=gold["pcmSha256"].toString();
        need(gold["mode"]==mode&&gold["sourceSha256"]==digest&&gold["rate"]==rate&&gold["durationMs"]==duration&&
             gold["expectedSamples"]==samples&&SourceAudioCache::digestValid(expected)&&SourceAudioCache::fileDigest(path)==digest,
             "source and independent oracle identity");
        const auto live=[] {return true;};const auto runtime=SourceClock16::configured();const auto pins=SourceClock16::load(runtime,live);
        need(bool(pins),"existing exact runtime manifest");
        SourceProfileProbe::Options o;o.ffprobe=pins->probe;o.ffprobeSha256=pins->hashes.value(pins->probe);
        o.sourceSha256=digest;o.current=live;
        const auto inventory=SourceProfileProbe::inspect(path,o);
        using SM=SourceProfileProbe::SelectionMode;
        const auto selected=SourceProfileProbe::select(inventory,{SM::AbsoluteIndex,0},{SM::AbsoluteIndex,1});
        const auto call=[&](int i,int r,qint64 ms,const SourceClock16::Current&current){
            return SourceClockMov::observe(path,digest,selected,i,r,pins->probe,pins->hashes.value(pins->probe),runtime,ms,current);
        };
        need(call(2,rate,duration,live).evidence().isEmpty()&&call(1,rate,duration-1,live).evidence().isEmpty()&&
             call(1,rate,duration,[]{return false;}).evidence().isEmpty(),"wrong stream/duration/revoked owner denied");
        const auto result=call(1,rate,duration,live);const auto &ev=result.evidence();
        need(result.verify(live)&&ev["version"]==2&&ev["kind"]=="native_mov_pcm_clock"&&ev["streamIndex"]==1&&ev["sampleRate"]==rate&&
             ev["sourceTimeBase"]==QJsonObject{{"numerator",1},{"denominator",rate}}&&ev["decodedSamples"]==samples&&
             ev["decodedPcmSha256"]==expected&&ev["sourceSha256"]==digest&&ev["speechTiming"]=="not_observed"&&
             ev["sampleSpans"]==QJsonArray{QJsonObject{{"startSample",0},{"endSampleExclusive",samples}}}&&
             ev["chunks"]==gold["chunks"],"native FFmpeg source clock / exact independent PCM");
        std::cout<<"NATIVE_FFMPEG_PCM_CLOCK_PASS rate="<<rate<<" samples="<<samples<<"\n";
        checkApple(path,duration,rate,expected);
        need(result.verify(live)&&SourceAudioCache::fileDigest(path)==digest,"original source and runtime unchanged");
        std::cout<<"SOURCE_MOV_PCM_FEASIBILITY_PASS (standalone native; not Studio or export)\n";return 0;
    }catch(const std::exception&e){std::cerr<<"SOURCE_MOV_PCM_FEASIBILITY_HOLD "<<e.what()<<"\n";return 1;}
}
