#pragma once
#include "providerrequest.h"
#include <QUuid>

// Experimental source-only generic editor identity boundary. Independent
// authorization/minimization MUST run first (ProviderRequest); ordinary
// native command validation/transactions MUST run after. Neither aliases nor
// a valid proposal grant a write. No active host route is enabled here.
namespace ProviderTurnAliasCodec {
inline constexpr int version=1;
inline constexpr qsizetype maxPayload=32*1024*1024,maxReply=1024*1024;
enum class Kind {Project,Clip,Asset,Lane,Marker,ExportSegment,Guide,Pair,StyleRef,VoiceRef,StickerRef,TransitionRef,AudioLibraryRef};
enum class Failure {None,Unsupported,InvalidScope,InvalidShape,PrivateText,Stale,Replayed};
struct Binding {
    QString project,owner,job,snapshot;
    qint64 revision=-1;
    quint64 epoch=0;
    bool operator==(const Binding&)const=default;
};
using Live=std::function<std::optional<Binding>()>;
inline QString prefix(Kind k){
    switch(k){
    case Kind::Project:return "P";case Kind::Clip:return "C";case Kind::Asset:return "A";
    case Kind::Lane:return "L";case Kind::Marker:return "M";case Kind::ExportSegment:return "E";
    case Kind::Guide:return "G";case Kind::Pair:return "R";
    case Kind::StyleRef:return "S";case Kind::VoiceRef:return "V";case Kind::StickerRef:return "K";
    case Kind::TransitionRef:return "T";case Kind::AudioLibraryRef:return "B";
    }return {};
}
inline QSet<QString> words(const QString&keys){
    const auto rows=keys.split(' ',Qt::SkipEmptyParts);
    return QSet<QString>(rows.begin(),rows.end());
}
inline bool keys(const QJsonObject&o,const QSet<QString>&allowed,const QSet<QString>&required={}){
    for(const auto&k:required)if(!o.contains(k))return false;
    for(auto it=o.constBegin();it!=o.constEnd();++it)if(!allowed.contains(it.key()))return false;
    return true;
}
inline QSet<QString> joined(QSet<QString> a,const QSet<QString>&b){a.unite(b);return a;}
inline bool safeNativeId(const QString&s){
    return !s.isEmpty()&&s.size()<=128&&!ProviderRequest::privateText(s)&&
        !s.contains(QChar(0));
}
inline bool numeric(const QJsonValue&v){return v.isDouble()&&std::isfinite(v.toDouble());}
// A strict raw JSON object parser: Qt alone collapses duplicate keys. Scan
// decoded UTF-8 object key spelling before allowing canonical parsing.
inline QJsonObject strictRaw(const QByteArray&raw){
    if(raw.isEmpty()||raw.size()>maxReply)return {};
    QJsonParseError error;const auto parsed=QJsonDocument::fromJson(raw,&error);
    if(error.error!=QJsonParseError::NoError||!parsed.isObject())return {};
    struct Frame{char kind;QSet<QString> seen;};QList<Frame> stack;
    for(qsizetype i=0;i<raw.size();++i){
        const char c=raw[i];
        if(c=='{'||c=='['){stack.append(Frame{c,{}});if(stack.size()>20)return {};}
        else if(c=='}'||c==']'){if(stack.isEmpty())return {};stack.removeLast();}
        else if(c=='"'){
            const auto begin=i;
            for(++i;i<raw.size()&&raw[i]!='"';++i)if(raw[i]=='\\')++i;
            if(i>=raw.size())return {};
            auto j=i+1;
            while(j<raw.size()&&QStringLiteral(" \t\r\n").contains(QChar::fromLatin1(raw[j])))++j;
            if(j<raw.size()&&raw[j]==':'){
                if(stack.isEmpty()||stack.last().kind!='{')return {};
                const auto key=QJsonDocument::fromJson(QByteArray("[")+raw.mid(begin,i-begin+1)+"]");
                if(!key.isArray()||key.array().size()!=1||!key.array().at(0).isString())return {};
                const auto name=key.array().at(0).toString();
                if(stack.last().seen.contains(name))return {};stack.last().seen.insert(name);
            }
        }
    }
    return stack.isEmpty()?parsed.object():QJsonObject{};
}
struct CommandShape {QSet<QString> required,optional;};
inline const QHash<QString,CommandShape>& commandShapes(){
    // Current public editor command subset. This is not the native edit
    // whitelist; remote workspace/path/library/identity-minting commands
    // remain explicitly unsupported until their own resource schemas exist.
    static const QHash<QString,CommandShape> shapes=[]{
        QHash<QString,CommandShape> s;
        auto add=[&](QString name,QString required={},QString optional={}){s.insert(name,{words(required),words(optional)});};
        add("rename","name");add("subtitle",{},"clipId startMs durationMs text fontSize color bold verticalAlign backplate fontFamily italic underline letterSpacing lineSpacing horizontalAlign backplateColor backplateOpacity outlineEnabled outlineColor outlineWidth outlineJoin");
        add("assembleVideo","segments");add("closeVideoGaps");
        add("createMotionGraphic","motion","atMs durationMs clipId");
        add("createGraphic","graphic startMs durationMs","stickerX stickerY stickerMotion stickerMotionMs stickerScale stickerColor stickerTextColor stickerTextOpacity stickerBackgroundColor stickerBackgroundOpacity stickerOpacity");
        add("setSticker","clipId","startMs durationMs stickerText stickerColor stickerTextColor stickerTextOpacity stickerBackgroundColor stickerBackgroundOpacity stickerOpacity stickerX stickerY stickerWidth stickerHeight stickerPadding stickerFontSize stickerRadius stickerMotion stickerMotionMs stickerScale stickerRotation graphic graphicPatch graphicPoint");
        add("cleanSpeech","clipId","removeFillers");add("alignMusicBeats");add("autoMixAudio",{},"prioritizeDialogue");add("unifyPicture",{},"mode");
        add("framePicture","clipId mode");add("split","clipId atMs");add("trim","clipId inMs durationMs");
        add("move","clipId startMs");add("remove","clipId");add("removeClips","clipIds","ripple");
        add("setTrackEnabled","track enabled","videoLane");add("setWorkRange",{},"inMs outMs clear");
        add("setTransform","clipId","scaleX scaleY positionX positionY rotation flipX opacity");
        add("setSpeed","clipId speed");add("setAdjustments","clipId","temperature tint saturation brightness contrast highlights shadows whites blacks sharpness vignette");
        add("setAudioEffects","clipId","audioTimbre audioEffects");add("setAudioFade","clipId","audioFadeInMs audioFadeOutMs");
        add("splitAll","atMs");add("trimLeft","clipId atMs");add("trimRight","clipId atMs");add("addMarker","atMs");
        add("detachAudio","clipId");add("separateVocals","clipId","keep");add("setClipEnabled","clipId enabled");
        add("setLook","clipId","preset brightness contrast saturation");add("setFade","clipId","fadeInMs fadeOutMs");
        add("resize","width height","fps");add("addClip","assetId track","startMs inMs durationMs volume");
        add("volume","clipId","volume volumeDb");add("export",{},"startMs endMs name");
        // Source-only voice reference (no learned/native library preset in
        // this tranche). Host still validates explicit narration authority.
        add("readClip","clipId","sourceVoice");
        add("narrate","startMs durationMs text","caption captionLines replaceVoiceClipIds rateWPM sourceVoice fontSize color verticalAlign bold backplate backplateColor backplateOpacity outlineEnabled outlineColor outlineWidth outlineJoin");
        return s;
    }();return shapes;
}
class Codec {
    struct Entry {Kind kind;QString native;};
    Binding binding_;
    Live live_;
    QString nonce_;
    QHash<QString,QString> forward_;
    QHash<QString,Entry> reverse_;
    QSet<QString> privateMarkers_;
    QJsonObject wire_;
    QString ownerPrompt_;
    Failure failure_=Failure::InvalidScope;
    bool consumed_=false;

    static QString mapKey(Kind k,const QString&id){return prefix(k)+QChar(31)+id;}
    bool current()const{const auto now=live_?live_():std::nullopt;return now&&*now==binding_;}
    bool collides(const QString&s)const{
        if(ProviderRequest::privateText(s))return true;
        for(const auto&m:privateMarkers_){
            if(m.isEmpty())continue;
            if(m.size()>=8){if(s.contains(m,Qt::CaseInsensitive))return true;}
            else {
                const QRegularExpression token("(?<![A-Za-z0-9_])"+QRegularExpression::escape(m)+"(?![A-Za-z0-9_])",
                    QRegularExpression::CaseInsensitiveOption);
                if(token.match(s).hasMatch())return true;
            }
        }return false;
    }
    bool text(const QJsonValue&v,qsizetype cap=20000)const{
        return v.isString()&&v.toString().size()<=cap&&!collides(v.toString());
    }
    bool scalar(const QJsonValue&v)const{
        return v.isNull()||v.isBool()||numeric(v)||text(v);
    }
    bool flat(const QJsonObject&o,const QSet<QString>&allowed)const{
        if(!keys(o,allowed))return false;
        for(auto it=o.constBegin();it!=o.constEnd();++it)if(!scalar(it.value()))return false;
        return true;
    }
    bool scalarList(const QJsonValue&v,qsizetype cap=256)const{
        if(!v.isArray()||v.toArray().size()>cap)return false;
        for(auto x:v.toArray())if(!scalar(x))return false;return true;
    }
    bool declare(Kind k,const QString&native,bool repeat=false){
        if(!safeNativeId(native))return false;
        const auto key=mapKey(k,native);
        if(forward_.contains(key))return repeat;
        const auto alias=nonce_+"_"+prefix(k)+QString::number(reverse_.size()+1);
        if(reverse_.contains(alias)||collides(alias))return false;
        forward_[key]=alias;reverse_.insert(alias,{k,native});return true;
    }
    bool reference(QJsonObject&row,const QString&key,Kind k,bool decode,bool empty=false)const{
        if(!row.contains(key))return true;
        const auto v=row.value(key);
        if(!v.isString())return false;
        const auto id=v.toString();
        if(empty&&id.isEmpty())return true; // primary lane/no bound source
        if(decode){
            const auto it=reverse_.constFind(id);
            if(it==reverse_.constEnd()||it->kind!=k)return false;
            row[key]=it->native;
        }else{
            const auto alias=forward_.value(mapKey(k,id));if(alias.isEmpty())return false;
            row[key]=alias;
        }
        return true;
    }
    bool references(QJsonObject&row,const QString&key,Kind k,bool decode)const{
        if(!row.contains(key))return true;const auto input=row.value(key);
        if(!input.isArray()||input.toArray().size()>1000)return false;
        QJsonArray list;QSet<QString> seen;
        for(auto v:input.toArray()){
            if(!v.isString()||seen.contains(v.toString()))return false;seen.insert(v.toString());
            QJsonObject item{{"id",v}};if(!reference(item,"id",k,decode))return false;list.append(item.value("id"));
        }
        row[key]=list;return true;
    }
    template<class F> bool object(QJsonObject&row,const QString&key,F fn)const{
        if(!row.contains(key))return true;const auto v=row.value(key);
        if(!v.isObject())return false;auto child=v.toObject();if(!fn(child))return false;row[key]=child;return true;
    }
    template<class F> bool rows(QJsonObject&row,const QString&key,F fn,qsizetype cap=2048)const{
        if(!row.contains(key))return true;const auto v=row.value(key);
        if(!v.isArray()||v.toArray().size()>cap)return false;QJsonArray out;
        for(auto item:v.toArray()){
            if(!item.isObject())return false;auto child=item.toObject();if(!fn(child))return false;out.append(child);
        }
        row[key]=out;return true;
    }
    bool nonRefs(const QJsonObject&row,const QSet<QString>&skip)const{
        for(auto it=row.constBegin();it!=row.constEnd();++it)if(!skip.contains(it.key())&&!scalar(it.value()))return false;
        return true;
    }
    bool geometry(const QJsonObject&o)const{
        return flat(o,words("x y width height left right top bottom inMs outMs startMs endMs durationMs atMs opacity scale rotation offsetX offsetY flipX flipY fit preset brightness contrast saturation volume gain"));
    }
    bool graphic(QJsonObject&o)const{
        const auto nested=words("items data");
        if(!keys(o,joined(words("kind title detail subtitle unit value theme mode placement animation fontScale pattern color backgroundColor textColor backgroundOpacity textOpacity opacity index label durationMs atMs zoom x y"),nested))||
           !nonRefs(o,nested))return false;
        for(const auto&k:nested)if(!rows(o,k,[&](QJsonObject&v){return flat(v,words("label value"));},20))return false;
        return true;
    }
    bool sourceVoice(QJsonObject&o,bool decode)const{
        return keys(o,words("assetId startMs endMs audioOnly speaker kind"),words("assetId startMs endMs"))&&
            nonRefs(o,words("assetId"))&&numeric(o.value("startMs"))&&numeric(o.value("endMs"))&&
            (!o.contains("audioOnly")||o.value("audioOnly").isBool())&&reference(o,"assetId",Kind::Asset,decode);
    }
    bool command(QJsonObject&o,bool decode)const{
        const auto type=o.value("type").toString();const auto it=commandShapes().constFind(type);
        if(it==commandShapes().constEnd()||!keys(o,joined(joined(it->required,it->optional),words("type")),
            joined(it->required,words("type"))))return false;
        const auto refs=words("clipId clipIds replaceVoiceClipIds assetId videoLane sourceVoice segments motion graphic graphicPatch graphicPoint captionLines audioEffects");
        if(!nonRefs(o,refs)||!reference(o,"clipId",Kind::Clip,decode)||!reference(o,"assetId",Kind::Asset,decode)||
           !reference(o,"videoLane",Kind::Lane,decode,true)||!references(o,"clipIds",Kind::Clip,decode)||
           !references(o,"replaceVoiceClipIds",Kind::Clip,decode))return false;
        const auto stringFields=words("name text track mode keep preset audioTimbre stickerText stickerColor stickerTextColor stickerBackgroundColor color fontFamily verticalAlign horizontalAlign backplateColor outlineColor outlineJoin");
        const auto booleanFields=words("caption enabled clear ripple removeFillers prioritizeDialogue flipX bold backplate italic underline outlineEnabled");
        for(auto i=o.constBegin();i!=o.constEnd();++i){
            if(i.key()=="type"||refs.contains(i.key()))continue;
            if(stringFields.contains(i.key())){if(!i.value().isString())return false;}
            else if(booleanFields.contains(i.key())){if(!i.value().isBool())return false;}
            else if(!numeric(i.value()))return false;
        }
        if(!object(o,"sourceVoice",[&](QJsonObject&v){return sourceVoice(v,decode);})||
           !rows(o,"segments",[&](QJsonObject&v){return keys(v,words("assetId inMs durationMs volume"),words("assetId inMs durationMs"))&&
                nonRefs(v,words("assetId"))&&numeric(v.value("inMs"))&&numeric(v.value("durationMs"))&&
                (!v.contains("volume")||numeric(v.value("volume")))&&reference(v,"assetId",Kind::Asset,decode);},120)||
           !object(o,"motion",[&](QJsonObject&v){return graphic(v);})||
           !object(o,"graphic",[&](QJsonObject&v){return graphic(v);})||
           !object(o,"graphicPatch",[&](QJsonObject&v){return graphic(v);})||
           !object(o,"graphicPoint",[&](QJsonObject&v){return graphic(v);}))return false;
        for(auto k:{"captionLines","audioEffects"})if(o.contains(k)){
            if(!scalarList(o.value(k),256))return false;
            for(auto v:o.value(k).toArray())if(!v.isString())return false;
        }
        return true;
    }
    // Existing C1/A1 locators are presentation labels, never reply IDs.
    // Only an owner-authored explicit token gets this optional wire label.
    bool editRef(QJsonObject&o,const QString&native,Kind kind)const{
        if(!o.contains("editRef"))return true;
        if(!o.value("editRef").isString())return false;
        const auto ref=o.value("editRef").toString();
        const QRegularExpression shape("^"+prefix(kind)+"[1-9][0-9]{0,5}$");
        if(shape.match(ref).hasMatch()&&!collides(ref)){
            const QRegularExpression token("(?<![A-Za-z0-9_])"+QRegularExpression::escape(ref)+"(?![A-Za-z0-9_])");
            if(token.match(ownerPrompt_).hasMatch())o["displayRef"]=ref;
        }
        o["editRef"]=forward_.value(mapKey(kind,native));return true;
    }
    bool clip(QJsonObject&o)const{
        const auto ids=words("id editRef assetId videoLane separatedFrom paragraphVoiceId voiceClipId captionClipId transcribedFrom pairId styleId captionStyleId voicePreset stickerId transitionId");
        const auto nested=words("crop mixEnvelope audioEffects graphic motion");
        const auto data=words("track videoLaneOrder startMs inMs durationMs volume disabled speed sourceDurationMs fadeInMs fadeOutMs audioFadeInMs audioFadeOutMs audioDetached autoReadingMs mixDb audioTimbre audioStem libraryAudioKind opacity rotation fit scale offsetX offsetY flipX flipY stickerX stickerY stickerWidth stickerHeight stickerPadding stickerFontSize stickerRadius stickerMotion stickerMotionMs stickerScale stickerTextColor stickerBackgroundColor stickerBackgroundOpacity stickerTextOpacity stickerOpacity transitionDurationMs scaleX scaleY positionX positionY temperature tint saturation brightness contrast highlights shadows whites blacks sharpness vignette fontSize fontFamily color verticalAlign horizontalAlign bold italic underline letterSpacing lineSpacing backplate backplateColor backplateOpacity outlineEnabled outlineColor outlineWidth outlineJoin stickerColor stickerRotation text stickerText");
        if(!keys(o,joined(joined(ids,nested),data),words("id"))||!nonRefs(o,joined(ids,nested)))return false;
        const auto native=o.value("id").toString();
        if(!reference(o,"id",Kind::Clip,false)||!reference(o,"assetId",Kind::Asset,false,true)||
           !reference(o,"videoLane",Kind::Lane,false,true)||!reference(o,"pairId",Kind::Pair,false,true))return false;
        for(auto k:{"separatedFrom","paragraphVoiceId","voiceClipId","captionClipId","transcribedFrom"})
            if(!reference(o,k,Kind::Clip,false,true))return false;
        for(auto [k,t]:std::initializer_list<std::pair<const char*,Kind>>{{"styleId",Kind::StyleRef},{"captionStyleId",Kind::StyleRef},
                        {"voicePreset",Kind::VoiceRef},{"stickerId",Kind::StickerRef},{"transitionId",Kind::TransitionRef}})
            if(!reference(o,k,t,false,true))return false;
        if(!editRef(o,native,Kind::Clip))return false;
        if(!object(o,"crop",[&](QJsonObject&v){return geometry(v);})||
           !rows(o,"mixEnvelope",[&](QJsonObject&v){return flat(v,words("atMs timeMs startMs endMs gain volume db mixDb"));},256)||
           !object(o,"graphic",[&](QJsonObject&v){return graphic(v);})||!object(o,"motion",[&](QJsonObject&v){return graphic(v);})||
           (o.contains("audioEffects")&&!scalarList(o.value("audioEffects"))))return false;
        return true;
    }
    bool asset(QJsonObject&o)const{
        const auto special=words("id editRef motion graphic sticker unknownMetadataFields audioLibrary");
        const auto allowed=words("kind durationMs width height fps hasAudio inTimeline sourceAvailable analysisStatus audioSampleRate audioChannels size videoCodec audioCodec codec codecName sampleRate channels audioStream pixelFormat name");
        if(!keys(o,joined(special,allowed),words("id"))||!nonRefs(o,special))return false;
        const auto native=o.value("id").toString();
        if(!reference(o,"id",Kind::Asset,false))return false;
        if(!editRef(o,native,Kind::Asset))return false;
        for(auto k:{"motion","graphic","sticker"})if(!object(o,k,[&](QJsonObject&v){return graphic(v);}))return false;
        return (!o.contains("unknownMetadataFields")||scalarList(o.value("unknownMetadataFields")))&&
            object(o,"audioLibrary",[&](QJsonObject&v){return keys(v,words("id kind title durationMs"))&&nonRefs(v,words("id"))&&
                reference(v,"id",Kind::AudioLibraryRef,false,true);});
    }
    bool analysis(QJsonObject&o)const{
        if(!keys(o,words("assetId cached sourceRanges analysis"),words("assetId sourceRanges analysis"))||
           !reference(o,"assetId",Kind::Asset,false)||(o.contains("cached")&&!scalar(o.value("cached")))||
           !rows(o,"sourceRanges",[&](QJsonObject&v){return flat(v,words("startMs endMs"));},256))return false;
        return object(o,"analysis",[&](QJsonObject&a){
            const auto special=words("segments audio");
            if(!keys(a,joined(words("durationMs hasAudio source visualTextEvidenceVersion nativeVisualEvidenceVersion"),special))||!nonRefs(a,special))return false;
            if(!rows(a,"segments",[&](QJsonObject&v){
                const auto nested=words("ocr labels");
                if(!keys(v,joined(words("startMs endMs sampleMs description localDescription tone visualProvider"),nested))||!nonRefs(v,nested))return false;
                return (!v.contains("ocr")||scalarList(v.value("ocr"),20))&&
                    rows(v,"labels",[&](QJsonObject&z){return flat(z,words("label confidence"));},24);
            },8192))return false;
            return object(a,"audio",[&](QJsonObject&v){
                const auto nested=words("speech levels speakers voiceReferences unverifiedAudioRanges");
                if(!keys(v,joined(words("status factEvidenceVersion speakerCount speakerStatus longComparisonWindows longComparisonMs"),nested))||!nonRefs(v,nested))return false;
                for(const auto&k:nested)if(!rows(v,k,[&](QJsonObject&s){
                    const auto extra=words("reviewReasons");
                    return keys(s,joined(words("startMs endMs text speaker origin uncertain soundLabel factSensitive verificationStatus meanTokenProbability criticalTokenProbabilityMin peakDbfs rmsDbfs audioOnly reason"),extra))&&
                        nonRefs(s,extra)&&(!s.contains("reviewReasons")||scalarList(s.value("reviewReasons"),16));
                },8192))return false;
                return true;
            });
        });
    }
    bool repair(QJsonObject&o)const{
        const auto nested=words("clipId command");
        return keys(o,joined(words("index type result saved revision clipCount durationMs actualDurationMs reason changedTimeline"),nested))&&
            nonRefs(o,nested)&&reference(o,"clipId",Kind::Clip,false,true)&&
            object(o,"command",[&](QJsonObject&v){return command(v,false);});
    }
    bool project(QJsonObject&o)const{
        const auto special=words("id clips assets markers exportSegments workRange");
        if(!keys(o,joined(words("revision width height fps name createdAt updatedAt durationMs"),special),words("id revision"))||
           !nonRefs(o,special)||!reference(o,"id",Kind::Project,false)||
           !rows(o,"clips",[&](QJsonObject&v){return clip(v);})||!rows(o,"assets",[&](QJsonObject&v){return asset(v);})||
           !object(o,"workRange",[&](QJsonObject&v){return geometry(v);}))return false;
        for(auto k:{"markers","exportSegments"})if(!rows(o,k,[&](QJsonObject&v){
            return keys(v,words("id name label startMs endMs atMs durationMs inMs outMs"))&&nonRefs(v,words("id"))&&
                reference(v,"id",QString(k)=="markers"?Kind::Marker:Kind::ExportSegment,false);},128))return false;
        return true;
    }
    bool transform(QJsonObject&o)const{
        const auto nested=words("project analysis selectedClipId selectedClipIds sourceVoiceReference editingTargets motionCuts remainingCommands guidance verifiedSteps executionFeedback technicalReview audioNotices attachments");
        const auto allowed=words("prompt sourceStudy timelineRebuild sourceVoiceRequested pictureEndMs executionMode requiresTimelineEdit pendingExport completedUntilMs manualContinuation playheadMs planFeedback creativeAuthority");
        if(!keys(o,joined(nested,allowed),words("prompt project"))||!nonRefs(o,nested)||!text(o.value("prompt"))||
           !object(o,"project",[&](QJsonObject&v){return project(v);})||!reference(o,"selectedClipId",Kind::Clip,false,true)||
           !references(o,"selectedClipIds",Kind::Clip,false)||
           !rows(o,"analysis",[&](QJsonObject&v){return analysis(v);},64)||
           !object(o,"sourceVoiceReference",[&](QJsonObject&v){return sourceVoice(v,false);})||
           !rows(o,"remainingCommands",[&](QJsonObject&v){return command(v,false);},256)||
           !rows(o,"verifiedSteps",[&](QJsonObject&v){return repair(v);},150)||
           !object(o,"executionFeedback",[&](QJsonObject&v){return repair(v);}))return false;
        if(!rows(o,"guidance",[&](QJsonObject&v){
            const auto refs=words("id selectedClipId selectedClipIds");
            return keys(v,joined(words("text playheadMs createdAt"),refs))&&nonRefs(v,refs)&&reference(v,"id",Kind::Guide,false)&&
                reference(v,"selectedClipId",Kind::Clip,false,true)&&references(v,"selectedClipIds",Kind::Clip,false);
        },64))return false;
        if(!object(o,"editingTargets",[&](QJsonObject&v){
            const auto refs=words("sourceOrder relativeSources requiredSources");
            const auto ranges=words("shotDuration sourceDuration shotCount perSourceCount outputGeometry");
            if(!keys(v,joined(joined(words("minimumPictureMs maximumPictureMs requiredTransition draftOnly"),refs),ranges))||
               !nonRefs(v,joined(refs,ranges)))return false;
            for(const auto&k:refs)if(!references(v,k,Kind::Asset,false))return false;
            for(const auto&k:ranges)if(!object(v,k,[&](QJsonObject&x){return flat(x,words("minMs maxMs min max approximate width height fps"));}))return false;
            return true;
        }))return false;
        if(!object(o,"technicalReview",[&](QJsonObject&r){
            const auto lists=words("issues warnings errors notices missing missingRequirements expectedEffects");
            const auto scalars=words("requested done warning continuous pictureContinuous durationMs pictureEndMs minDurationMs maxDurationMs status summary report revision technicalIssue gapMs overlapMs audioStatus videoCount duplicateCount expectedDurationMs actualDurationMs");
            if(!keys(r,joined(lists,scalars))||!nonRefs(r,lists))return false;
            for(const auto&k:lists)if(r.contains(k)&&!scalarList(r.value(k),64))return false;return true;
        }))return false;
        if(!rows(o,"attachments",[&](QJsonObject&v){return flat(v,words("kind content"));},64))return false;
        for(auto k:{"motionCuts","audioNotices"})if(o.contains(k)&&!scalarList(o.value(k)))return false;
        return true;
    }
    bool seedRows(const QJsonObject&wire,const QJsonObject&actual,const char*field,Kind kind){
        if(!wire.contains(field))return true;if(!wire.value(field).isArray())return false;
        QHash<QString,QJsonObject> native;QSet<QString> seen,displayRefs;
        for(auto v:actual.value(field).toArray()){
            const auto row=v.toObject();const auto id=row.value("id").toString();
            if(id.isEmpty()||native.contains(id))return false;native[id]=row;
        }
        for(auto v:wire.value(field).toArray()){
            if(!v.isObject())return false;const auto row=v.toObject();const auto id=row.value("id").toString();
            if(!native.contains(id)||seen.contains(id)||!declare(kind,id))return false;seen.insert(id);
            if(row.contains("editRef")){
                const auto ref=row.value("editRef").toString();
                if(ref.isEmpty()||displayRefs.contains(ref))return false;displayRefs.insert(ref);
            }
            const auto real=native.value(id);
            if(kind==Kind::Asset&&row.contains("name")&&row.value("name")!=ProviderRequest::basename(real.value("name").toString()))return false;
            if(kind==Kind::Marker||kind==Kind::ExportSegment)
                for(auto k:{"name","label"})if(row.contains(k)&&row.value(k)!=real.value(k))return false;
            if(kind==Kind::Clip){
                for(auto k:{"text","stickerText"})if(row.contains(k)&&row.value(k)!=real.value(k))return false;
                // Cross-reference identities in the authorized projection
                // must independently match the emitted actual native row.
                for(auto k:{"assetId","videoLane","separatedFrom","paragraphVoiceId","voiceClipId","captionClipId","transcribedFrom","pairId","styleId","captionStyleId","voicePreset","stickerId","transitionId"})
                    if(row.contains(k)&&row.value(k)!=real.value(k))return false;
                for(auto [k,t]:std::initializer_list<std::pair<const char*,Kind>>{{"videoLane",Kind::Lane},{"pairId",Kind::Pair},
                        {"styleId",Kind::StyleRef},{"captionStyleId",Kind::StyleRef},{"voicePreset",Kind::VoiceRef},
                        {"stickerId",Kind::StickerRef},{"transitionId",Kind::TransitionRef}}){
                    const auto x=row.value(k).toString();
                    if(!x.isEmpty()&&!declare(t,x,true))return false;
                }
            }else if(kind==Kind::Asset&&row.contains("audioLibrary")){
                const auto projected=row.value("audioLibrary").toObject(),real=native.value(id).value("audioLibrary").toObject();
                if(!row.value("audioLibrary").isObject()||projected.value("id")!=real.value("id"))return false;
                const auto x=projected.value("id").toString();
                if(!x.isEmpty()&&!declare(Kind::AudioLibraryRef,x,true))return false;
            }
        }
        return true;
    }
    void addMarkers(const QJsonObject&actual,const QJsonObject&authorized,const Binding&b){
        for(const auto&s:{b.project,b.owner,b.job,b.snapshot})privateMarkers_.insert(s);
        const auto collect=[&](const QJsonObject&r){
            for(auto k:{"id","assetId","videoLane","separatedFrom","paragraphVoiceId","voiceClipId","captionClipId","transcribedFrom","pairId",
                        "styleId","captionStyleId","voicePreset","stickerId","transitionId",
                        "contentId","contentSignature","path","filePath","sourcePath","proxyPath"})privateMarkers_.insert(r.value(k).toString());
            privateMarkers_.insert(r.value("audioLibrary").toObject().value("id").toString());
        };
        collect(actual);
        const auto projected=authorized.value("project").toObject();
        // Preserve user-readable labels already explicitly present in the
        // independently authorized view; omitted peer filenames remain private.
        const auto exposedName=[&](const QString&id,const QString&name){
            for(auto v:projected.value("assets").toArray()){
                const auto r=v.toObject();if(r.value("id")==id&&r.value("name")==ProviderRequest::basename(name))return true;
            }return false;
        };
        for(auto field:{"clips","assets","markers","exportSegments"})for(auto v:actual.value(field).toArray()){
            const auto r=v.toObject();collect(r);
            if(QString(field)=="assets"){
                const auto id=r.value("id").toString(),path=r.value("path").toString(),name=r.value("name").toString();
                if(!exposedName(id,name)){
                    privateMarkers_.insert(name);privateMarkers_.insert(r.value("fileName").toString());
                    const QFileInfo f(path);privateMarkers_.insert(f.fileName());privateMarkers_.insert(f.completeBaseName());
                }
            }
        }
        if(projected.value("name")!=ProviderRequest::basename(actual.value("name").toString()))privateMarkers_.insert(actual.value("name").toString());
        for(auto v:authorized.value("guidance").toArray())privateMarkers_.insert(v.toObject().value("id").toString());
        privateMarkers_.remove(QString{});
    }
public:
    Codec()=default;Codec(const Codec&)=delete;Codec&operator=(const Codec&)=delete;
    Codec(Codec&&)=default;Codec&operator=(Codec&&)=default;
    // authorized is the original, independently scoped native projection,
    // not arbitrary model/transport data. Actual doc contains current
    // identity rows; native owner/epoch/freshness comes from a host closure.
    static Codec freeze(const QJsonObject&authorized,const QJsonObject&actual,const Binding&binding,Live live){
        Codec c;c.binding_=binding;c.live_=std::move(live);
        if(!c.current()||binding.project.isEmpty()||binding.owner.isEmpty()||binding.job.isEmpty()||
           actual.value("id")!=binding.project||actual.value("revision")!=binding.revision||
           ScopeEvidence::snapshotHash(actual)!=binding.snapshot||binding.snapshot.size()!=64)return c;
        // Do not silently drop unimplemented route/resource semantics.
        for(auto k:{"typedIntentContract","dialogueContract","readEvidence","creativeStudyOnly","reviewRevision","library","style","editorSkill","visualTextCandidates","visualTextStudy"})
            if(authorized.contains(k)){c.failure_=Failure::Unsupported;return c;}
        if(authorized.value("executionMode")=="propose"){c.failure_=Failure::Unsupported;return c;}
        const auto p=authorized.value("project").toObject();
        if(p.value("id")!=binding.project||p.value("revision")!=binding.revision||
           (p.contains("name")&&p.value("name")!=ProviderRequest::basename(actual.value("name").toString())))return c;
        c.nonce_="d"+QUuid::createUuid().toString(QUuid::Id128);
        c.ownerPrompt_=authorized.value("prompt").toString();
        c.addMarkers(actual,authorized,binding);
        if(!c.declare(Kind::Project,binding.project)||
           !c.seedRows(p,actual,"clips",Kind::Clip)||!c.seedRows(p,actual,"assets",Kind::Asset)||
           !c.seedRows(p,actual,"markers",Kind::Marker)||!c.seedRows(p,actual,"exportSegments",Kind::ExportSegment))return c;
        for(auto v:authorized.value("guidance").toArray()){
            const auto row=v.toObject();
            if(!v.isObject()||!c.declare(Kind::Guide,row.value("id").toString()))return c;
        }
        c.wire_=authorized;
        if(!c.transform(c.wire_)){c.wire_={};c.failure_=Failure::InvalidShape;return c;}
        c.wire_["version"]=version;c.wire_["dispatch"]=c.nonce_;
        if(QJsonDocument(c.wire_).toJson(QJsonDocument::Compact).size()>maxPayload||!c.current()){
            c.wire_={};c.failure_=Failure::Stale;return c;
        }
        c.failure_=Failure::None;return c;
    }
    bool ready()const{return failure_==Failure::None&&!consumed_&&!wire_.isEmpty();}
    Failure failure()const{return failure_;}
    QJsonObject providerPayload()const{return ready()?wire_:QJsonObject{};}
    bool basisCurrent()const{return failure_==Failure::None&&current();}
    // Decode only the raw response schema. No fallback native ID, short-ref
    // lookup, case folding, inference, normalization or recursive text rewrite.
    QJsonObject decode(const QByteArray&bytes){
        if(consumed_){failure_=Failure::Replayed;return {};}
        if(!ready()||!current()){consumed_=true;failure_=Failure::Stale;return {};}
        consumed_=true;auto r=strictRaw(bytes);
        const auto required=words("version dispatch reply commands"),optional=words("planSummary suggestedProjectName completionCheck");
        if(!keys(r,joined(required,optional),required)||r.value("version")!=version||r.value("dispatch")!=nonce_||
           !text(r.value("reply"),4096)||!r.value("commands").isArray()||
           !rows(r,"commands",[&](QJsonObject&v){return command(v,true);},1000)){
            failure_=Failure::InvalidShape;return {};
        }
        for(auto k:{"planSummary","suggestedProjectName"})if(r.contains(k)&&!text(r.value(k),512)){failure_=Failure::InvalidShape;return {};}
        if(!object(r,"completionCheck",[&](QJsonObject&v){return keys(v,words("status summary"),words("status summary"))&&
            text(v.value("status"),32)&&text(v.value("summary"),512);})||!current()){failure_=Failure::Stale;return {};}
        r.remove("version");r.remove("dispatch");return r;
    }
};
} // namespace ProviderTurnAliasCodec
