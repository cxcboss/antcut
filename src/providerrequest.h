#include "finiteartifact.h"
#pragma once

#include "common.h"
#include "scopeevidence.h"
#include "clausecertificate.h"
#include "core/edits.h"
#include "core/sourceanalysis.h"
#include "core/nativevisualevidence.h"
#include "providerrebuildscope.h"
#include "providerwholescope.h"
#include "legacyscoped.h"
#include "musicplacement.h"
#include "turnexecutioncontract.h"
#include "sourcescopecertificate.h"
#include "selectedstylecomposition.h"
#include "core/readevidence.h"
#include <QCryptographicHash>
#include <QMap>
#include <QSet>
#include <cmath>

// The external planning boundary. A local worker still receives its native
// operation context, but no network/official-CLI planner serializes that
// context. Only this bounded, route-aware envelope is sent to a provider.
namespace ProviderRequest {
struct Context {
    QJsonObject job, document, authorizedRanges;
    bool sealedCreative=false, currentBinding=false, sourceAuthorized=false;
    ProviderRebuild::Inputs rebuild;
    QJsonObject musicOwnerDocument;
    QJsonObject wholeScope;
    bool ownerProjectVerified=false; // callers must supply host-local verification
    QJsonObject selectedStyleScope; // independently validated private current-timeline proof
    QJsonObject homeBatchStyleScope; // supplied by actual parent/child native proof, not worker data
    QJsonObject manualFields; // host-only index, never serialize its native keys
};
struct Result { QJsonObject envelope; QString error; explicit operator bool() const{return error.isEmpty()&&!envelope.isEmpty();} };

inline bool credentialText(const QString&s){
    static const QRegularExpression credential(QStringLiteral(R"((?:Bearer\s+[A-Za-z0-9._-]+|\bsk-[A-Za-z0-9_-]{12,}|(?:api[_ -]?key|access[_ -]?token|password|client[_ -]?secret)\s*[:=]\s*[^\s,;]+))"),QRegularExpression::CaseInsensitiveOption);
    return credential.match(s).hasMatch()||s.contains(QChar(0));
}
inline bool privateText(const QString&s){
    static const QRegularExpression path(QStringLiteral(
        R"re((?:file://|(?:^|[\s:：'"“『「([{])(?:~|\.\.?)[/\\]|(?:[A-Za-z]:)[/\\]|\\\\[^\s]+|(?<![A-Za-z0-9/])/(?!/)[^\s/\\，。；：、！？'"“”『』「」)\]}]+|(?:[A-Za-z_.~][A-Za-z0-9_.~-]*[/\\])+[\w\p{Han}.~-]+|(?:[\w\p{Han}. -]+[/\\])+[\w\p{Han}.-]+\.[A-Za-z][A-Za-z0-9]{1,9}))re"),
        QRegularExpression::CaseInsensitiveOption);
    return path.match(s).hasMatch()||credentialText(s);
}
inline bool validText(const QString&s,int max=2048){return s.size()<=max&&!privateText(s);}
inline QString basename(QString s){
    s.replace('\\','/');if(s.contains('/'))s=s.section('/',-1);return validText(s,512)?s:QString{};
}
inline QJsonObject fields(const QJsonObject&o,std::initializer_list<const char*> keys,int maxText=2048){
    QJsonObject out;
    for(auto k:keys){
        const auto v=o.value(k);
        if(v.isUndefined()||v.isObject()||v.isArray())continue;
        if(v.isString()&&!validText(v.toString(),maxText))continue;
        if(v.isDouble()&&!std::isfinite(v.toDouble()))continue;
        out[k]=v;
    }
    return out;
}
inline QJsonArray scalarArray(const QJsonValue&v,int cap=256,int maxText=2048){
    QJsonArray out;for(auto e:v.toArray()){
        if(out.size()>=cap)break;
        if(e.isString()&&!validText(e.toString(),maxText))continue;
        if(e.isBool()||e.isNull()||(e.isDouble()&&std::isfinite(e.toDouble()))||e.isString())out.append(e);
    }return out;
}
template<class F> inline QJsonArray rows(const QJsonValue&value,F f,int cap=2048){
    QJsonArray out;for(auto v:value.toArray()){
        if(out.size()>=cap)break;
        if(!v.isObject())continue;
        auto r=f(v.toObject());if(!r.isEmpty())out.append(r);
    }return out;
}
inline void arrayField(QJsonObject&out,const QJsonObject&in,const char*k,int cap=256,int maxText=2048){
    if(in.value(k).isArray())out[k]=scalarArray(in.value(k),cap,maxText);
}
inline QJsonObject geometry(const QJsonObject&o){
    return fields(o,{"x","y","width","height","left","right","top","bottom","inMs","outMs","startMs","endMs","durationMs","atMs",
        "opacity","scale","rotation","offsetX","offsetY","flipX","flipY","fit","preset","brightness","contrast","saturation","volume","gain"});
}
inline QJsonObject graphic(const QJsonObject&o){
    auto r=fields(o,{"kind","title","detail","subtitle","unit","value","theme","mode","placement","animation","fontScale","pattern","color",
        "backgroundColor","textColor","backgroundOpacity","textOpacity","opacity","index","label","durationMs","atMs","zoom","x","y"},512);
    for(auto k:{"items","data"})if(o.value(k).isArray())r[k]=rows(o.value(k),[](QJsonObject p){return fields(p,{"label","value"},512);},20);
    return r;
}
inline QJsonObject sourceVoice(const QJsonObject&o){
    auto r=fields(o,{"assetId","startMs","endMs","audioOnly","speaker","kind"});return r;
}
inline QJsonObject command(const QJsonObject&o){
    auto r=fields(o,{"type","clipId","assetId","audioId","soundId","stickerId","styleId","voicePreset","track","videoLane","startMs",
        "inMs","outMs","endMs","durationMs","atMs","gain","volume","ripple","speed","enabled","disabled","text","caption","name","kind",
        "query","clear","fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs","removeFillers","keep","prioritizeDialogue","audioTimbre",
        "fit","mode","preset","brightness","contrast","saturation","opacity","rotation","scale","offsetX","offsetY","flipX","flipY",
        "width","height","fps","stickerX","stickerY","stickerWidth","stickerHeight","stickerPadding","stickerFontSize","stickerRadius","stickerMotion","stickerMotionMs","stickerScale","stickerText","stickerTextColor","stickerBackgroundColor",
        "stickerBackgroundOpacity","stickerTextOpacity","stickerOpacity","rateWPM","voice","sourceDurationMs","audioDetached",
        "transitionId","rightClipId","transitionDurationMs","position","duration","scope","replace","start","end","label",
        "volumeDb","intensity","stickerColor","stickerRotation","temperature","tint","highlights","shadows","whites","blacks","sharpness","vignette",
        "scaleX","scaleY","positionX","positionY","fontSize","fontFamily","color","verticalAlign","horizontalAlign","bold","italic","underline",
        "letterSpacing","lineSpacing","backplate","backplateColor","backplateOpacity","outlineEnabled","outlineColor","outlineWidth","outlineJoin"},4096);
    if(!r.value("type").isString())return {};
    for(auto k:{"clipIds","assetIds","replaceVoiceClipIds","captionLines","audioEffects"})arrayField(r,o,k,256,4096);
    for(auto k:{"graphic","graphicPatch","graphicPoint","motion"})if(o.value(k).isObject())r[k]=graphic(o.value(k).toObject());
    for(auto k:{"crop","transform","filter","workRange"})if(o.value(k).isObject())r[k]=geometry(o.value(k).toObject());
    if(o.value("sourceVoice").isObject())r["sourceVoice"]=sourceVoice(o.value("sourceVoice").toObject());
    if(o.value("segments").isArray())r["segments"]=rows(o.value("segments"),[](QJsonObject s){
        return fields(s,{"assetId","clipId","startMs","inMs","durationMs","volume","speed","track","endMs"},1024);
    });
    return r;
}
inline QJsonObject clip(const QJsonObject&o,bool content,bool detail=true){
    auto r=fields(o,{"id","editRef","assetId","track","videoLane","videoLaneOrder","startMs","inMs","durationMs","volume","disabled",
        "speed","sourceDurationMs","fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs","audioDetached","autoReadingMs",
        "mixDb","audioTimbre","separatedFrom","audioStem","libraryAudioKind","opacity","rotation","fit","scale","offsetX","offsetY",
        "flipX","flipY","paragraphVoiceId","voiceClipId","captionClipId","stickerId","stickerX","stickerY","stickerWidth","stickerHeight","stickerPadding","stickerFontSize","stickerRadius","stickerMotion","stickerMotionMs","stickerScale",
        "stickerTextColor","stickerBackgroundColor","stickerBackgroundOpacity","stickerTextOpacity","stickerOpacity",
        "voicePreset","styleId","captionStyleId","transitionId","transitionDurationMs","scaleX","scaleY","positionX","positionY",
        "temperature","tint","saturation","brightness","contrast","highlights","shadows","whites","blacks","sharpness","vignette",
        "fontSize","fontFamily","color","verticalAlign","horizontalAlign","bold","italic","underline","letterSpacing","lineSpacing",
        "backplate","backplateColor","backplateOpacity","outlineEnabled","outlineColor","outlineWidth","outlineJoin","stickerColor","stickerRotation"});
    if(!detail)r=fields(o,{"id","editRef","assetId","track","videoLane","videoLaneOrder","startMs","inMs","durationMs","volume","disabled","speed","sourceDurationMs"});
    if(detail&&o.value("crop").isObject())r["crop"]=geometry(o.value("crop").toObject());
    if(detail&&o.value("mixEnvelope").isArray())r["mixEnvelope"]=rows(o.value("mixEnvelope"),[](QJsonObject m){return fields(m,{"atMs","timeMs","startMs","endMs","gain","volume","db","mixDb"});});
    if(detail)arrayField(r,o,"audioEffects");
    if(content){
        for(auto k:{"text","stickerText"})if(o.value(k).isString()&&validText(o.value(k).toString(),4096))r[k]=o.value(k);
        for(auto k:{"graphic","motion"})if(o.value(k).isObject())r[k]=graphic(o.value(k).toObject());
    }
    return r;
}
inline QJsonObject asset(const QJsonObject&o,bool name,bool content){
    auto r=fields(o,{"id","editRef","kind","durationMs","width","height","fps","hasAudio","inTimeline","sourceAvailable","analysisStatus",
        "audioSampleRate","audioChannels","size","videoCodec","audioCodec","codec","codecName","sampleRate","channels","audioStream","pixelFormat"});
    arrayField(r,o,"unknownMetadataFields");
    if(name&&o.value("name").isString()){
        const auto n=basename(o.value("name").toString());if(!n.isEmpty())r["name"]=n;
    }
    if(content){
        for(auto k:{"motion","graphic","sticker"})if(o.value(k).isObject())r[k]=graphic(o.value(k).toObject());
        if(o.value("audioLibrary").isObject())r["audioLibrary"]=fields(o.value("audioLibrary").toObject(),{"id","kind","title","durationMs"});
    }
    return r;
}
inline QJsonObject observation(const QJsonObject&o){
    auto r=fields(o,{"id","source","modality","startMs","endMs","literal","uncertain","literalMatch","timeDomain","distinctFrameCount"},4096);
    if(!r.value("id").isString()||!r.value("literal").isString()||!r.value("source").isString()||!r.value("modality").isString())return {};
    arrayField(r,o,"sampleTimesMs",16);return r;
}
inline QJsonObject readEvidence(const QJsonObject&o){
    auto r=fields(o,{"version","turnId","contract"},2048);
    if(r.value("version")!=1||!r.value("turnId").isString())return {};
    r["modes"]=fields(o.value("modes").toObject(),{"version","speech","visual","visualText","visualScene","visualTone","compare","crossSources",
        "captionCompare","exactFact","strict","literalQuery"},512);
    r["observations"]=rows(o.value("observations"),observation,64);
    if(o.value("selectionPurposes").isArray())r["selectionPurposes"]=rows(o.value("selectionPurposes"),[](QJsonObject p){
        auto a=fields(p,{"speech","visualText","visualScene","visualTone","literalQuery"},512);arrayField(a,p,"sources",64);return a;
    },32);
    return r;
}
inline QJsonObject speechCue(const QJsonObject&o){
    auto r=fields(o,{"startMs","endMs","text","speaker","origin","uncertain","soundLabel","factSensitive","verificationStatus",
        "meanTokenProbability","criticalTokenProbabilityMin","peakDbfs","rmsDbfs","audioOnly","reason"},2048);
    arrayField(r,o,"reviewReasons",16,128);return r;
}
inline bool contained(const QJsonArray&r,qint64 start,qint64 end,qint64 sample=-1){
    if(start<0||end<=start)return false;
    for(auto v:r){const auto x=v.toObject();const auto a=x.value("startMs").toInteger(-1),b=x.value("endMs").toInteger(-1);
        if(a<=start&&end<=b&&(sample<0||(sample>=start&&sample<end)))return true;}
    return false;
}
inline QJsonObject analysisRow(const QJsonObject&o){
    auto out=fields(o,{"assetId","cached"},256);
    out["sourceRanges"]=rows(o.value("sourceRanges"),[](QJsonObject r){return fields(r,{"startMs","endMs"});});
    const auto in=o.value("analysis").toObject();
    const auto ranges=o.value("sourceRanges").toArray();
    auto analysis=fields(in,{"durationMs","hasAudio","source","visualTextEvidenceVersion","nativeVisualEvidenceVersion"},1024);
    analysis["segments"]=rows(in.value("segments"),[&](QJsonObject s){
        if(!contained(ranges,s.value("startMs").toInteger(-1),s.value("endMs").toInteger(-1),s.value("sampleMs").toInteger(-1)))
            return QJsonObject{};
        auto r=fields(s,{"startMs","endMs","sampleMs","description","localDescription","tone","visualProvider"},1024);
        arrayField(r,s,"ocr",20,512);
        if(s.value("labels").isArray())r["labels"]=rows(s.value("labels"),[](QJsonObject l){return fields(l,{"label","confidence"},256);},24);
        return r;
    },8192);
    if(in.value("audio").isObject()){
        const auto audio=in.value("audio").toObject();
        auto a=fields(audio,{"status","factEvidenceVersion","speakerCount","speakerStatus","longComparisonWindows","longComparisonMs"});
        for(auto k:{"speech","levels","speakers","voiceReferences","unverifiedAudioRanges"})
            if(audio.value(k).isArray())a[k]=rows(audio.value(k),[&](QJsonObject q){
                return contained(ranges,q.value("startMs").toInteger(-1),q.value("endMs").toInteger(-1))?speechCue(q):QJsonObject{};
            },8192);
        analysis["audio"]=a;
    }
    out["analysis"]=analysis;return out;
}
inline QJsonObject style(const QJsonObject&o){
    auto r=fields(o,{"id","name","writing","writingExample","learnedWritingExample","pace","voice","editNotes"},4096);
    if(o.value("features").isObject())r["features"]=fields(o.value("features").toObject(),{"rateWPM","addressStyle","questionStyle","exclamationStyle"});
    if(o.value("referenceStudy").isObject()){
        const auto a=o.value("referenceStudy").toObject();auto p=fields(a,{"summary","writingExample","rateWPM","voiceName"},1024);
        for(auto k:{"writingRules","editingRules"})arrayField(p,a,k,8,512);
        if(a.value("examples").isArray())p["examples"]=rows(a.value("examples"),[](QJsonObject e){return fields(e,{"frame","scene","reason","intent","edit"},512);},8);
        r["referenceStudy"]=p;
    }
    return r;
}
inline QJsonObject typedBinding(const QJsonObject&o){return fields(o,{"project_id","revision","turn_id"});}
inline QJsonObject typedOperation(const QJsonObject&o){
    return fields(o,{"op","clip_id","in_ms","duration_ms","gain","fade_in_ms","fade_out_ms","text"},4096);
}
// Text-only independent review uses actual local observations/OCR, not a
// previous model's generic description. These source labels originate in
// the existing native Mac/Windows decoders, not provider plan output.
inline QString nativeFrameTone(const QJsonObject&frame,const QJsonObject&analysis){
    const auto source=analysis.value("source").toString();
    const bool local=source=="Apple Vision · 本地抽帧",
        enriched=source.startsWith("AVFoundation + ")&&!frame.value("visualProvider").toString().isEmpty(),
        windowsNative=source.startsWith("FFmpeg + ")&&analysis.value("nativeVisualEvidenceVersion")==NativeVisualEvidence::version;
    // VisionProvider only enriches description; native frameEvidence
    // independently measures these exact categories before the call.
    const auto tone=frame.value("tone").toString();
    return (local||enriched||windowsNative)&&NativeVisualEvidence::knownTone(tone)?tone:QString();
}
inline QString wholeFrameFact(const QJsonObject&frame,const QJsonObject&analysis){
    QStringList facts;
    const auto tone=nativeFrameTone(frame,analysis);
    if(!tone.isEmpty())facts<<QStringLiteral("本机测得画面主色调：")+tone;
    QStringList ocr;
    for(auto v:frame.value("ocr").toArray())if(v.isString()&&!v.toString().trimmed().isEmpty()&&validText(v.toString(),512))ocr<<v.toString();
    if(!ocr.isEmpty()){
        const auto joined=QStringLiteral("画面文字：")+ocr.join("、").left(200);
        if(validText(joined,1024))facts<<joined;
    }
    const auto local=frame.value("localDescription").toString().trimmed();
    if(!local.isEmpty()&&validText(local,1024))facts<<local.left(512);
    else{
        const auto source=analysis.value("source").toString(),description=frame.value("description").toString().trimmed();
        if(frame.value("visualProvider").toString().isEmpty()&&
           (source=="Apple Vision · 本地抽帧"||source=="FFmpeg + SqueezeNet + Tesseract")&&
           !description.isEmpty()&&validText(description,1024))facts<<description.left(512);
    }
    const auto joined=facts.join("；");
    return validText(joined,1024)?joined:QString();
}
// Current safe actual frame sample times for independent factual review.
// Never synthesize a sample from a summary, a model proposal or a wider
// range. Text itself stays in the existing bounded source projection.
inline QJsonObject wholeFactSamples(const Store&db,const QJsonObject&job,const QJsonObject&observed){
    QJsonObject samples;
    for(auto v:job.value("analysis").toArray()){
        const auto record=v.toObject();const auto aid=record.value("assetId").toString();
        if(observed.value(aid)!=record.value("sourceRanges")||!observed.value(aid).isArray()||samples.contains(aid))continue;
        const auto actual=db.get(SourceAnalysis::dataSpace,record.value("ref").toString());
        const auto bounded=analysisRow({{"assetId",aid},{"sourceRanges",record.value("sourceRanges")},{"analysis",actual}}).value("analysis").toObject();
        QJsonArray times;
        for(auto s:bounded.value("segments").toArray()){
            const auto frame=s.toObject();const auto at=frame.value("sampleMs").toInteger(-1);
            if(at>=0&&!wholeFrameFact(frame,bounded).isEmpty()&&!times.contains(at))times.append(at);
        }
        samples[aid]=times;
    }
    return samples;
}
// Existing native Mac average-pixel tone is a measured fact, not
// a remote description. Expose only private current exact sample/category
// pairs for the narrowly equivalent whole-frame dominant-color objective.
inline QJsonObject wholeNativeSlotTones(const Store&db,const QJsonObject&job,const QJsonObject&observed){
    static const QMap<QString,QString> colors{{"暖红色","红"},{"暖黄色","黄"},{"绿色","绿"},{"蓝色","蓝"},{"灰色","灰"},
        {"暗色","暗色"},{"浅色","浅色"}};
    QJsonObject result;
    for(auto v:job.value("analysis").toArray()){
        const auto ref=v.toObject();const auto aid=ref.value("assetId").toString();
        if(observed.value(aid)!=ref.value("sourceRanges")||!observed.value(aid).isArray()||result.contains(aid))continue;
        const auto actual=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
        // The new deterministic whole-color guard requires a versioned
        // real local measurement of these exact authorized intervals.
        // Existing descriptive or unmeasured cached records never qualify.
        if(!NativeVisualEvidence::current(actual,observed.value(aid).toArray()))continue;
        const auto bounded=analysisRow({{"assetId",aid},{"sourceRanges",ref.value("sourceRanges")},{"analysis",actual}}).value("analysis").toObject();
        QJsonArray measured;for(auto z:bounded.value("segments").toArray()){
            const auto f=z.toObject();
            const auto color=colors.value(nativeFrameTone(f,bounded));
            const auto at=f.value("sampleMs").toInteger(-1);
            if(at>=0&&!color.isEmpty())measured.append(QJsonObject{{"sampleMs",at},{"color",color}});
        }
        if(!measured.isEmpty())result[aid]=measured;
    }
    return result;
}
inline QJsonObject typedContract(const QJsonObject&o){
    auto r=fields(o,{"version","mode","snapshotHash","verifiedReferenceTargetId","responseContract","ownerRouteMode"},4096);
    if(r.value("version")!=1)return {};
    if(o.value("binding").isObject())r["binding"]=typedBinding(o.value("binding").toObject());
    if(o.value("operations").isArray())r["operations"]=rows(o.value("operations"),[](QJsonObject a){
        auto b=fields(a,{"op","timeDomain","note"},512);arrayField(b,a,"fields",24,128);return b;
    },24);
    if(o.value("intentSpec").isObject()){
        const auto a=o.value("intentSpec").toObject();
        auto b=fields(a,{"schema_version","kind","objective","export_ticket_id","clarification"},4096);
        b["binding"]=typedBinding(a.value("binding").toObject());arrayField(b,a,"target_ids",256,128);
        b["commands"]=rows(a.value("commands"),typedOperation,128);
        b["postconditions"]=rows(a.value("postconditions"),[](QJsonObject p){
            auto q=fields(p,{"kind","clip_id"});if(p.value("fields").isObject())q["fields"]=fields(p.value("fields").toObject(),
                {"in_ms","duration_ms","gain","fade_in_ms","fade_out_ms","text","inMs","durationMs","startMs","sourceDurationMs","volume",
                    "fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs"},4096);return q;
        },128);
        r["intentSpec"]=b;
    }
    if(o.value("nativeCommands").isArray())r["nativeCommands"]=rows(o.value("nativeCommands"),command,128);
    // Typed request and response binding is exact. If an unknown future
    // contract field cannot be represented by the allowlist, do not send a
    // silently weakened version to the planner.
    return r==o?r:QJsonObject{};
}
inline bool componentAction(const QString&masked){
    const auto text=ClauseCertificate::speechHead(masked);
    // Only a current imperative with a concrete component, optionally
    // its named timeline position. This never authorizes a native write.
    static const QRegularExpression component(QStringLiteral(
        R"(^(?:(?:帮我|给我|直接|请)\s*)*(?:(?:给|在)(?:时间线开头|时间线结尾|开头|结尾|片头|片尾|当前片段|这段|所选片段)(?:上|处|位置)?\s*)?(?:加(?:上|个|一个|一张|一点|一行|一段)?|添加|新增|插入|生成|放(?:个|一个|一张)?)(?:[^，。！？?]{0,30})?(?:字幕|旁白|配音|贴纸|花字|音效|配乐|转场|标记|动画|图形)(?:[了吧啊]|一下)?$)"));
    return component.match(text).hasMatch();
}
inline QJsonObject styleForPurpose(const QJsonObject&supplied,const QString&p,bool scopeVerified){
    // A visual brief cannot expose the saved writing/voice
    // profiles merely because a protection mentions narration.
    bool writing=false,voice=false,writingHold=false,voiceHold=false;
    const auto clauses=ClauseCertificate::classify(p);
    if(clauses.complete&&scopeVerified){
        for(const auto&span:clauses.spans){
            using A=ClauseCertificate::Act;
            const auto text=ClauseCertificate::masked(p,span);
            const bool w=containsAny(text,{"字幕","文案","脚本"}),v=containsAny(text,{"旁白","配音","解说","朗读"});
            if(span.act==A::GlobalHold){writingHold=true;voiceHold=true;continue;}
            if(span.act==A::LocalHold||span.act==A::Deferred){writingHold|=w;voiceHold|=v;continue;}
            if((span.act==A::EditNow||span.act==A::Unknown)&&componentAction(text)){
                // The accepted object, not any incidental role word in its
                // description, determines which saved dimension is needed.
                static const QRegularExpression writeObject(QStringLiteral(R"((?:字幕)(?:[了吧啊]|一下)?$)"));
                static const QRegularExpression voiceObject(QStringLiteral(R"((?:旁白|配音)(?:[了吧啊]|一下)?$)"));
                writing|=writeObject.match(ClauseCertificate::speechHead(text)).hasMatch();
                voice|=voiceObject.match(ClauseCertificate::speechHead(text)).hasMatch();
            }
        }
    }
    auto clean=fields(supplied,{"id","name","pace","editNotes"},2048);
    if(writing&&!writingHold){
        const auto w=fields(supplied,{"writing","writingExample","learnedWritingExample"},4096);
        for(auto it=w.constBegin();it!=w.constEnd();++it)clean[it.key()]=it.value();
    }
    if(voice&&!voiceHold){
        const auto v=fields(supplied,{"voice"},4096);
        for(auto it=v.constBegin();it!=v.constEnd();++it)clean[it.key()]=it.value();
    }
    return clean;
}
// An explicit present library selection has two independently visible
// pieces: a current-project bin lookup and placing a chosen video/shot on
// the current timeline. Unknown prose is never a general source permit.
inline QString librarySelectionPurpose(const QString&p){
    const auto turn=ClauseCertificate::classify(p);
    if(!turn.complete)return {};
    for(const auto &span:turn.spans){
        if(span.act==ClauseCertificate::Act::GlobalHold||span.act==ClauseCertificate::Act::Deferred)return {};
        if(span.act==ClauseCertificate::Act::LocalHold&&containsAny(ClauseCertificate::masked(p,span),{"素材库","原片","时间线","选材","镜头","放入","添加"}))return {};
    }
    static const QString source=QStringLiteral(R"((?:(?:帮我|给我|直接|请)\s*)*(?:从|在)(?:(?:当前|本工程|本项目)(?:的)?)?素材库(?:中|里)?(?:找出|找|挑选|筛选|选出|选择|挑|选|筛)(?:可用的?|合适的?|一个|一段|一条|一些|几段|几个|能用的?){0,3}(?:视频片段|视频素材|可用视频|原片|视频|镜头|片段))");
    static const QString place=QStringLiteral(R"((?:放(?:到|进|入)|添加(?:到|至)|加入|插入)(?:当前|本工程|本项目)?(?:时间线|主轨)(?:上)?)");
    static const QRegularExpression lookup("^"+source+"$");
    static const QRegularExpression combined("^"+source+"(?:并|再|然后)?"+place+"$");
    static const QRegularExpression select(QStringLiteral(R"(^(?:(?:再|然后|并|并且|接着|请|帮我)\s*)*(?:选|挑|截取|挑选|选择|抽取)(?:一个|一段|一条|合适的?|可用的?)?(?:视频片段|镜头|片段|视频|原片)(?:并|再|然后)?)")+place+"$");
    const auto eligible=[](ClauseCertificate::Act a){return a==ClauseCertificate::Act::Unknown||a==ClauseCertificate::Act::EditNow;};
    for(qsizetype n=0;n<turn.spans.size();++n){
        const auto span=turn.spans[n];
        if(!eligible(span.act))continue;
        const auto text=ClauseCertificate::speechHead(ClauseCertificate::masked(p,span));
        if(combined.match(text).hasMatch())return text;
        if(!lookup.match(text).hasMatch()||n+1>=turn.spans.size()||!eligible(turn.spans[n+1].act))continue;
        const auto next=ClauseCertificate::speechHead(ClauseCertificate::masked(p,turn.spans[n+1]));
        if(select.match(next).hasMatch())return text+"；"+next;
    }
    return {};
}
inline bool explicitLibrarySelection(const QString&p){return !librarySelectionPurpose(p).isEmpty();}
inline QString currentPurpose(const QString&p,bool actionsOnly=false){
    QStringList parts;
    for(const auto &span:ClauseCertificate::classify(p).spans){
        if(span.act==ClauseCertificate::Act::EditNow||(!actionsOnly&&span.act==ClauseCertificate::Act::QueryNow))
            parts<<ClauseCertificate::masked(p,span);
        else if(span.act==ClauseCertificate::Act::Unknown&&componentAction(ClauseCertificate::masked(p,span)))
            parts<<ClauseCertificate::masked(p,span);
    }
    const auto chosen=librarySelectionPurpose(p);if(!chosen.isEmpty()&&!parts.contains(chosen))parts<<chosen;
    return parts.join("；");
}
inline bool namedSource(const QString&purpose,const QJsonObject&asset){
    const auto name=asset.value("name").toString();
    return !name.isEmpty()&&!privateText(name)&&purpose.contains(name);
}
inline bool librarySourcePurpose(const QString&purpose){
    return containsAny(purpose,{"从素材库","素材库中","素材库里","所有原片","全部原片","所有素材","全部素材","选材","挑素材","挑镜头","全部视频"});
}
inline bool sourceAssetAuthorized(const QString&purpose,const QJsonObject&asset,bool placed,bool emptyTimeline,bool rebuild){
    return placed||namedSource(purpose,asset)||librarySourcePurpose(purpose)||emptyTimeline||rebuild;
}
inline QJsonObject library(const QJsonObject&in,const QString&prompt,bool production){
    Q_UNUSED(production);
    QJsonObject out;
    const auto current=currentPurpose(prompt,true);
    auto wants=[&](std::initializer_list<const char*> terms){
        if(!containsAny(current,terms))return false;
        for(const auto &span:ClauseCertificate::classify(prompt).spans){
            if(span.act!=ClauseCertificate::Act::LocalHold&&span.act!=ClauseCertificate::Act::GlobalHold)continue;
            if(containsAny(ClauseCertificate::masked(prompt,span),terms))return false;
        }
        return true;
    };
    const bool music=wants({"配乐","音乐","背景音乐","BGM","卡点"}),effect=wants({"音效","声音效果","提示音"});
    if(music||effect){
        if(in.value("audio").isArray())out["audio"]=rows(in.value("audio"),[&](QJsonObject v){
            if((v.value("kind")=="music"&&!music)||(v.value("kind")=="effect"&&!effect)||
               (v.value("kind")!="music"&&v.value("kind")!="effect"))return QJsonObject{};
            auto r=fields(v,{"id","title","kind","durationMs"},256);arrayField(r,v,"tags",24,128);arrayField(r,v,"scenes",24,128);return r;
        },12);
        if(in.value("onlineAudio").isObject()){
            const auto source=in.value("onlineAudio").toObject();auto a=fields(source,{"online","available","enabled","musicSource","effectSource","provider","name","kind","status"},256);
            for(auto k:{"music","effect"})if((QString(k)=="music"?music:effect)&&source.value(k).isArray())a[k]=rows(source.value(k),[](QJsonObject row){return fields(row,{"scene","query"},256);},64);
            out["onlineAudio"]=a;
        }
    }
    if(wants({"音效","声音效果","提示音"}))if(in.value("generatedSounds").isArray())out["generatedSounds"]=rows(in.value("generatedSounds"),[](QJsonObject v){
        return fields(v,{"id","name","title","kind","description","durationMs","category","scene"},256);
    },64);
    if(wants({"贴纸","花字","图形","标记","动画"}))if(in.value("stickers").isArray())out["stickers"]=rows(in.value("stickers"),[](QJsonObject v){
        return fields(v,{"id","name","editableText"},256);
    },128);
    if(wants({"转场","过渡","衔接"}))if(in.value("transitions").isArray())out["transitions"]=rows(in.value("transitions"),[](QJsonObject v){
        return fields(v,{"id","name","kind","durationMs","category","description","scene"},256);
    },128);
    if(wants({"配音","旁白","声音","朗读","音色","发音人"}))if(in.value("voices").isArray())out["voices"]=rows(in.value("voices"),[&](QJsonObject v){
        const auto id=v.value("id").toString(),name=v.value("name").toString();
        if((v.value("backend")=="learned"||id.startsWith("learned:"))&&(name.isEmpty()||!validText(name,256)||!current.contains(name)))return QJsonObject{};
        return fields(v,{"id","name","label","kind","voicePreset","locale","language","gender","provider","value"},256);
    },128);
    if(wants({"风格","音色","配音"}))if(in.value("styles").isArray()){
        auto matching=rows(in.value("styles"),[&](QJsonObject v){
            const auto name=v.value("name").toString();if(name.isEmpty()||!current.contains(name))return QJsonObject{};
            return fields(v,{"id","name"},256);
        },4);
        if(!matching.isEmpty())out["styles"]=matching;
    }
    return out;
}
inline QJsonObject review(const QJsonObject&o){
    auto r=fields(o,{"requested","done","warning","continuous","pictureContinuous","durationMs","pictureEndMs","minDurationMs","maxDurationMs",
        "status","summary","report","revision","technicalIssue","gapMs","overlapMs","audioStatus","videoCount","duplicateCount","expectedDurationMs","actualDurationMs"},1024);
    for(auto k:{"issues","warnings","errors","notices","missing","missingRequirements","expectedEffects"})arrayField(r,o,k,64,512);
    return r;
}
inline QJsonObject repairRow(const QJsonObject&o){
    auto r=fields(o,{"index","type","result","saved","revision","clipCount","durationMs","actualDurationMs","clipId","reason","changedTimeline"},512);
    if(o.value("command").isObject())r["command"]=command(o.value("command").toObject());
    return r;
}
inline bool positiveAction(const QString&p){
    return !currentPurpose(p,true).isEmpty();
}
// Legacy confirmation may review only already-durable current-round
// rows. These are projection receipts, never new edit authority.
inline bool explicitConfirmation(const QString&p){
    static const QRegularExpression confirmation(QStringLiteral(R"(^(?:是的|没错|确认|就按)(?:[，,。！!]|\s|$))"));
    return confirmation.match(p.trimmed()).hasMatch()&&!privateText(p);
}
inline QSet<QString> reviewReceiptTargets(const QJsonObject&scope,const QJsonObject&job,const QJsonObject&doc){
    if(scope.value("version")!=1||scope.value("jobId")!=job.value("id")||
       scope.value("projectId")!=job.value("projectId")||doc.value("id")!=scope.value("projectId")||
       scope.value("promptHash")!=ScopeEvidence::promptHash(job.value("prompt").toString())||
       scope.value("revision")!=doc.value("revision")||scope.value("snapshotHash").toString().size()!=64||
       scope.value("snapshotHash")!=ScopeEvidence::snapshotHash(doc)||!explicitConfirmation(job.value("prompt").toString()))return {};
    const auto rows=scope.value("rows").toObject(),roles=scope.value("roles").toObject();QSet<QString> ids;
    if(rows.isEmpty()||rows.size()>128||roles.size()!=rows.size())return {};
    for(auto it=rows.constBegin();it!=rows.constEnd();++it){
        const auto row=ScopeEvidence::referenceRow(doc,it.key());
        if(row.isEmpty()||it.value().toString().size()!=64||it.value()!=ScopeEvidence::snapshotHash(row)||!roles.value(it.key()).isArray())return {};
        for(auto role:roles.value(it.key()).toArray())if(!QStringList{"subtitle_style","trim","volume"}.contains(role.toString()))return {};
        ids.insert(it.key());
    }
    return ids;
}
inline bool confirmationRepairCommand(const QJsonObject&cmd,const QJsonObject&doc,const QSet<QString>&ids,const QJsonObject&scope){
    const auto target=cmd.value("clipId").toString(),type=cmd.value("type").toString();
    const auto row=ScopeEvidence::referenceRow(doc,target);
    if(!ids.contains(target)||row.isEmpty())return false;
    const auto roles=scope.value("roles").toObject().value(target).toArray();
    QSet<QString> allowed{"type","clipId"};
    if(type=="subtitle"&&row.value("track")=="subtitle"&&roles.contains("subtitle_style")){
        // Existing saved caption only; no new text, timing, asset, or row.
        for(auto k:{"fontSize","fontFamily","fontWeight","color","bold","italic","underline","letterSpacing","lineSpacing",
                    "verticalAlign","horizontalAlign","backplate","backplateColor","backplateOpacity","outlineEnabled","outlineColor","outlineWidth","outlineJoin"})
            allowed.insert(k);
        if(cmd.size()<3)return false;
    }else if(type=="volume"&&roles.contains("volume")){
        allowed.insert("volume");if(!cmd.value("volume").isDouble()||cmd.value("volume").toDouble()<0||cmd.value("volume").toDouble()>4)return false;
    }else if(type=="trim"&&row.value("speed").toDouble(1)==1&&roles.contains("trim")){
        allowed.insert("inMs");allowed.insert("durationMs");
        const auto start=row.value("inMs").toInteger(-1),length=row.value("durationMs").toInteger(-1);
        const auto in=cmd.value("inMs").toInteger(-1),dur=cmd.value("durationMs").toInteger(-1);
        if(start<0||length<=0||in<start||dur<=0||in>start+length||dur>start+length-in)return false;
    }else return false;
    for(auto it=cmd.constBegin();it!=cmd.constEnd();++it){
        if(!allowed.contains(it.key())||it.value().isObject()||it.value().isArray()||
           (it.value().isString()&&!validText(it.value().toString(),256)))return false;
    }
    // Native simulation is a restriction, not an approval. No unrelated
    // document/asset/clip side effect may escape this receipt.
    auto trial=doc;
    try{
        const auto label=Edit::applyTimelineAction(trial,type,cmd);
        if(label.isEmpty())Edit::apply(trial,type,cmd);else Edit::updateFrameRate(trial);
    }catch(const std::exception&){return false;}
    const auto delta=Edit::diff(doc,trial);
    for(auto v:delta){
        const auto part=v.toObject();
        if(part.value("space")!="clips"||part.value("id")!=target||!part.contains("field"))return false;
        if(type=="subtitle"&&!allowed.contains(part.value("field").toString())){
            const auto field=part.value("field").toString();
            if(!(field=="fontSizeRatio"&&cmd.contains("fontSize"))&&!(field=="outlineWidthRatio"&&cmd.contains("outlineWidth"))&&
                !(field=="captionY"&&cmd.contains("verticalAlign")))return false;
        }
        if(type=="volume"&&!QStringList{"volume","audioDetached"}.contains(part.value("field").toString()))return false;
    }
    return !delta.isEmpty();
}
// Native imported music authority supplies the unique asset, interval
// and gain. Only a present affirmative source-selection clause may disclose
// that asset's opaque metadata; no audio observations or unrelated catalog.
inline QString currentImportedMusicDirective(const QString&p,const QJsonObject&asset){
    const auto turn=ClauseCertificate::classify(p);if(!turn.complete)return {};
    using A=ClauseCertificate::Act;
    const auto name=basename(asset.value("name").toString()),file=basename(asset.value("path").toString());
    for(const auto &span:turn.spans)if(span.act==A::GlobalHold||span.act==A::Deferred)return {};
    static const QRegularExpression direct(QStringLiteral(R"(^(?:(?:帮我|给我|替我|请|直接)\s*)*(?:把|将|用|使用|采用|选择|添加|加入|替换|更换|改用|素材库|唯一))"));
    for(const auto &span:turn.spans){
        if(span.act!=A::EditNow&&span.act!=A::Unknown)continue;
        const auto masked=ClauseCertificate::masked(p,span),raw=ClauseCertificate::text(p,span);
        const bool named=(!name.isEmpty()&&raw.contains(name))||(!file.isEmpty()&&raw.contains(file));
        if(!containsAny(masked,{"配乐","音乐","BGM","bgm"})||
           !containsAny(masked,{"用作","作为","用来","使用","采用","选择","添加","加入","换成","替换","更换","改用"})||
           (!named&&!containsAny(masked,{"素材库","已导入","导入的","本地音频","音频素材"})))continue;
        if(span.act==A::EditNow||direct.match(ClauseCertificate::speechHead(masked)).hasMatch()||
           (named&&((!name.isEmpty()&&masked.trimmed().startsWith(name))||(!file.isEmpty()&&masked.trimmed().startsWith(file)))))return raw;
    }
    return {};
}
// Read-only aliases have no reverse map or execution meaning. Protect
// actual known native identities in free text, rather than pattern-matching
// all UUID-like user literals. Short synthetic/legacy IDs use token bounds.
class DialogueIdentityFence {
    QSet<QString> ids;
public:
    DialogueIdentityFence(const QJsonObject&actual,const QJsonObject&job,const QJsonObject&cert){
        auto add=[&](const QJsonValue&v){if(v.isString()&&!v.toString().isEmpty())ids.insert(v.toString());};
        add(actual.value("id"));add(job.value("id"));add(job.value("messageId"));add(cert.value("turnId"));
        for(auto key:{"clips","assets"})for(auto v:actual.value(key).toArray()){
            const auto row=v.toObject();
            for(auto field:{"id","assetId","videoLane","paragraphVoiceId","voiceClipId","captionClipId",
                            "separatedFrom","transcribedFrom","pairId","contentId","contentSignature"})
                add(row.value(field));
        }
    }
    bool collides(const QString&text)const{
        for(const auto&id:ids){
            if(id.size()>=8){if(text.contains(id,Qt::CaseInsensitive))return true;}
            else{
                const QRegularExpression r(QStringLiteral("(?<![A-Za-z0-9_])")+QRegularExpression::escape(id)+
                    QStringLiteral("(?![A-Za-z0-9_])"),QRegularExpression::CaseInsensitiveOption);
                if(r.match(text).hasMatch())return true;
            }
        }
        return false;
    }
    QString alias(const QString&role,int ordinal)const{
        auto name=role+QStringLiteral("-ref-")+QString::number(ordinal);
        // A deliberately colliding native ID cannot become an outbound alias.
        for(int attempt=0;collides(name)&&attempt<16;++attempt){
            const auto seed=(role+QString::number(ordinal)+QStringLiteral(":")+QString::number(attempt)).toUtf8();
            name=QString::fromLatin1(QCryptographicHash::hash(seed,QCryptographicHash::Sha256).toHex());
        }
        return collides(name)?QString{}:name;
    }
    QJsonObject safeRow(QJsonObject row)const{
        for(const auto&key:row.keys()){
            const auto v=row.value(key);
            if(v.isArray()||v.isObject()||(v.isString()&&(!validText(v.toString(),4096)||collides(v.toString()))))
                row.remove(key);
        }
        return row;
    }
};
// A dialogue has no native plan authority. Its metadata is constructed
// from the actual current project and the owner-query role/field only.
// No picture, speech, paths, style, history, library or unrelated rows.
inline QJsonObject dialogueProject(const QJsonObject&r,const QJsonObject&actual,const QJsonObject&job){
    const auto cert=job.value("turnExecutionContract").toObject();
    if(!TurnExecutionContract::dialogue(cert)||!TurnExecutionContract::documentCurrent(cert,actual)||
       cert.value("ownerHash")!=ScopeEvidence::promptHash(r.value("prompt").toString())||
       r.value("dialogueContract")!=TurnExecutionContract::schema())return {};
    const auto p=r.value("prompt").toString(),purpose=TurnExecutionContract::dialoguePurpose(p);
    const auto rawPurpose=TurnExecutionContract::dialoguePurpose(p,false);
    const DialogueIdentityFence identity(actual,job,cert);
    if(identity.collides(p)||!validText(p,20000))return {};
    auto out=fields(actual,{"revision"});
    if(!out.value("revision").isDouble())return {};
    if(cert.value("kind")=="hold")return out;
    const auto observation=ObservationNeed::inspect(p);
    bool metadata=false,simulation=ObservationNeed::matches(purpose,"^(?:如果|假设|假如|若是|要是)");
    for(const auto&q:observation.purposes){
        metadata|=q.kind==ObservationNeed::Kind::Metadata;
        simulation|=q.kind==ObservationNeed::Kind::Simulation;
    }
    // Literal read of existing caption text is document metadata, not OCR.
    const bool timing=containsAny(purpose,{"时长","长度","多少秒","多少毫秒","多长","入点","出点","时间","位置","开始","结束","空隙","重叠"});
    const bool sizeFields=containsAny(purpose,{"分辨率","宽度","高度","画幅","比例"});
    const bool fpsField=containsAny(purpose,{"帧率","FPS","fps"});
    const bool dimensions=sizeFields||fpsField;
    const bool gain=containsAny(purpose,{"音量","增益","分贝","声音大小"});
    const bool speed=containsAny(purpose,{"速度","倍速","语速"});
    const bool codec=containsAny(purpose,{"编码","采样率","声道","文件格式","码率"});
    const bool fileSize=containsAny(purpose,{"文件大小","占用空间","多少空间","多大文件","多少MB","多少兆","文件容量","体积"});
    const bool names=containsAny(purpose,{"名称","名字","叫什么","文件名","素材名","项目名","工程名","有哪些素材","列出素材"});
    const bool count=containsAny(purpose,{"有几个","有几条","有多少","数量","个数","多少条","多少个","多少段","几段","几条"});
    const bool text=!simulation&&containsAny(purpose,{"字幕内容","字幕文字","旁白内容","文案内容","哪句话","第几行","文字是什么","字幕是什么"});
    if(!metadata&&!simulation&&!timing&&!dimensions&&!gain&&!speed&&!codec&&!fileSize&&!names&&!count&&!text)return out;
    const auto req=ScopeEvidence::inspect(rawPurpose,!actual.value("clips").toArray().isEmpty());
    auto ids=ScopeEvidence::targets(actual,req,false);
    if(!req.mentions.isEmpty()&&ids.size()!=req.mentions.size())return out;
    const auto locator=OwnerLocator::inspect(rawPurpose);
    if(locator.hasLiteral){
        if(!locator.complete)return out;
        QSet<QString> literalIds;
        for(const auto&l:locator.literals){
            if(l.protectedTarget)continue;
            const auto matched=OwnerLocator::resolveVisible(actual,l);if(!matched.valid())return out;
            literalIds.insert(matched.id);
        }
        if(!ids.isEmpty()&&!literalIds.isEmpty()&&ids!=literalIds)return out;
        ids.unite(literalIds);
    } // an ambiguous visible target is not a bulk grant
    const bool deictic=req.currentObject||ObservationNeed::matches(purpose,"(?:这段|这个|这条|当前选中|所选)(?:的视频|视频|音频|片段|镜头|字幕|旁白|配音|录音)");
    if(deictic){
        auto selected=job.value("selectedClipIds").toArray();
        if(selected.isEmpty()&&job.value("selectedClipId").isString()&&!job.value("selectedClipId").toString().isEmpty())selected.append(job.value("selectedClipId"));
        if(selected.size()!=1||ScopeEvidence::referenceRow(actual,selected.first().toString()).isEmpty())return out;
        ids.insert(selected.first().toString());
    }
    const bool sourceMetadata=codec||fileSize||containsAny(purpose,{"素材库","原片","文件","素材名","素材名称"});
    const auto binLabel=ReadEvidence::explicitImportedLabel(rawPurpose);
    const bool allSources=sourceMetadata&&binLabel.isEmpty()&&containsAny(purpose,{"所有素材","全部素材","素材数量","有多少素材","所有文件","全部文件","有哪些素材","列出素材"});
    QSet<QString> named,assetIds;
    if(!binLabel.isEmpty()){
        if(!OwnerLocator::safeLiteral(binLabel))return out;
        for(auto v:actual.value("assets").toArray()){
            const auto a=v.toObject();if(a.value("name")==binLabel&&Edit::isImportedAsset(a))named.insert(a.value("id").toString());
        }
        if(named.size()!=1)return out;
    }
    for(auto v:actual.value("assets").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        const auto name=row.value("name").toString();
        if(!name.isEmpty()&&validText(name,512)){
            const QRegularExpression literal(QStringLiteral("(?<![\\w.-])")+QRegularExpression::escape(name)+QStringLiteral("(?![\\w.-])"),
                QRegularExpression::UseUnicodePropertiesOption);
            if(binLabel.isEmpty()&&literal.match(purpose).hasMatch())named.insert(id);
        }
    }
    if(named.size()>1&&!allSources)return out;
    if(!named.isEmpty())assetIds=named;
    // A hypothetical control/capability question needs no project rows.
    // Only an actually resolved current geometry target can contribute to
    // a simulation about a concrete existing clip.
    const bool simulationGeometry=simulation&&!ids.isEmpty()&&(timing||gain||speed||dimensions);
    if(simulation&&!simulationGeometry)return out;
    const bool explicitRole=containsAny(purpose,{"旁白","配音","字幕","音频","音轨","原声","配乐","音乐","视频","镜头","画面","片段"});
    QSet<QString> roles;
    if(containsAny(purpose,{"旁白","配音"}))roles.insert("voice");
    if(purpose.contains("字幕"))roles.insert("subtitle");
    if(containsAny(purpose,{"音频","音轨","配乐","音乐"}))roles.insert("audio");
    if(containsAny(purpose,{"视频","镜头","画面","片段","原声"}))roles.insert("video");
    if(containsAny(purpose,{"音量","原声"})&&roles.isEmpty())roles.insert("video");
    const bool projectMetadata=containsAny(purpose,{"项目","工程","草稿","成片","整片","全片","整个时间线"});
    if(projectMetadata||(!explicitRole&&!sourceMetadata&&ids.isEmpty())){
        if(sizeFields)for(auto k:{"width","height"})if(actual.contains(k))out[k]=fields(actual,{k}).value(k);
        if(fpsField&&actual.contains("fps"))out["fps"]=actual.value("fps");
        if(timing)out["durationMs"]=Edit::filmEnd(actual);
        if(names&&projectMetadata){const auto n=basename(actual.value("name").toString());if(!n.isEmpty())out["name"]=n;}
        for(auto k:{"createdAt","updatedAt"})if(containsAny(purpose,{"创建","更新","日期"})&&validText(actual.value(k).toString(),128))out[k]=actual.value(k);
        out=identity.safeRow(out);
    }
    if(!ids.isEmpty()||(!roles.isEmpty()&&!sourceMetadata&&named.isEmpty())){
        const bool aggregate=count||containsAny(purpose,{"最长","最短","平均","总共","总时长","所有","全部","哪些","每条","每段","各段","各条","分别","合计"});
        if(ids.isEmpty()&&!aggregate){
            int matches=0;
            for(auto v:actual.value("clips").toArray())if(roles.contains(v.toObject().value("track").toString()))++matches;
            if(matches!=1)return out;
        }
        QJsonArray clips;
        for(auto v:actual.value("clips").toArray()){
            const auto c=v.toObject();
            const auto id=c.value("id").toString(),aid=c.value("assetId").toString();
            if((!ids.isEmpty()&&!ids.contains(id))||(!roles.isEmpty()&&!roles.contains(c.value("track").toString())))continue;
            // Never return an unnamed broad role set solely for operational help.
            if(ids.isEmpty()&&!timing&&!gain&&!speed&&!text&&!count&&!dimensions)continue;
            auto row=fields(c,{"track"});
            if(timing||simulationGeometry){for(auto k:{"startMs","inMs","durationMs","sourceDurationMs","speed","disabled"})if(c.contains(k))row[k]=fields(c,{k}).value(k);}
            if(gain&&c.contains("volume"))row["volume"]=c.value("volume");
            if(speed&&c.contains("speed"))row["speed"]=c.value("speed");
            if(text&&(c.value("track")=="subtitle"||c.value("track")=="voice")&&c.value("text").isString()&&validText(c.value("text").toString(),4096))
                row["text"]=c.value("text");
            if(dimensions||sourceMetadata)assetIds.insert(aid);
            row=identity.safeRow(row);
            const auto alias=identity.alias("clip",clips.size()+1);if(alias.isEmpty())return {};
            row["id"]=alias;clips.append(row);
            if(clips.size()>=250)break;
        }
        if(simulationGeometry&&ids.size()==1&&containsAny(purpose,{"空隙","重叠","后续片段","后一段","下一段"})){
            const auto current=ScopeEvidence::referenceRow(actual,*ids.cbegin());
            const auto start=current.value("startMs").toInteger(-1);
            QJsonObject next;
            for(auto v:actual.value("clips").toArray()){
                const auto c=v.toObject();const auto at=c.value("startMs").toInteger(-1);
                if(c.value("id")==current.value("id")||c.value("track")!=current.value("track")||
                   c.value("videoLane")!=current.value("videoLane")||c.value("disabled").toBool()||at<start||at<0)continue;
                if(next.isEmpty()||at<next.value("startMs").toInteger())next=c;
            }
            if(!next.isEmpty()){
                auto row=identity.safeRow(fields(next,{"track","startMs","durationMs"}));
                const auto alias=identity.alias("clip",clips.size()+1);if(alias.isEmpty())return {};
                row["id"]=alias;clips.append(row);
            }
        }
        if(count)out["matchingClipCount"]=clips.size();
        if(!clips.isEmpty())out["clips"]=clips;
    }
    if(sourceMetadata||dimensions){
        QJsonArray assets;
        for(auto v:actual.value("assets").toArray()){
            const auto a=v.toObject();const auto id=a.value("id").toString();
            if(!assetIds.contains(id)&&!allSources)continue;
            auto row=fields(a,{"kind"});
            if(timing)row["durationMs"]=a.value("durationMs");
            if(sizeFields)for(auto k:{"width","height"})if(a.contains(k))row[k]=fields(a,{k}).value(k);
            if(fpsField&&a.contains("fps"))row["fps"]=a.value("fps");
            if(codec)for(auto k:{"videoCodec","codec","codecName","audioCodec","sampleRate","audioSampleRate","channels","audioChannels"})if(a.contains(k))row[k]=fields(a,{k}).value(k);
            if(fileSize&&a.value("size").isDouble())row["size"]=a.value("size");
            if(names&&(allSources||named.contains(id))){const auto n=basename(a.value("name").toString());if(!n.isEmpty())row["name"]=n;}
            row=identity.safeRow(row);
            const auto alias=identity.alias("asset",assets.size()+1);if(alias.isEmpty())return {};
            row["id"]=alias;assets.append(row);if(assets.size()>=250)break;
        }
        if(count&&allSources)out["matchingAssetCount"]=assets.size();
        if(!assets.isEmpty())out["assets"]=assets;
    }
    return out;
}
inline Result envelope(const QJsonObject&payload){
    const auto bytes=QJsonDocument(payload).toJson(QJsonDocument::Compact);
    if(bytes.isEmpty()||bytes.size()>32*1024*1024)return {{},QStringLiteral("本轮可核对的模型资料过多，请分批处理。")};
    const auto digest=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
    return {QJsonObject{{"version",1},{"payloadJson",QString::fromUtf8(bytes)},{"sha256",digest}},{}};
}
// Purpose-specific editor information for a current, already identified
// finite shortening request. A trim that cannot move other rows requires
// just the target timing and one source observation; no other track or media
// properties help the planner make this edit. The native editor still checks
// and applies any resulting trim with its existing scope and receipt path.
inline Result directionalProject(const QJsonObject&r,const Context&ctx,
                                 const QJsonObject&turn,const QJsonObject&cert){
    auto bad=[](const QString&reason){return Result{{},reason};};
    const auto actual=ctx.document,project=r.value("project").toObject();
    const auto pid=actual.value("id").toString(),rid=cert.value("rowId").toString();
    const auto prompt=r.value("prompt").toString();
    if(!ctx.currentBinding||!ctx.sourceAuthorized||!SourceScope::finiteDirectional(cert,turn)||
       !ScopeEvidence::matches(ctx.job.value("scopeAtSend").toObject(),pid,ctx.job.value("messageId").toString(),prompt,actual)||
       !TurnExecutionContract::documentCurrent(turn,actual)||turn.value("ownerHash")!=ScopeEvidence::promptHash(prompt)||
       cert.value("projectId")!=actual.value("id")||project.value("id")!=actual.value("id")||project.value("revision")!=actual.value("revision")||
       ctx.authorizedRanges!=cert.value("ranges").toObject()||ctx.authorizedRanges.size()!=1||
       r.value("executionMode")!=QStringLiteral("plan")||r.value("pendingExport").toBool())
        return bad("请重新确认原片范围。");
    const auto row=ScopeEvidence::referenceRow(actual,rid);
    const auto aid=row.value("assetId").toString();
    if(pid.isEmpty()||rid.isEmpty()||aid.isEmpty()||row.value("track")!=QStringLiteral("video")||
       row.value("disabled").toBool()||cert.value("rowHash").toString().size()!=64||cert.value("assetHash").toString().size()!=64||
       ScopeEvidence::snapshotHash(row)!=cert.value("rowHash")||
       ScopeEvidence::referenceAssetHash(actual,row)!=cert.value("assetHash")||!ctx.authorizedRanges.contains(aid))
        return bad("请重新确认目标片段。");
    const auto a=ReadEvidence::findAsset(actual,aid);
    if(a.value("kind")!=QStringLiteral("video"))return bad("没有可核对的原片。");
    QJsonObject rowAlias,assetAlias;
    for(auto v:project.value("clips").toArray())if(v.toObject().value("id")==rid){
        if(!rowAlias.isEmpty())return bad("目标片段重复。");rowAlias=v.toObject();
    }
    for(auto v:project.value("assets").toArray())if(v.toObject().value("id")==aid){
        if(!assetAlias.isEmpty())return bad("目标素材重复。");assetAlias=v.toObject();
    }
    if(rowAlias.isEmpty()||assetAlias.isEmpty())return bad("没有可核对的目标片段。");
    QJsonObject currentRef;
    for(auto v:r.value("analysis").toArray()){
        const auto ref=v.toObject();
        if(ref.value("assetId")!=aid)continue;
        if(!currentRef.isEmpty()||ref.value("sourceRanges")!=ctx.authorizedRanges.value(aid)||
           !SourceScope::directionalObservationCurrent(cert,aid,ref.value("analysis").toObject()))
            return bad("原片观察待核对。");
        currentRef=analysisRow(ref);
    }
    if(currentRef.isEmpty())return bad("暂缺原片观察，请重试。");
    // Only visual data. A previously cached audio record or another placed
    // source is not useful for this particular owner request.
    auto measured=currentRef.value("analysis").toObject();measured.remove("audio");
    if(measured.value("segments").toArray().isEmpty())return bad("暂缺原片观察，请重试。");
    currentRef["analysis"]=measured;
    auto clip=fields(row,{"id","assetId","track","videoLane","startMs","inMs","durationMs","sourceDurationMs","speed"});
    auto asset=fields(a,{"id","kind","durationMs"});
    if(rowAlias.value("editRef").isString()&&validText(rowAlias.value("editRef").toString(),32))clip["editRef"]=rowAlias.value("editRef");
    if(assetAlias.value("editRef").isString()&&validText(assetAlias.value("editRef").toString(),32))asset["editRef"]=assetAlias.value("editRef");
    asset["sourceAvailable"]=true;
    auto proj=fields(actual,{"id","revision","fps"});proj["clips"]=QJsonArray{clip};proj["assets"]=QJsonArray{asset};
    QJsonObject out{{"prompt",prompt},{"executionMode","plan"},{"requiresTimelineEdit",true},
        {"sourceStudy",false},{"project",proj},{"analysis",QJsonArray{currentRef}}};
    if(ctx.job.value("planValidationAttempts").toInt()>0&&r.value("planFeedback").isString()&&
       validText(r.value("planFeedback").toString(),512))out["planFeedback"]=r.value("planFeedback");
    return envelope(out);
}
// Already selected visual style plus current primary-picture shortening
// sees only certified target rows and the locally measured original ranges.
// Peer captions, audio content, unused assets, full style script/library and
// old chat/history are not needed for this particular bounded edit.
inline Result selectedStyleProject(const QJsonObject&r,const Context&ctx,const QJsonObject&turn){
    auto bad=[](const QString&reason){return Result{{},reason};};
    const auto proof=ctx.selectedStyleScope,actual=ctx.document,project=r.value("project").toObject();
    const auto p=r.value("prompt").toString(),mode=r.value("executionMode").toString();
    const auto allowedRows=proof.value("rows").toObject(),ranges=proof.value("ranges").toObject();
    const auto frozenStyle=ctx.job.value("style").toObject();
    if(!TurnExecutionContract::selectedStyle(turn)||!ctx.sourceAuthorized||proof.isEmpty()||
       proof!=ctx.job.value("selectedStyleProof").toObject()||proof.value("projectId")!=actual.value("id")||
       project.value("id")!=actual.value("id")||project.value("revision")!=actual.value("revision")||
       proof.value("turnHash")!=ScopeEvidence::snapshotHash(turn)||turn.value("ownerHash")!=ScopeEvidence::promptHash(p)||
       proof.value("styleHash")!=ScopeEvidence::snapshotHash(frozenStyle)||r.value("pendingExport").toBool()||
       ranges.isEmpty()||allowedRows.isEmpty()||ctx.authorizedRanges!=ranges||
       !QStringList{"plan","verify","repair"}.contains(mode))return bad("请重新确认所选风格与主画面。");
    QJsonArray clips,assets,refs;QSet<QString> rowIds,sourceIds,observed;
    for(auto v:project.value("clips").toArray()){
        const auto alias=v.toObject();const auto id=alias.value("id").toString();
        if(!allowedRows.contains(id))continue;
        const auto row=ScopeEvidence::referenceRow(actual,id);
        if(row.isEmpty()||rowIds.contains(id)||row.value("track")!="video"||!row.value("videoLane").toString().isEmpty()||
           !ranges.contains(row.value("assetId").toString()))return bad("主画面范围已变化。");
        auto c=fields(row,{"id","assetId","track","startMs","inMs","durationMs","sourceDurationMs","speed"});
        if(alias.value("editRef").isString()&&validText(alias.value("editRef").toString(),32))c["editRef"]=alias.value("editRef");
        clips.append(c);rowIds.insert(id);
    }
    if(rowIds.size()!=allowedRows.size())return bad("主画面范围已变化。");
    for(auto v:project.value("assets").toArray()){
        const auto alias=v.toObject();const auto aid=alias.value("id").toString();
        if(!ranges.contains(aid))continue;
        const auto a=ReadEvidence::findAsset(actual,aid);
        if(a.value("kind")!="video"||sourceIds.contains(aid))return bad("主画面原片待核对。");
        auto clean=fields(a,{"id","kind","durationMs"});clean["sourceAvailable"]=true;
        if(alias.value("editRef").isString()&&validText(alias.value("editRef").toString(),32))clean["editRef"]=alias.value("editRef");
        assets.append(clean);sourceIds.insert(aid);
    }
    for(auto v:r.value("analysis").toArray()){
        const auto ref=v.toObject();const auto aid=ref.value("assetId").toString();
        if(!ranges.contains(aid))continue;
        if(observed.contains(aid)||ref.value("sourceRanges")!=ranges.value(aid)||
           !SelectedStyleComposition::observation(proof,aid,ref.value("analysis").toObject()))return bad("原片观察待核对。");
        auto clean=analysisRow(ref);auto data=clean.value("analysis").toObject();data.remove("audio");
        if(data.value("segments").toArray().isEmpty())return bad("原片观察待核对。");
        clean["analysis"]=data;refs.append(clean);observed.insert(aid);
    }
    if(observed.size()!=ranges.size()||sourceIds.size()!=ranges.size())return bad("主画面观察不完整。");
    auto proj=fields(actual,{"id","revision","fps"});proj["clips"]=clips;proj["assets"]=assets;
    QJsonObject out{{"prompt",p},{"executionMode",mode},{"requiresTimelineEdit",true},{"sourceStudy",false},
        {"project",proj},{"analysis",refs},{"style",fields(frozenStyle,{"id","name","pace","editNotes"},2048)}};
    if(mode!="plan"){
        QJsonArray steps;
        for(auto v:r.value("verifiedSteps").toArray()){
            const auto row=v.toObject(),cmd=row.value("command").toObject();
            if(cmd.value("type")!="trim"||!allowedRows.contains(cmd.value("clipId").toString()))return bad("主画面修改记录待核对。");
            auto step=fields(row,{"index","result","revision","durationMs","clipCount"});
            step["command"]=fields(cmd,{"type","clipId","inMs","durationMs"});
            steps.append(step);
        }
        out["verifiedSteps"]=steps;
    }
    if(r.value("planFeedback").isString()&&validText(r.value("planFeedback").toString(),512))out["planFeedback"]=r.value("planFeedback");
    return envelope(out);
}
inline Result project(const QJsonObject&r,const Context&ctx){
    auto bad=[](const QString&reason){return Result{{},reason};};
    if(FiniteArtifact::requested(ctx.job))return bad("本机标签授权不可发送。");
    // Exact legacy planners must use the host-owned one-use alias grant.
    // No caller can silently fall back to generic projection of stable IDs.
    if(ctx.job.value("scopeAtSend").toObject().value("exactLegacyRequired").toBool()&&
       !ctx.job.contains("typedIntentKey")&&!ctx.job.contains("creativeIntentKey"))
        return bad("当前精确编辑范围待核对。");
    if(!ctx.ownerProjectVerified)return bad("目标项目未确认。");
    const auto p=r.value("prompt").toString();
    if(p.isEmpty()||p.size()>20000||privateText(p))return bad("本轮含本地路径或凭证，请改用素材编号。");
    if(ProviderWholeScope::foreignActiveSource(p))return bad("请切换到目标项目后再发起。");
    const auto purpose=currentPurpose(p);
    QJsonObject out{{"prompt",p}};
    const auto doc=r.value("project").toObject(),actual=ctx.document;
    if(ctx.job.value("ownerProjectRoute").isObject()){
        const auto route=ctx.job.value("ownerProjectRoute").toObject();
        if(route["target"]!=ctx.job["scope"]||ctx.job["timelineRebuildTarget"].toString(ctx.job["projectId"].toString())!=route["target"]||
           actual["id"]!=ctx.job["projectId"]||doc["id"]!=actual["id"]||route["effectiveHash"]!=ScopeEvidence::promptHash(p))
            return bad("目标项目范围待核对。");
    }
    if(!doc.isEmpty()&&(!actual.isEmpty()&&doc.value("id")!=actual.value("id")))return bad("当前项目范围待核对。");
    // Only a direct handoff gets an anonymous timeline. No footage,
    // caption text, native references or permission to execute operations.
    static const QRegularExpression handoff(QStringLiteral(
        R"(^(?:我(?:已经|刚刚|刚)?(?:手动)?(?:改过|剪过|剪完|改完|剪好|改好)|(?:人工|手动)(?:修改|剪辑)(?:过|完)?)(?:了)?(?:开头|结尾|视频|片子|字幕|时间线)?(?:了)?[，,。 ]*(?:保留(?:开头|结尾|字幕|切点)(?:和字幕)?[，,。 ]*)?(?:请|帮我|你)?(?:后面|接下来)?(?:接着剪|继续剪|再剪|接手剪)(?:辑)?(?:一下|紧凑一点|快一点|得紧凑一点)?[。！!]?$)"));
    if (!ctx.manualFields.isEmpty() && ctx.job.value("requiresTimelineEdit")==true &&
        ctx.job.value("scope")==actual.value("id") && ctx.job.value("projectId")==actual.value("id") &&
        ctx.job.value("prompt")==p && ctx.job.value("attachments").toArray().isEmpty() &&
        !ctx.job.value("homeBatchStyleProof").isObject() && handoff.match(p.trimmed()).hasMatch()) {
        QJsonArray summary;
        for (const auto &v : actual.value("clips").toArray()) {
            const auto row = v.toObject();
            if (row.value("disabled").toBool() ||
                !QStringList{"video","subtitle","audio","voice"}.contains(row.value("track").toString())) continue;
            if (summary.size() >= 128) { summary = {}; break; }
            QJsonObject item{{"track",row.value("track")}};
            for (auto field : {"startMs","durationMs","inMs"})
                if (row.value(field).isDouble()) item[field] = row.value(field);
            const auto names = ctx.manualFields.value(row.value("id").toString()).toArray();
            if (!names.isEmpty()) item["manualFields"] = names;
            summary.append(item);
        }
        if (summary.isEmpty()) return bad("请指定要继续剪的片段。");
        return envelope({{"prompt",p},{"executionMode","plan"},{"requiresTimelineEdit",false},
                         {"project",QJsonObject{{"manualTimeline",summary}}}});
    }
    // A delegated style batch has a different actual owner and imported
    // source certificate. Never widen it to the direct project/style path.
    const bool delegated=ctx.job.contains("homeBatchStyleProof")||
        ctx.job.value("homeChildBasis").toObject().value("operation").toObject().contains("homeBatchStyle");
    if(delegated){
        const auto proof=ctx.homeBatchStyleScope.value("proof").toObject();
        const auto observed=ctx.homeBatchStyleScope.value("observation").toObject();
        const auto a=proof.value("asset").toObject();const auto aid=a.value("id").toString();
        const auto ranges=observed.value("sourceRanges").toArray();
        if(proof.isEmpty()||observed.isEmpty()||proof!=ctx.job.value("homeBatchStyleProof")||
           ctx.job.value("scope")!="home"||proof.value("projectId")!=actual.value("id")||
           proof.value("ownerHash")!=ScopeEvidence::promptHash(p)||aid.isEmpty()||
           observed.value("assetId")!=aid||ctx.authorizedRanges!=QJsonObject{{aid,ranges}}||
           !ctx.sourceAuthorized||r.value("pendingExport").toBool()||
           !r.value("guidance").toArray().isEmpty()||r.value("reviewRevision").isObject()||
           r.value("executionMode").toString("plan")!="plan")return bad("批量剪辑原片范围待核对。");
        QJsonArray clips,assets;
        for(auto v:actual.value("clips").toArray()){
            const auto c=v.toObject();
            if(c.value("track")!="video"||c.value("assetId")!=aid)return bad("批量剪辑画面已变化。");
            auto row=fields(c,{"id","assetId","track","startMs","inMs","durationMs","volume","speed","sourceDurationMs"});
            for(auto av:doc.value("clips").toArray())if(av.toObject().value("id")==c.value("id")){
                const auto ref=av.toObject().value("editRef");if(ref.isString()&&validText(ref.toString(),32))row["editRef"]=ref;}
            clips.append(row);
        }
        auto asset=fields(a,{"id","kind","durationMs","width","height","fps","hasAudio"});asset["sourceAvailable"]=true;
        for(auto v:doc.value("assets").toArray())if(v.toObject().value("id")==aid){
            const auto ref=v.toObject().value("editRef");if(ref.isString()&&validText(ref.toString(),32))asset["editRef"]=ref;}
        assets.append(asset);
        auto proj=fields(actual,{"id","revision","fps"});proj["clips"]=clips;proj["assets"]=assets;
        auto analysis=analysisRow(observed);auto evidence=analysis.value("analysis").toObject();evidence.remove("audio");
        if(evidence.value("segments").toArray().isEmpty())return bad("批量剪辑画面观察待核对。");
        analysis["analysis"]=evidence;
        const auto style=ctx.job.value("style").toObject();
        QJsonObject payload{{"prompt",p},{"project",proj},{"analysis",QJsonArray{analysis}},
            {"executionMode","plan"},{"sourceStudy",false},{"requiresTimelineEdit",true},
            {"style",fields(style,{"id","name","pace","editNotes","writing"},2048)},
            {"editingTargets",QJsonObject{{"draftOnly",true},{"requiredSources",QJsonArray{aid}}}}};
        if(ctx.job.value("planValidationAttempts").toInt()>0&&r.value("planFeedback").isString()&&validText(r.value("planFeedback").toString(),512))
            payload["planFeedback"]=r.value("planFeedback");
        return envelope(payload);
    }

    const bool legacyRebuild=ProviderRebuild::pending(ctx.job);
    const auto rebuildProof=legacyRebuild?ProviderRebuild::current(ctx.job,actual,ctx.rebuild):QJsonObject{};
    const auto rebuildSources=rebuildProof.value("sources").toObject();
    if(legacyRebuild&&(rebuildProof.isEmpty()||!ctx.sourceAuthorized||!r.value("timelineRebuild").toBool()||
        !r.value("sourceStudy").toBool()))return bad("重剪原片范围已变化，请重新发起。");
    const auto rebuildRanges=legacyRebuild?ProviderRebuild::recordRanges(rebuildProof,ctx.job):QJsonObject{};
    const bool whole=ProviderWholeScope::pending(ctx.job);
    const auto wholeSources=ctx.wholeScope.value("sources").toObject();
    const bool wholeSelectedStyle=whole&&ctx.wholeScope.value("constraints").toObject().value("selectedStyle")==true;
    if(wholeSelectedStyle){
        auto expected=ctx.job.value("style").toObject();
        if(RetryBinding::styleHash(expected)!=ctx.wholeScope.value("selectedStyleHash"))
            return bad("当前所选风格待核对。");
        expected.remove("references"); // native request never forwards this local dimension
        if(!r.value("style").isObject()||r.value("style").toObject()!=expected)
            return bad("当前所选风格待核对。");
    }
    if(whole&&(ctx.wholeScope.isEmpty()||ctx.wholeScope!=ctx.job.value("providerWholeScopeAtSend").toObject()||
       ctx.wholeScope.value("projectId")!=actual.value("id")||ctx.wholeScope.value("ownerHash")!=ScopeEvidence::promptHash(p)||
       !ctx.sourceAuthorized||legacyRebuild||!ProviderWholeScope::purpose(p).valid()))return bad("整片原片范围已变化，请重试。");
    const auto wholeRanges=whole?ProviderRebuild::recordRanges(ctx.wholeScope,ctx.job):QJsonObject{};
    // Distinct editor-only, empty imported collection artifact. No
    // generic topology, saved style, history, library, rights or audio
    // metadata may enter this provider envelope.
    if(ProviderWholeScope::emptyCreative(ctx.job)){
        const auto spec=ctx.wholeScope.value("constraints").toObject();
        if(!whole||spec.value("emptyCreativeV2")!=true||ctx.job.value("emptyCreativeV2Required")!=true||
           !actual.value("clips").toArray().isEmpty()||wholeRanges.isEmpty()||
           wholeRanges.size()!=wholeSources.size()||wholeRanges!=ctx.authorizedRanges||
           r.value("executionMode").toString("plan")!="plan"||r.value("pendingExport").toBool()||
           !r.value("guidance").toArray().isEmpty()||r.value("reviewRevision").isObject())
            return bad("当前素材或创作范围需重新核对。");
        QJsonArray assets,observations;QSet<QString> seen,observed;
        for(auto v:doc.value("assets").toArray()){
            const auto a=v.toObject();const auto aid=a.value("id").toString();
            if(!wholeSources.contains(aid))continue;
            if(seen.contains(aid))return bad("素材范围存在重复。");
            seen.insert(aid);
            auto row=fields(a,{"id","editRef","kind","durationMs"});row["sourceAvailable"]=true;
            assets.append(row);
        }
        for(auto v:r.value("analysis").toArray()){
            const auto ref=v.toObject();const auto aid=ref.value("assetId").toString();
            if(!seen.contains(aid)||observed.contains(aid)||ref.value("sourceRanges")!=wholeRanges.value(aid))
                return bad("当前素材观察范围需重新核对。");
            const auto native=ref.value("analysis").toObject();
            auto row=analysisRow(ref);auto clean=row.value("analysis").toObject();
            clean.remove("audio");clean.remove("hasAudio");
            QJsonArray visual;
            for(auto e:clean.value("segments").toArray()){
                auto segment=e.toObject();const auto tone=nativeFrameTone(segment,native);
                const auto fact=tone.isEmpty()?QString{}:QStringLiteral("本机测得画面主色调：")+tone;
                const auto description=segment.value("description").toString();
                segment.remove("labels");segment.remove("localDescription");segment.remove("visualProvider");
                segment.remove("ocr");segment.remove("description");
                if(!fact.isEmpty())segment["description"]=fact;
                if(!description.isEmpty()&&validText(description,200)&&!description.contains('/')&&!description.contains(QChar(92))){
                    auto text=segment.value("description").toString();
                    segment["description"]=text+(text.isEmpty()?QString{}:QStringLiteral("；"))+QStringLiteral("画面候选（未核实）：")+description;
                }
                visual.append(segment);
            }
            if(visual.isEmpty())return bad("当前素材缺少真实画面观察。");
            clean["segments"]=visual;row["analysis"]=clean;observations.append(row);observed.insert(aid);
        }
        if(seen.size()!=wholeSources.size()||observed!=seen)return bad("当前素材观察尚未完成。");
        auto project=fields(actual,{"id","revision","width","height","fps"});
        project["clips"]=QJsonArray{};project["assets"]=assets;
        QJsonObject targets{{"draftOnly",true}};
        // Geometry is an owner-derived output requirement, never an extra
        // provider command. Native publication rejects any model override.
        if(spec.contains("binGeometry"))targets["outputGeometry"]=spec.value("binGeometry");
        const auto total=spec.value("totalDuration").toObject();if(!total.isEmpty()){
            targets["minimumPictureMs"]=total.value("minMs");targets["maximumPictureMs"]=total.value("maxMs");
        }
        if(spec.value("shotCount").isObject())targets["shotCount"]=fields(spec.value("shotCount").toObject(),{"min","max"});
        QJsonObject limited{{"prompt",p},{"project",project},{"executionMode","plan"},
            {"requiresTimelineEdit",true},{"sourceStudy",false},{"analysis",observations},{"editingTargets",targets}};
        if(ctx.job.value("planValidationAttempts").toInt()==1)
            limited["planFeedback"]=QStringLiteral("仅返回一个主画面编排操作，遵守本轮已授权原片、时长及禁止添加项。");
        return envelope(limited);
    }

    const auto typed=r.value("typedIntentContract").toObject();
    const bool creative=r.value("creativeAuthority").toBool(),read=r.value("creativeStudyOnly").toBool();
    const auto turn=ctx.job.value("turnExecutionContract").toObject();
    if(SelectedStyleComposition::requested(ctx.job)){
        if(whole||legacyRebuild||creative||!typed.isEmpty()||r.value("reviewRevision").isObject())
            return bad("请重新确认所选风格与主画面。");
        return selectedStyleProject(r,ctx,turn);
    }
    // A style mention cannot authorize generic timeline egress. Fail
    // closed even for an incomplete/unrecognized mixed style clause:
    // this is a deny fence only, never a new affirmative capability.
    if(!whole&&!legacyRebuild&&!creative&&typed.isEmpty()&&
       !TurnExecutionContract::dialogue(turn)&&!TurnExecutionContract::directional(turn)&&
       (TurnExecutionContract::hasSelectedStyleApplyRoot(p)||
         (p.contains(QStringLiteral("风格"))&&
          !ctx.job.value("scopeAtSend").toObject().value("exactLegacyPlan").isObject())))
        return bad("请明确所选风格的当前画面与编辑范围。");
    if(turn.value("directionalShorten").toBool()){
        if(whole||legacyRebuild||creative||!typed.isEmpty())return bad("请重新确认编辑范围。");
        if(!r.value("reviewRevision").isObject())
            return directionalProject(r,ctx,turn,ctx.job.value("sourceScopeCertificate").toObject());
        // Existing independent owner-confirmed review is a separate purpose.
        // Do not fall through to an ordinary timeline projection here.
        if(!ctx.job.value("providerReviewScope").isObject())return bad("请重新确认返修目标。");
    }
    if(creative&&!ctx.sealedCreative)return bad("原片观察范围待核对。");
    if(r.value("dialogueContract").isObject()){
        if(creative||!typed.isEmpty()||whole||legacyRebuild||ctx.sourceAuthorized||!ctx.authorizedRanges.isEmpty()||
           r.value("dialogueContract")!=TurnExecutionContract::schema())return bad("只读咨询范围待核对。");
        const auto projection=dialogueProject(r,actual,ctx.job);
        if(projection.isEmpty())return bad("当前咨询资料已变化，请重新发起。");
        out["dialogueContract"]=TurnExecutionContract::schema();out["requiresTimelineEdit"]=false;out["project"]=projection;
    }else if(r.value("readEvidence").isObject()){
        if(!creative||!read||!ctx.sealedCreative)return bad("只读证据范围待核对。");
        const auto evidence=readEvidence(r.value("readEvidence").toObject());
        if(evidence.isEmpty())return bad("只读证据无法安全投影。");
        out["creativeAuthority"]=true;out["creativeStudyOnly"]=true;out["sourceStudy"]=r.value("sourceStudy").toBool();
        out["readEvidence"]=evidence;out["project"]=fields(doc,{"id","revision"});
    }else{
        const auto scope=ScopeEvidence::inspect(p,!actual.value("clips").toArray().isEmpty());
        auto ids=ScopeEvidence::targets(actual,scope,false);
        const bool receiptRepair=r.value("reviewRevision").isObject()&&ctx.job.value("providerReviewScope").isObject();
        if(receiptRepair){
            ids=reviewReceiptTargets(ctx.job.value("providerReviewScope").toObject(),ctx.job,actual);
            if(ids.isEmpty())return bad("确认后的审片范围已变化，请重新指定。");
        }
        const auto binding=ctx.job.value("scopeAtSend").toObject();
        const auto exactCommand=binding.value("exactLegacyPlan").toObject().value("command").toObject();
        const bool exactFinite=ctx.currentBinding&&!receiptRepair&&!legacyRebuild&&
            (exactCommand.value("type")=="trim"||exactCommand.value("type")=="split"||exactCommand.value("type")=="volume"||exactCommand.value("type")=="setFade"||exactCommand.value("type")=="subtitle"||exactCommand.value("type")=="remove")&&
            LegacyScoped::beforeMatches(binding,actual,p)&&
            !ScopeEvidence::referenceRow(actual,exactCommand.value("clipId").toString()).isEmpty();
        if(exactFinite){
            // A newly supported locator is no reason to expose other rows
            // or original source content. This is the actual host-proven ID.
            ids=QSet<QString>{exactCommand.value("clipId").toString()};
        }else if(ctx.currentBinding&&!receiptRepair){
            const auto refer=binding.value("referenceTarget").toString();
            if(!refer.isEmpty())ids.insert(refer);
        }
        // The new two exact property routes need only the current
        // target and its relevant fields. In particular a requested
        // subtitle replacement literal does not authorize old text.
        if(exactFinite&&(exactCommand.value("type")=="setFade"||exactCommand.value("type")=="subtitle"||exactCommand.value("type")=="remove")){
            if(r.value("executionMode").toString("plan")!="plan"||ctx.job.value("stage")!="plan"||r.value("pendingExport").toBool()||!r.value("guidance").toArray().isEmpty()||
               !ctx.job.value("attachments").toArray().isEmpty()||!ctx.job.value("sourcePaths").toArray().isEmpty())
                return bad("请重新指定当前片段。");
            const auto rid=exactCommand.value("clipId").toString();const auto row=ScopeEvidence::referenceRow(actual,rid);
            QJsonObject alias;for(auto v:doc.value("clips").toArray()){
                if(v.toObject().value("id")!=rid)continue;if(!alias.isEmpty())return bad("目标片段重复。");alias=v.toObject();}
            if(alias.isEmpty())return bad("目标片段待核对。");
            auto target=fields(row,{"id","track","startMs","durationMs"});
            if(exactCommand.value("type")=="setFade"){
                target["fadeInMs"]=row.value("fadeInMs").toInteger();
                target["fadeOutMs"]=row.value("fadeOutMs").toInteger();
            }
            if(alias.value("editRef").isString()&&validText(alias.value("editRef").toString(),32))target["editRef"]=alias.value("editRef");
            auto project=fields(actual,{"id","revision"});project["clips"]=QJsonArray{target};project["assets"]=QJsonArray{};
            return envelope(QJsonObject{{"prompt",p},{"executionMode","plan"},{"requiresTimelineEdit",true},{"project",project}});
        }
        // A historical existing-object writer is never a reason to
        // project the full timeline when its retained target is missing.
        // The independently scoped directional route was handled above.
        const bool historicalFinite=scope.historical&&!scope.readOnly&&!scope.explicitNew&&typed.isEmpty()&&
            !receiptRepair&&!whole&&!legacyRebuild&&!creative&&!read;
        if(historicalFinite){
            const auto refer=binding.value("referenceTarget").toString();
            if(!ctx.currentBinding||refer.isEmpty()||binding.value("referenceKind")!="verified_prior"||
               ids!=QSet<QString>{refer}||ScopeEvidence::referenceRow(actual,refer).isEmpty())
                return bad("请确认上轮目标片段。");
            // Explicit selection is an independent locator. When it
            // conflicts with a past target, the owner must resolve it.
            // An incidental current selection not mentioned by the owner
            // must never displace an explicitly repeated prior operation.
            if(scope.currentObject||containsAny(p,{"选中","所选"})){
                auto selected=r.value("selectedClipIds").toArray();
                if(selected.isEmpty()&&r.value("selectedClipId").isString())selected.append(r.value("selectedClipId"));
                if(selected.size()!=1||selected.first()!=refer)return bad("请确认当前选中与上轮目标。");
            }
        }
        // Prior-target metadata is sufficient for a finite candidate, but
        // unrelated timeline end, cursor, motion, guides, and completion
        // context must not egress even as numbers/IDs. Directional reads
        // use their dedicated observation projection above.
        if(historicalFinite){
            if(r.value("executionMode")!="plan"||r.value("pendingExport").toBool()||
               r.value("manualContinuation").toBool()||!r.value("guidance").toArray().isEmpty()||
               !ctx.job.value("attachments").toArray().isEmpty()||!ctx.job.value("sourcePaths").toArray().isEmpty())
                return bad("请重新确认上轮目标。");
            const auto rid=*ids.cbegin();const auto row=ScopeEvidence::referenceRow(actual,rid);
            const auto aid=row.value("assetId").toString();
            QJsonObject wireRow,wireAsset;
            for(auto v:doc.value("clips").toArray())if(v.toObject().value("id")==rid){
                if(!wireRow.isEmpty())return bad("目标片段重复。");wireRow=v.toObject();
            }
            if(wireRow.isEmpty())return bad("目标片段待核对。");
            QJsonObject target=fields(row,{"id","assetId","track","startMs","inMs","durationMs","sourceDurationMs","speed","volume","disabled","audioDetached"});
            if(wireRow.value("editRef").isString()&&validText(wireRow.value("editRef").toString(),32))target["editRef"]=wireRow.value("editRef");
            auto project=fields(actual,{"id","revision","fps"});
            project["clips"]=QJsonArray{target};QJsonArray assets;
            if(!aid.isEmpty()){
                const auto source=ReadEvidence::findAsset(actual,aid);
                for(auto v:doc.value("assets").toArray())if(v.toObject().value("id")==aid){
                    if(!wireAsset.isEmpty())return bad("目标素材重复。");wireAsset=v.toObject();
                }
                if(source.isEmpty()||wireAsset.isEmpty())return bad("目标素材待核对。");
                auto minimal=fields(source,{"id","kind","durationMs","hasAudio"});
                if(wireAsset.value("editRef").isString()&&validText(wireAsset.value("editRef").toString(),32))minimal["editRef"]=wireAsset.value("editRef");
                assets.append(minimal);
            }
            project["assets"]=assets;
            QJsonObject limited{{"prompt",p},{"executionMode","plan"},{"requiresTimelineEdit",true},{"project",project}};
            if(ctx.job.value("planValidationAttempts").toInt()>0&&r.value("planFeedback").isString()&&validText(r.value("planFeedback").toString(),512))
                limited["planFeedback"]=r.value("planFeedback");
            return envelope(limited);
        }
        const bool narrowFinite=exactFinite||historicalFinite;
        const auto selected=r.value("selectedClipId").toString();
        if(!narrowFinite&&!receiptRepair&&(scope.currentObject||containsAny(p,{"选中","所选"}))){
            if(!selected.isEmpty()&&!ScopeEvidence::referenceRow(actual,selected).isEmpty())ids.insert(selected);
            for(auto v:r.value("selectedClipIds").toArray())if(!ScopeEvidence::referenceRow(actual,v.toString()).isEmpty())ids.insert(v.toString());
            if(!ids.isEmpty()){
                if(!selected.isEmpty()&&ids.contains(selected))out["selectedClipId"]=selected;
                QJsonArray targets;for(auto v:r.value("selectedClipIds").toArray())if(ids.contains(v.toString()))targets.append(v);
                if(!targets.isEmpty())out["selectedClipIds"]=targets;
            }
        }
        for(auto v:typed.value("intentSpec").toObject().value("target_ids").toArray())
            if(!ScopeEvidence::referenceRow(actual,v.toString()).isEmpty())ids.insert(v.toString());
        const auto prior=typed.value("verifiedReferenceTargetId").toString();
        if(!prior.isEmpty()&&!ScopeEvidence::referenceRow(actual,prior).isEmpty())ids.insert(prior);
        bool presentQuery=false;for(const auto &span:ClauseCertificate::classify(p).spans)presentQuery|=span.act==ClauseCertificate::Act::QueryNow;
        const bool clarifyOnly=typed.value("ownerRouteMode")=="clarify_only";
        auto musicDoc=ctx.musicOwnerDocument.isEmpty()?actual:ctx.musicOwnerDocument;
        if(musicDoc.value("id")!=actual.value("id")&&
           (!(legacyRebuild||ctx.sealedCreative)||musicDoc.value("id")!=ctx.job.value("timelineRebuildTarget")||
            musicDoc.value("id")!=ctx.job.value("scope")))musicDoc={};
        const auto musicAuthority=!narrowFinite&&!read&&!clarifyOnly&&!musicDoc.isEmpty()?MusicPlacement::authority(p,musicDoc):QJsonObject{};
        QString musicId,musicName;
        if(musicAuthority.value("state")=="known"&&musicAuthority.value("projectId")==musicDoc.value("id")&&
           musicAuthority.value("ownerHash")==ScopeEvidence::promptHash(p)){
            const auto aid=musicAuthority.value("assetId").toString();
            const auto row=MusicPlacement::asset(actual,aid);
            const auto directive=currentImportedMusicDirective(p,row);
            if(MusicPlacement::audioAsset(row)&&!directive.isEmpty()&&
               ScopeEvidence::referenceAssetHash(actual,QJsonObject{{"assetId",aid}})==musicAuthority.value("assetHash")){
                musicId=aid;
                const auto name=basename(row.value("name").toString()),file=basename(row.value("path").toString());
                // Explicit selected filename only; the unique selector
                // itself never requires disclosure of a private display name.
                if(!name.isEmpty()&&directive.contains(name))musicName=name;
                else if(!file.isEmpty()&&directive.contains(file))musicName=file;
            }
        }
        const bool action=positiveAction(p)||(scope.action&&(scope.scoped||scope.explicitNew)&&
            EditRequest::classify(p,!actual.value("clips").toArray().isEmpty())==EditRequest::Kind::Edit);
        const bool verify=r.value("executionMode")=="verify"||r.value("executionMode")=="repair";
        const bool metadataQuery=presentQuery&&containsAny(purpose,{"当前项目","当前工程","时间线","素材","文件","视频","轨道","字幕","片段","镜头","时长","长度","分辨率","帧率","编码","大小","音量","速度","入点","出点","起始","起点","从哪里开始","从哪开始"})&&
            containsAny(purpose,{"多少","几","什么","哪些","哪","名称","名字","查看","查询","列出","统计","是否","有没有","多大","多长","状态","核对","核查","确认","告诉我","看看","查一下","入点","出点","起点","从哪里开始","从哪开始"});
        const bool topology=!clarifyOnly&&(whole||legacyRebuild||creative||action||verify||metadataQuery||!ids.isEmpty()||!musicId.isEmpty());
        const bool production=!narrowFinite&&ctx.sourceAuthorized&&!read&&(whole||legacyRebuild||creative||action);
        const bool binSelection=!whole&&production&&explicitLibrarySelection(p);
        QSet<QString> placed,targets,actualAssets;QJsonObject assetsById;
        for(auto v:actual.value("assets").toArray()){
            const auto aid=v.toObject().value("id").toString();
            if(aid.isEmpty()||actualAssets.contains(aid))return bad("当前素材身份待核对。");
            actualAssets.insert(aid);assetsById[aid]=v;
        }
        for(auto v:actual.value("clips").toArray()){
            const auto c=v.toObject();const auto aid=c.value("assetId").toString();
            if(!aid.isEmpty())placed.insert(aid);
            if(ids.contains(c.value("id").toString())&&!aid.isEmpty())targets.insert(aid);
        }
        QSet<QString> observed;
        QJsonArray safeRefs;
        if(ctx.sourceAuthorized&&!receiptRepair&&!narrowFinite)for(auto v:r.value("analysis").toArray()){
            const auto a=v.toObject();const auto aid=a.value("assetId").toString();
            if(aid.isEmpty()||!actualAssets.contains(aid)||observed.contains(aid)||!ctx.authorizedRanges.contains(aid)||
                a.value("sourceRanges")!=ctx.authorizedRanges.value(aid))continue;
            if(scope.scoped&&!targets.isEmpty()&&!targets.contains(aid)&&!binSelection&&!legacyRebuild&&!whole)continue;
            if(whole&&(!wholeRanges.contains(aid)||wholeRanges.value(aid)!=a.value("sourceRanges")))continue;
            if(legacyRebuild&&(!rebuildRanges.contains(aid)||rebuildRanges.value(aid)!=a.value("sourceRanges")))continue;
            if(!musicAuthority.isEmpty()&&assetsById.value(aid).toObject().value("kind")=="audio"&&
                (aid==musicId||!placed.contains(aid)))continue;
            if(binSelection&&(assetsById.value(aid).toObject().value("kind")!="video"||
                !QFileInfo(assetsById.value(aid).toObject().value("path").toString()).isFile()))continue;
            if(!whole&&!legacyRebuild&&!binSelection&&!sourceAssetAuthorized(purpose,assetsById.value(aid).toObject(),placed.contains(aid),
                production&&placed.isEmpty(),production&&ctx.sealedCreative&&r.value("timelineRebuild").toBool()))continue;
            auto clean=analysisRow(a);if(clean.value("assetId").toString()!=aid)continue;
            if(whole&&!ctx.job.value("sourceStudy").toBool()){
                auto visual=clean.value("analysis").toObject();visual.remove("audio");clean["analysis"]=visual;
            }
            if(legacyRebuild||whole){
                bool usable=false;
                for(auto v:clean.value("analysis").toObject().value("segments").toArray()){
                    const auto f=v.toObject();
                    usable|=!f.value("description").toString().trimmed().isEmpty()||
                        !f.value("localDescription").toString().trimmed().isEmpty()||!f.value("ocr").toArray().isEmpty();
                }
                if(!usable)continue;
            }
            safeRefs.append(clean);observed.insert(aid);
        }
        if(legacyRebuild&&!verify&&!r.value("reviewRevision").isObject()&&ctx.job.value("commands").toArray().isEmpty()){
            // Initial blank-scratch selection must have real current source
            // observations, not just a model-visible inventory or stale ref.
            for(auto it=rebuildSources.constBegin();it!=rebuildSources.constEnd();++it)
                if(actualAssets.contains(it.key())&&it.value().toObject().value("available").toBool()&&!observed.contains(it.key()))
                    return bad("重剪原片缺少可核对的观察，请重试。");
            if(safeRefs.isEmpty())return bad("没有可核对的重剪原片。");
        }
        if(whole){
            // Each projected range comes from a current actual native record;
            // no source inventory-only or model-provided range can replace it.
            if(safeRefs.isEmpty()||ctx.authorizedRanges.isEmpty())return bad("整片原片缺少可核对的观察。");
            for(auto it=ctx.authorizedRanges.constBegin();it!=ctx.authorizedRanges.constEnd();++it)
                if(!observed.contains(it.key())||wholeRanges.value(it.key())!=it.value())return bad("整片原片观察不完整，请重试。");
        }
        if(!safeRefs.isEmpty())out["analysis"]=safeRefs;
        const bool asksNames=containsAny(purpose,{"名字","名称","叫什么","叫啥","项目名","工程名","素材名","文件名","哪些素材","哪些文件","列出素材","列出文件","有哪些素材","有哪些文件"});
        const bool asksProjectName=presentQuery&&asksNames&&containsAny(purpose,{"项目","工程","草稿"})&&!containsAny(purpose,{"素材","文件","片段","视频名"});
        const bool asksAssetNames=presentQuery&&asksNames&&!asksProjectName&&
            (containsAny(purpose,{"素材","文件","片段","视频名"})||!targets.isEmpty());
        const bool projectOnly=!action&&!verify&&(asksProjectName||
            (presentQuery&&containsAny(purpose,{"项目","工程","草稿"})&&containsAny(purpose,{"分辨率","帧率","创建时间","创建日期","更新时间"})&&
                !containsAny(purpose,{"素材","文件","片段"})));
        const bool allMetadata=metadataQuery&&ids.isEmpty()&&!action&&containsAny(purpose,{"素材","文件","编码","名称","分辨率"});
        const bool readsCaption=containsAny(purpose,{"字幕是什么","字幕内容","字幕文字","旁白内容","文案内容","哪句话","第一行字幕","现有字幕","已有字幕"});
        auto proj=topology||projectOnly?fields(doc,{"id","revision","width","height","fps"}):fields(doc,{"id","revision"});
        // Preserve an actual explicitly queried display name, not a path.
        if(asksProjectName&&doc.value("name").isString()){
            const auto name=basename(doc.value("name").toString());if(!name.isEmpty())proj["name"]=name;
        }
        for(auto k:{"createdAt","updatedAt"})if(containsAny(p,{"创建时间","创建日期","更新时间","什么时候创建","何时更新","哪天"})&&doc.value(k).isString()&&validText(doc.value(k).toString(),128))proj[k]=doc.value(k);
        if(topology&&!projectOnly){
            QJsonArray clips,assets;
            for(auto v:doc.value("clips").toArray()){
                const auto c=v.toObject();const auto cid=c.value("id").toString();
                if(wholeSelectedStyle&&(c.value("track")!="video"||!c.value("videoLane").toString().isEmpty()||
                    c.value("disabled").toBool()||c.value("opacity").toDouble(1)<=0||
                    !wholeSources.contains(c.value("assetId").toString())))continue;
                if(((receiptRepair||narrowFinite)&&!ids.contains(cid))||(!actual.isEmpty()&&ScopeEvidence::referenceRow(actual,cid).isEmpty()))continue;
                const bool text=!whole&&!narrowFinite&&((receiptRepair&&ids.contains(cid))||(ids.contains(cid)&&containsAny(purpose,{"字幕","旁白","配音","贴纸","花字","图形","文字","动效","文案","朗读"}))||
                    (production&&!binSelection&&!scope.scoped&&!c.value("disabled").toBool())||(presentQuery&&readsCaption&&ids.isEmpty()&&c.value("track")=="subtitle"));
                if(wholeSelectedStyle)clips.append(fields(c,{"id","editRef","assetId","track","startMs","inMs","durationMs","sourceDurationMs","speed"}));
                else {
                    auto projected = clip(c,text,ids.contains(cid)||production||verify||metadataQuery);
                    const auto manual = ctx.manualFields.value(cid).toArray();
                    if (!manual.isEmpty() && (action || narrowFinite) && !verify && !receiptRepair)
                        projected["manualFields"] = manual;
                    clips.append(projected);
                }
            }
            for(auto v:doc.value("assets").toArray()){
                const auto a=v.toObject();const auto aid=a.value("id").toString(),name=a.value("name").toString();
                if(!actualAssets.contains(aid))continue;
                const bool named=namedSource(purpose,a);
                if((receiptRepair||narrowFinite)&&!targets.contains(aid))continue;
                if(narrowFinite){assets.append(asset(a,false,false));continue;}
                if(!musicId.isEmpty()&&aid==musicId){
                    auto row=fields(a,{"id","editRef","kind","durationMs","inTimeline"});
                    row["sourceAvailable"]=true;
                    if(!musicName.isEmpty())row["name"]=musicName;
                    assets.append(row);continue;
                }
                if(!musicAuthority.isEmpty()&&a.value("kind")=="audio"&&!placed.contains(aid))continue;
                if(whole){
                    if(wholeSources.contains(aid)&&observed.contains(aid)){
                        auto row=fields(a,{"id","editRef","kind","durationMs","inTimeline","width","height","fps","hasAudio","analysisStatus"});
                        row["sourceAvailable"]=true;assets.append(row);continue;
                    }
                    if(wholeSources.contains(aid)&&!wholeSources.value(aid).toObject().value("available").toBool()){
                        auto row=fields(a,{"id","editRef","kind","durationMs","inTimeline"});
                        row["sourceAvailable"]=false;assets.append(row);continue;
                    }
                    if(wholeSelectedStyle)continue;
                    if(placed.contains(aid)&&!Edit::isImportedAsset(assetsById.value(aid).toObject()))
                        assets.append(asset(a,false,false));
                    else if(placed.contains(aid)&&a.value("kind")=="audio")
                        assets.append(fields(a,{"id","editRef","kind","durationMs","inTimeline","sourceAvailable"}));
                    continue;
                }
                if(legacyRebuild){
                    const auto source=rebuildSources.value(aid).toObject();
                    if(!source.isEmpty()){
                        auto row=fields(a,{"id","editRef","kind","durationMs","inTimeline","width","height","fps","hasAudio","analysisStatus"});
                        row["sourceAvailable"]=source.value("available");assets.append(row);continue;
                    }
                    // Only actual current scratch output/placed topology,
                    // not unrelated imported audio or the original library.
                    if(!placed.contains(aid))continue;
                    assets.append(asset(a,false,!Edit::isImportedAsset(assetsById.value(aid).toObject())));continue;
                }
                if(binSelection){
                    const auto stored=assetsById.value(aid).toObject();
                    if(stored.value("kind")!="video")continue;
                    auto row=fields(a,{"id","editRef","kind","durationMs","inTimeline","sourceAvailable","analysisStatus"});
                    row["sourceAvailable"]=QFileInfo(stored.value("path").toString()).isFile();
                    assets.append(row);continue;
                }
                if(!allMetadata&&!placed.contains(aid)&&!targets.contains(aid)&&!observed.contains(aid)&&!named)continue;
                assets.append(asset(a,(asksAssetNames&&(ids.isEmpty()||targets.contains(aid)))||named,
                    production||targets.contains(aid)));
            }
            proj["clips"]=clips;proj["assets"]=assets;
            if(!wholeSelectedStyle&&!narrowFinite&&doc.value("workRange").isObject()&&(action||verify||containsAny(p,{"选区","导出","工作区"})))proj["workRange"]=geometry(doc.value("workRange").toObject());
            for(auto k:{"markers","exportSegments"})if(!narrowFinite&&doc.value(k).isArray()&&(!whole&&(production||containsAny(p,{"标记","导出","分段"}))))
                proj[k]=rows(doc.value(k),[](QJsonObject x){return fields(x,{"id","name","label","startMs","endMs","atMs","durationMs","inMs","outMs"});},128);
        }
        if(!proj.isEmpty())out["project"]=proj;
        if(!typed.isEmpty()){
            auto clean=typedContract(typed);if(clean.isEmpty())return bad("有类型方案无法安全投影。");
            out["typedIntentContract"]=clean;
            if(r.value("executionMode").isString())out["executionMode"]=r.value("executionMode");
            if(typed.value("ownerRouteMode")=="query_only"||clarifyOnly||typed.value("ownerRouteMode")=="semantic_only")
                out["requiresTimelineEdit"]=false;
        }else{
            for(auto k:{"sourceStudy","timelineRebuild","sourceVoiceRequested","pictureEndMs","executionMode","requiresTimelineEdit","pendingExport",
                "completedUntilMs","manualContinuation","playheadMs"})if(topology&&!r.value(k).isUndefined())out[k]=fields(r,{k}).value(k);
            if(!ctx.sourceAuthorized)out.remove("sourceStudy");
            if(ctx.sourceAuthorized&&creative&&read&&r.value("visualTextStudy").toBool()){
                out["visualTextStudy"]=true;
                out["visualTextCandidates"]=rows(r.value("visualTextCandidates"),[&](QJsonObject v){
                    if(!observed.contains(v.value("assetId").toString()))return QJsonObject{};
                    auto c=fields(v,{"assetId","text","lowConfidence","verified","distinctFrameCount","confidenceMin","confidenceMax","asrAgreement","asrUncertain"},512);
                    arrayField(c,v,"sampleTimesMs",16);return c;
                },64);
            }
            if(creative){out["creativeAuthority"]=true;if(read)out["creativeStudyOnly"]=true;}
            if(wholeSelectedStyle||(!narrowFinite&&(production||action)&&containsAny(purpose,{"风格","文案","旁白","配音","解说","朗读"}))){
                if(r.value("style").isObject()){
                    out["style"]=wholeSelectedStyle?fields(r.value("style").toObject(),{"id","name","pace"},2048):styleForPurpose(r.value("style").toObject(),p,
                        ctx.sealedCreative||whole||ctx.currentBinding);
                }
            }
            if(!wholeSelectedStyle&&production&&r.value("editorSkill").isObject())out["editorSkill"]=fields(r.value("editorSkill").toObject(),{"id","name","summary","edit","review"},2048);
            if(!narrowFinite&&(action||production)){
                auto libs=library(r.value("library").toObject(),p,production);
                if(wholeSelectedStyle){
                    const auto transitions=libs.value("transitions");
                    libs={};
                    if(ctx.wholeScope.value("constraints").toObject().value("requiredTransition")==true&&transitions.isArray())
                        libs["transitions"]=transitions;
                }
                if(!musicId.isEmpty()){
                    QJsonArray effects;
                    for(auto v:libs.value("audio").toArray())if(v.toObject().value("kind")=="effect")effects.append(v);
                    if(effects.isEmpty())libs.remove("audio");else libs["audio"]=effects;
                    auto online=libs.value("onlineAudio").toObject();online.remove("music");
                    if(!online.value("effect").isArray())libs.remove("onlineAudio");else libs["onlineAudio"]=online;
                }
                if(!libs.isEmpty())out["library"]=libs;
                if(whole||r.value("editingTargets").isObject()){
                    const auto a=r.value("editingTargets").toObject();auto t=fields(a,{"minimumPictureMs","maximumPictureMs"});
                    if(whole){
                        const auto spec=ctx.wholeScope.value("constraints").toObject();
                        if(spec.value("totalDuration").isObject()){
                            t["minimumPictureMs"]=spec.value("totalDuration").toObject().value("minMs");
                            t["maximumPictureMs"]=spec.value("totalDuration").toObject().value("maxMs");
                        }else{t.remove("minimumPictureMs");t.remove("maximumPictureMs");}
                        for(auto field:{"shotDuration","sourceDuration","shotCount","perSourceCount"})
                            if(spec.value(field).isObject())t[field]=fields(spec.value(field).toObject(),{"minMs","maxMs","min","max","approximate"});
                        for(auto field:{"sourceOrder","relativeSources","requiredSources"}){
                            QJsonArray ids;for(auto v:spec.value(field).toArray())if(wholeSources.contains(v.toString()))ids.append(v);
                            if(!ids.isEmpty())t[field]=ids;
                        }
                        if(spec.value("semanticSlots").isArray()){
                            t["semanticSlots"]=rows(spec.value("semanticSlots"),[](const QJsonObject&slot){
                                auto safe=fields(slot,{"id","label","domain"},128);
                                safe["duration"]=fields(slot.value("duration").toObject(),{"minMs","maxMs","approximate"});return safe;
                            },8);
                            t["slotBefore"]=rows(spec.value("slotBefore"),[](const QJsonObject&e){return fields(e,{"before","after"},32);},56);
                            if(spec.value("slotOrder").isArray())t["slotOrder"]=scalarArray(spec.value("slotOrder"),8,32);
                        }
                        if(spec.value("requiredTransition")==true)t["requiredTransition"]=true;
                        if(spec.value("noExport").toBool())t["draftOnly"]=true;
                    }
                    if(musicId.isEmpty()&&a.value("namedMusic").isObject())t["namedMusic"]=fields(a.value("namedMusic").toObject(),{"audioId","title"},512);
                    out["editingTargets"]=t;
                }
                if(!wholeSelectedStyle&&r.value("sourceVoiceReference").isObject()){
                    const auto voice=r.value("sourceVoiceReference").toObject();
                    const auto vRange=QJsonArray{QJsonObject{{"startMs",voice.value("startMs")},{"endMs",voice.value("endMs")}}};
                    if(!whole||ProviderWholeScope::covers(wholeRanges.value(voice.value("assetId").toString()).toArray(),vRange))
                        out["sourceVoiceReference"]=sourceVoice(voice);
                }
                if(!wholeSelectedStyle&&r.value("motionCuts").isArray())out["motionCuts"]=scalarArray(r.value("motionCuts"),256);
            }
            if(r.value("remainingCommands").isArray()&&(verify||r.value("manualContinuation").toBool()||!r.value("guidance").toArray().isEmpty()))
                out["remainingCommands"]=rows(r.value("remainingCommands"),command,256);
            if(verify){
                out["verifiedSteps"]=rows(r.value("verifiedSteps"),repairRow,150);
                if(r.value("executionFeedback").isObject())out["executionFeedback"]=repairRow(r.value("executionFeedback").toObject());
                if(r.value("technicalReview").isObject()){
                    const auto actualReview=r.value("technicalReview").toObject();
                    out["technicalReview"]=wholeSelectedStyle?fields(actualReview,{"done","warning","technicalIssue","durationMs","pictureContinuous","videoCount"}):review(actualReview);
                }
                if(!wholeSelectedStyle&&r.value("audioNotices").isArray())out["audioNotices"]=scalarArray(r.value("audioNotices"),64,512);
            }
            if(r.value("reviewRevision").isObject()){
                const auto rr=r.value("reviewRevision").toObject();auto clean=fields(rr,{"instruction","revision","attempt","reason"},1024);
                // The stored local quality intent may include previous
                // clarification context. Only the current owner literal
                // crosses this boundary, in both normal and repair paths.
                clean["originalIntent"]=p;
                arrayField(clean,rr,"earlierRepairs",24,512);out["reviewRevision"]=clean;
            }
            if(r.value("planFeedback").isString()&&validText(r.value("planFeedback").toString(),512))out["planFeedback"]=r.value("planFeedback");
            QJsonArray guide;
            for(auto v:r.value("guidance").toArray()){
                const auto g=v.toObject();if(!g.value("text").isString()||!validText(g.value("text").toString(),4096))return bad("本轮引导含本地路径或无法核对的内容。");
                auto row=fields(g,{"id","text","playheadMs","selectedClipId","createdAt"},4096);arrayField(row,g,"selectedClipIds",64);guide.append(row);
            }
            if(!guide.isEmpty())out["guidance"]=guide;
            if(containsAny(p,{"附件","参考文稿","参考文本","根据文稿","根据字幕","附加的"})){
                // Only current user-linked text/subtitle content. No path,
                // detached attachment, project object, or attached binary.
                QJsonArray attached;for(auto v:r.value("attachments").toArray()){
                    const auto a=v.toObject();bool linked=false;
                    for(auto l:ctx.job.value("attachments").toArray()){
                        const auto x=l.toObject();if(!a.value("path").toString().isEmpty()&&x.value("path")==a.value("path")&&x.value("kind")==a.value("kind")){linked=true;break;}
                    }
                    if(!linked||(a.value("kind")!="text"&&a.value("kind")!="subtitle"))continue;
                    if(!a.value("content").isString()||!validText(a.value("content").toString(),20000))return bad("附件含本地路径或无法安全投影。");
                    attached.append(fields(a,{"kind","content"},20000));
                }
                if(!attached.isEmpty())out["attachments"]=attached;
            }
        }
    }
    if(ctx.job.value("ownerProjectRoute").toObject().value("switched").toBool()&&r.value("guidance").toArray().isEmpty()){
        // The newly opened project supplies its real document; the
        // application's reset cursor is not an owner-selected timestamp.
        out.remove("playheadMs");out.remove("selectedClipId");out.remove("selectedClipIds");
    }
    if(wholeSelectedStyle){
        out.remove("selectedClipId");out.remove("selectedClipIds");out.remove("playheadMs");
        // Preserve only the independently verified visual plan/verify
        // fields, never model/fixture-supplied extra timeline facts.
    }
    return envelope(out);
}
} // namespace ProviderRequest
