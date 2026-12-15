#pragma once
#include "scopeevidence.h"
#include "legacygrammar.h"
#include "core/store.h"

// A finite legacy host compiler. Only an entire current imperative and
// independently resolved scope/units can grant these exact native commands.
// This is metadata identity, not the experimental full-byte source proof.
namespace LegacyScoped {
inline QString sourceIdentity(const QJsonObject &doc,const QJsonObject &row) {
    QJsonObject asset;const auto aid=row["assetId"].toString();
    if(aid.isEmpty()){
        // A native text-only subtitle has no media backing file. Bind its
        // stable logical identity; the row/document hashes separately bind
        // every text, timing and style field. Never claim a media digest.
        const auto pid=doc.value("id").toString(),rid=row.value("id").toString();
        const auto assetField=row.value("assetId");
        if(row.value("track")!="subtitle"||pid.isEmpty()||rid.isEmpty()||
           (!assetField.isUndefined()&&!assetField.isNull()&&(!assetField.isString()||!assetField.toString().isEmpty()))||
           ScopeEvidence::referenceRow(doc,rid)!=row)return {};
        return ScopeEvidence::snapshotHash(QJsonObject{{"kind","native_text_only"},{"projectId",pid},{"rowId",rid}});
    }
    for(auto v:doc["assets"].toArray()){const auto a=v.toObject();if(a["id"]!=aid)continue;
        if(!asset.isEmpty())return {};asset=a;}
    const QFileInfo f(asset["path"].toString());
    if(asset.isEmpty()||!f.isFile()||f.canonicalFilePath().isEmpty()||!f.metadataChangeTime().isValid())return {};
    const auto sig=QString::number(f.size())+"/"+QString::number(f.lastModified().toMSecsSinceEpoch())+
        "/"+QString::number(f.metadataChangeTime().toMSecsSinceEpoch());
    if(asset["contentSignature"]!=sig)return {};
    return ScopeEvidence::snapshotHash(QJsonObject{{"assetId",aid},{"kind",asset["kind"]},{"durationMs",asset["durationMs"]},
        {"path",f.canonicalFilePath()},{"signature",sig}});
}
inline bool requiresExact(const QString &prompt){
    return LegacyGrammar::parse(prompt).valid||LegacyGrammar::candidate(prompt);
}
inline bool independentVideo(const QJsonObject &doc,const QJsonObject &row){
    const auto id=row["id"].toString(),aid=row["assetId"].toString();
    if(row["track"]!="video"||id.isEmpty()||aid.isEmpty()||row["disabled"].toBool()||
       row["audioDetached"].toBool()||row["speed"].toDouble(1)!=1||
       row["sourceDurationMs"].toInteger(row["durationMs"].toInteger())!=row["durationMs"].toInteger()||
       row["transition"].isObject()||
       (row["sourceDurationMs"].isDouble()&&!row.contains("speed")))return false;
    for(auto key:{"pairId","separatedFrom","generatedState","generatedCaption","sourceClipId","audioStem"}){
        const auto v=row[key];if(!v.isUndefined()&&!v.isNull()&&v!=QString()&&v!=false)return false;
    }
    for(auto key:{"fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs"})if(row[key].toInteger()!=0)return false;
    const auto start=row["startMs"].toInteger(-1),in=row["inMs"].toInteger(-1),dur=row["durationMs"].toInteger(-1);
    if(start<0||in<0||dur<=1||start>2147483647LL||in>2147483647LL||dur>2147483647LL)return false;
    int assets=0;QSet<QString> ids;
    for(auto v:doc["assets"].toArray()){const auto a=v.toObject();if(a["id"]==aid){++assets;if(a["kind"]!="video"||in+dur>a["durationMs"].toInteger(-1))return false;}}
    for(auto v:doc["clips"].toArray()){const auto c=v.toObject();const auto cid=c["id"].toString();
        if(cid.isEmpty()||ids.contains(cid))return false;ids.insert(cid);
        if(cid==id)continue;
        if(c["transition"].toObject()["fromClipId"]==id)return false;
        for(auto key:{"separatedFrom","pairId","sourceClipId","linkedClipId","parentClipId","generatedFrom","transcribedFrom","paragraphVoiceId"})if(c[key]==id)return false;
    }
    return assets==1;
}
// Gain is an independent native property operation. Prove the actual
// sound-bearing row and its source, rather than inheriting authority from
// the previous edit or the trim/split geometry predicate.
inline bool soundTarget(const QJsonObject&doc,const QJsonObject&row,const QString&property={}){
    const auto track=row["track"].toString(),id=row["id"].toString(),aid=row["assetId"].toString();
    if(!QStringList{"video","audio","voice"}.contains(track)||row["disabled"].toBool()||row["audioDetached"].toBool()||
        id.isEmpty()||aid.isEmpty()||!row["volume"].isDouble())return false;
    const auto gain=row["volume"].toDouble(-1);
    if(!std::isfinite(gain)||gain<0||gain>4)return false;
    QJsonObject asset;QSet<QString> ids;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();if(a["id"]!=aid)continue;if(!asset.isEmpty())return false;asset=a;
    }
    for(auto v:doc["clips"].toArray()){
        const auto cid=v.toObject()["id"].toString();if(cid.isEmpty()||ids.contains(cid))return false;ids.insert(cid);
    }
    if(asset.isEmpty()||!ids.contains(id))return false;
    if(track=="video"){
        if(asset["kind"]!="video"||!asset["hasAudio"].toBool())return false;
    }else if(asset["kind"]!="audio"&&!(asset["kind"]=="video"&&asset["hasAudio"].toBool()))return false;
    if(QStringList{"原声","原音","原声音量","原音音量"}.contains(property)&&track!="video"&&
        ScopeEvidence::independentAudioRole(row,"original")!=1)return false;
    // Source timing is not changed, but an incoherent current row cannot
    // confer authority or be authenticated merely by its display name.
    const auto duration=row["durationMs"].toInteger(-1),in=row["inMs"].toInteger(-1);
    const auto speed=row["speed"].toDouble(1);
    if(duration<=0||duration>2147483647LL||in<0||in>2147483647LL||!std::isfinite(speed)||speed<0.1||speed>10.)return false;
    const auto span=row["sourceDurationMs"].toInteger(qRound64(duration*speed));
    return span>0&&span<=2147483647LL&&in+span<=asset["durationMs"].toInteger(-1);
}
// Native imported clips start with volume=1.0 (core/edits.cpp::clip)
// and AudioMix::gain applies that linear scalar to the source. Source
// nominal gain is exactly unity only for the independently authenticated
// unaltered imported audio sample stream; it is not a remembered prior
// timeline gain or a measured loudness estimate.
inline QString originalNominalContent(const QJsonObject&doc,const QJsonObject&row){
    if(row["track"]!="video"&&row["track"]!="audio")return {};
    const auto aid=row["assetId"].toString();
    QJsonObject source;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();if(a["id"]!=aid)continue;
        if(!source.isEmpty())return {};source=a;
    }
    if(source.isEmpty()||source["imported"]!=true||
       (!source["generated"].isUndefined()&&!source["generated"].isNull()&&source["generated"]!=false)||
       source.contains("audioLibrary")||source.contains("generatedSound")||source.contains("stemModel")||
       source.contains("motion"))return {};
    auto absent=[](const QJsonValue&v){return v.isUndefined()||v.isNull();};
    auto noString=[&](const QJsonValue&v){return absent(v)||(v.isString()&&v.toString().isEmpty());};
    auto noArray=[&](const QJsonValue&v){return absent(v)||(v.isArray()&&v.toArray().isEmpty());};
    const auto speed=row["speed"],timbre=row["audioTimbre"];
    if(!noString(row["audioStem"])||!noString(row["separatedFrom"])||
       (!absent(speed)&&(!speed.isDouble()||speed.toDouble()!=1.))||
       !noArray(row["audioEffects"])||(!noString(timbre)&&timbre!="original")||
       !noArray(row["mixEnvelope"]))return {};
    const auto mix=row["mixDb"];if(!mix.isUndefined()&&!mix.isNull()&&(!mix.isDouble()||mix.toDouble()!=0.))return {};
    for(auto key:{"fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs"}){
        const auto v=row[key];if(!v.isUndefined()&&!v.isNull()&&(!v.isDouble()||v.toDouble()!=0.))return {};
    }
    const auto content=source["contentId"].toString();
    static const QRegularExpression sha(QStringLiteral("^[0-9a-f]{64}$"));
    return sha.match(content).hasMatch()&&sourceIdentity(doc,row).size()==64?content:QString{};
}
inline bool visualFadeTarget(const QJsonObject&doc,const QJsonObject&row){
    // Fade is a visual property, not a geometry operation; existing audio
    // fades are legitimate and must not block this isolated visual edit.
    if(row.value("track")!="video"||row.value("disabled").toBool()||row.value("id").toString().isEmpty()||
       row.value("assetId").toString().isEmpty()||row.value("transition").isObject())return false;
    QSet<QString> ids;
    for(auto v:doc.value("clips").toArray()){
        const auto c=v.toObject();const auto id=c.value("id").toString();
        if(id.isEmpty()||ids.contains(id))return false;ids.insert(id);
        if(c.value("transition").toObject().value("fromClipId")==row.value("id"))return false;
    }
    const auto duration=row.value("durationMs").toInteger(-1),start=row.value("startMs").toInteger(-1),in=row.value("inMs").toInteger(-1);
    const auto speed=row.value("speed").toDouble(1);
    if(duration<=0||duration>2147483647LL||start<0||start>2147483647LL||in<0||in>2147483647LL||
       !std::isfinite(speed)||speed<.1||speed>10.)return false;
    const auto span=row.value("sourceDurationMs").toInteger(qRound64(duration*speed));
    if(span<=0||span>2147483647LL)return false;
    int matches=0;for(auto v:doc.value("assets").toArray()){const auto a=v.toObject();
        if(a.value("id")!=row.value("assetId"))continue;
        if(a.value("kind")!="video"||in+span>a.value("durationMs").toInteger(-1))return false;++matches;}
    if(matches!=1)return false;
    for(auto key:{"fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs"}){
        const auto v=row.value(key);if(!v.isUndefined()&&!v.isNull()&&(!v.isDouble()||v.toInteger(-1)<0||v.toInteger(-1)>duration))return false;
    }
    return true;
}
inline bool captionTarget(const QJsonObject&doc,const QJsonObject&row){
    if(row.value("track")!="subtitle"||row.value("disabled").toBool()||
       (!row.value("assetId").isUndefined()&&!row.value("assetId").isNull()&&
        (!row.value("assetId").isString()||!row.value("assetId").toString().isEmpty()))||
       row.value("id").toString().isEmpty()||!row.value("text").isString()||
       row.value("startMs").toInteger(-1)<0||row.value("startMs").toInteger(-1)>2147483647LL||
       row.value("durationMs").toInteger(-1)<=0||row.value("durationMs").toInteger(-1)>2147483647LL)return false;
    QSet<QString> ids;
    for(auto v:doc.value("clips").toArray()){
        const auto c=v.toObject();const auto id=c.value("id").toString();
        if(id.isEmpty()||ids.contains(id))return false;ids.insert(id);
    }
    return true;
}
// Independent native reading-time formula, deliberately aligned with
// core/edits.cpp and Rust contract: CJK char, word start, punctuation.
inline qint64 captionReadingDuration(const QString&text){
    bool inWord=false;qint64 ms=300;
    for(auto ch:text.toUcs4()){
        const auto script=QChar::script(ch);
        const bool cjk=script==QChar::Script_Han||script==QChar::Script_Hiragana||script==QChar::Script_Katakana||script==QChar::Script_Hangul;
        const bool word=!cjk&&QChar::isLetterOrNumber(ch);
        if(cjk)ms+=225;else if(word&&!inWord)ms+=360;else if(ch=='\n'||QChar::isPunct(ch))ms+=180;
        inWord=word;
    }
    return std::clamp<qint64>(ms,1000,2147483647LL);
}
inline bool automaticCaption(const QJsonObject&row){
    return row.value("durationMs").toInteger(-1)>0&&row.value("autoReadingMs").toInteger(-2)==row.value("durationMs").toInteger(-1);
}
// Fixed-placement deletion owns one complete native row, not the
// backing asset or any dependent transition/caption/stem/link. Reject
// unresolved relations rather than leaving a dangling reference.
inline bool removalTarget(const QJsonObject&doc,const QJsonObject&row){
    const auto track=row.value("track").toString(),id=row.value("id").toString();
    if(id.isEmpty()||row.value("disabled").toBool()||
       !QStringList{"video","audio","voice","subtitle"}.contains(track))return false;
    if(track=="subtitle"){
        if(!captionTarget(doc,row))return false;
    }else if(track=="video"){
        if(!visualFadeTarget(doc,row)||row.value("audioDetached").toBool())return false;
    }else if(!soundTarget(doc,row))return false;
    static const QStringList links{"pairId","separatedFrom","sourceClipId","linkedClipId","parentClipId",
        "generatedFrom","transcribedFrom","paragraphVoiceId","voiceClipId","captionClipId","audioStem","generatedState","generatedCaption"};
    for(const auto&key:links){const auto value=row.value(key);
        if(!value.isUndefined()&&!value.isNull()&&value!=QString()&&value!=false)return false;}
    if(row.value("transition").isObject())return false;
    QSet<QString> ids;
    for(auto v:doc.value("clips").toArray()){
        const auto peer=v.toObject();const auto other=peer.value("id").toString();
        if(other.isEmpty()||ids.contains(other))return false;ids.insert(other);
        if(other==id)continue;
        for(const auto&key:links)if(peer.value(key)==id)return false;
        if(peer.value("transition").toObject().value("fromClipId")==id)return false;
    }
    return ids.contains(id)&&sourceIdentity(doc,row).size()==64;
}
inline bool protectionsMatch(const QJsonObject&doc,const LegacyGrammar::Syntax&syntax,const QString&target,const QString&reference,const QString&priorAction={}){
    using P=LegacyGrammar::ProtectionKind;using O=LegacyGrammar::Operation;
    // Gain changes only the scalar volume, independent picture/time fields
    // and all non-target rows are kept by the native parity proof.
    auto ownFields=[&](int fields){
        if(fields<=0)return false;
        if(syntax.operation==O::Remove){
            const auto role=ScopeEvidence::referenceRow(doc,target).value("track").toString();
            const int unrelated=(role=="subtitle")?(LegacyGrammar::SoundField|LegacyGrammar::GainField|LegacyGrammar::PictureField):
                (role=="audio"||role=="voice")?(LegacyGrammar::PictureField|LegacyGrammar::TextField):LegacyGrammar::TextField;
            return (fields&~unrelated)==0;
        }
        if(syntax.operation==O::VisualFade)
            return !(fields&(LegacyGrammar::PictureField|LegacyGrammar::AllField|LegacyGrammar::OtherField|
                (syntax.fadeIn>=0?LegacyGrammar::FadeInField:0)|(syntax.fadeOut>=0?LegacyGrammar::FadeOutField:0)));
        if(syntax.operation==O::CaptionText){
            if(fields&(LegacyGrammar::TextField|LegacyGrammar::AllField|LegacyGrammar::OtherField))return false;
            const auto row=ScopeEvidence::referenceRow(doc,target);
            // Do not silently pin a previously automatic reading duration.
            if((fields&LegacyGrammar::TimeField)&&automaticCaption(row)&&captionReadingDuration(syntax.captionText)!=row.value("durationMs").toInteger())return false;
            return true;
        }
        return syntax.operation==O::Gain&&!(fields&(LegacyGrammar::GainField|LegacyGrammar::SoundField|LegacyGrammar::AllField|LegacyGrammar::TextField));
    };
    for(const auto &p:syntax.protections){
        if(p.kind==P::NonTarget)continue;
        if(p.kind==P::RoleHold){
            const auto targetRow=ScopeEvidence::referenceRow(doc,target);
            if(p.heldRoles.isEmpty()||targetRow.isEmpty())return false;
            const auto track=targetRow.value("track").toString();
            for(const auto &role:p.heldRoles){
                if(!QStringList{"video","audio","voice","music","original","effect","subtitle"}.contains(role))return false;
                // Full independent-audio protection cannot assume a
                // separate voice row is unrelated. Known different roles
                // may remain editable; a music/effect role of unknown
                // provenance is potentially protected, not disjoint.
                if((role=="subtitle"?track=="subtitle":
                    (role=="audio"&&track=="voice")||OwnerLocator::roleCertainty(targetRow,role)!=0))return false;
            }
            if(p.fields!=LegacyGrammar::NoField&&!ownFields(p.fields))return false;
            continue;
        }
        if(p.kind==P::TargetFields){if(!ownFields(p.fields))return false;continue;}
        if(p.kind==P::Specific||p.kind==P::ExceptTarget){
            const auto id=LegacyGrammar::resolve(doc,p.target,reference,priorAction);if(id.isEmpty())return false;
            if(p.kind==P::ExceptTarget){if(id!=target)return false;continue;}
            if(id==target&&!ownFields(p.fields))return false;
            continue;
        }
        return false;
    }
    return true;
}
inline double exactGain(const LegacyGrammar::Syntax&syntax,double current){
    using M=LegacyGrammar::GainMode;
    const double p=double(syntax.percentMilli)/100000.;
    double value=-1.;
    switch(syntax.gainMode){
        case M::Set:value=p;break;
        case M::SetDown:if(p>current)return -1.;value=p;break;
        case M::SetUp:if(p<current)return -1.;value=p;break;
        case M::Decrease:if(p>1.)return -1.;value=current*(1.-p);break;
        case M::Increase:value=current*(1.+p);break;
        case M::Scale:value=current*p;break;
        case M::PointsDown:value=current-p;break;
        case M::PointsUp:value=current+p;break;
        default:return -1.;
    }
    if(!std::isfinite(value)||value<0||value>4)return -1.;
    const double fixed=std::round(value*1e9)/1e9;
    if((value>0&&fixed<=0)||fixed==current)return -1.; // no fake delta / microscopic accidental mute
    return fixed;
}
inline QJsonObject compile(const QJsonObject &doc,const QString &prompt,const QString &reference={},const QString&priorAction={}){
    using O=LegacyGrammar::Operation;using E=LegacyGrammar::Edge;using D=LegacyGrammar::Domain;
    const auto syntax=LegacyGrammar::parse(prompt);
    if(!syntax.valid)return {};
    if(syntax.context!=LegacyGrammar::ContextAssertion::None&&doc["id"].toString().isEmpty())return {};
    if(syntax.context==LegacyGrammar::ContextAssertion::SamePriorProject&&reference.isEmpty())return {};
    const auto target=LegacyGrammar::resolve(doc,syntax.target,reference,priorAction);
    const auto row=ScopeEvidence::referenceRow(doc,target);
    const bool gainOp=syntax.operation==O::Gain;
    const bool fadeOp=syntax.operation==O::VisualFade,captionOp=syntax.operation==O::CaptionText,removeOp=syntax.operation==O::Remove;
    if((gainOp?!soundTarget(doc,row,syntax.gainProperty):fadeOp?!visualFadeTarget(doc,row):captionOp?!captionTarget(doc,row):removeOp?!removalTarget(doc,row):!independentVideo(doc,row))||
        !protectionsMatch(doc,syntax,target,reference,priorAction))return {};
    const auto nominalContent=syntax.originalNominalGain&&gainOp?originalNominalContent(doc,row):QString{};
    if(syntax.originalNominalGain&&nominalContent.isEmpty())return {};
    const auto n=syntax.ms,in=row["inMs"].toInteger(),dur=row["durationMs"].toInteger(),start=row["startMs"].toInteger();
    QJsonObject cmd;
    if(gainOp){
        const auto gain=exactGain(syntax,row["volume"].toDouble(-1));
        if(!std::isfinite(gain)||gain<0||gain>4)return {};
        cmd={{"type","volume"},{"clipId",target},{"volume",gain}};
    }else if(fadeOp){
        const auto fi=syntax.fadeIn<0?row.value("fadeInMs").toInteger():syntax.fadeIn;
        const auto fo=syntax.fadeOut<0?row.value("fadeOutMs").toInteger():syntax.fadeOut;
        if(fi<0||fo<0||fi+fo>dur||(fi==row.value("fadeInMs").toInteger()&&fo==row.value("fadeOutMs").toInteger()))return {};
        if((row.value("audioFadeInMs").isNull()&&fi!=row.value("fadeInMs").toInteger())||
           (row.value("audioFadeOutMs").isNull()&&fo!=row.value("fadeOutMs").toInteger()))return {};
        cmd={{"type","setFade"},{"clipId",target}};
        if(syntax.fadeIn>=0)cmd["fadeInMs"]=fi;if(syntax.fadeOut>=0)cmd["fadeOutMs"]=fo;
    }else if(removeOp){
        cmd={{"type","remove"},{"clipId",target}};
    }else if(captionOp){
        if(syntax.captionText.isEmpty()||syntax.captionText==row.value("text"))return {};
        cmd={{"type","subtitle"},{"clipId",target},{"text",syntax.captionText}};
    }else if(syntax.operation==O::Move){
        if(n<0||n==start||n+dur>2147483647LL)return {};
        cmd={{"type","move"},{"clipId",target},{"startMs",n}};
    }else if(syntax.operation==O::Split){
        QSet<qint64> candidates;
        auto add=[&](qint64 at){if(at>start&&at<start+dur)candidates.insert(at);};
        if(syntax.domain==D::Unspecified||syntax.domain==D::Timeline)add(n);
        if(syntax.domain==D::Unspecified||syntax.domain==D::Clip)add(start+n);
        if(syntax.domain==D::Unspecified||syntax.domain==D::Source)add(start+n-in);
        if(candidates.size()!=1)return {};
        cmd={{"type","split"},{"clipId",target},{"atMs",*candidates.begin()}};
    }else{
        if(n<=0||n>=dur)return {};
        // An explicit final duration without an edge uses the old native
        // retain-head convention. An unqualified definite shortening
        // removes from the tail (minimum displacement of the source in/out).
        const bool keep=syntax.operation==O::Keep;
        const bool remove=syntax.operation==O::Cut||syntax.operation==O::Shorten;
        if(!keep&&!remove)return {};
        if(syntax.operation==O::Cut&&syntax.edge==E::None)return {};
        const auto len=keep?n:dur-n;
        const auto offset=in+((keep&&syntax.edge==E::Tail)?dur-n:(remove&&syntax.edge==E::Head)?n:0);
        cmd={{"type","trim"},{"clipId",target},{"inMs",offset},{"durationMs",len}};
    }
    const auto source=sourceIdentity(doc,row);if(source.size()!=64)return {};
    QJsonObject plan{{"version",1},{"command",cmd},{"sourceIdentity",source},{"targetRowHash",ScopeEvidence::snapshotHash(row)}};
    if(removeOp){
        const auto rows=doc.value("clips").toArray();qsizetype index=-1;
        for(qsizetype i=0;i<rows.size();++i)if(rows.at(i).toObject().value("id")==target){if(index>=0)return {};index=i;}
        if(index<0)return {};
        plan["removalBeforeRow"]=row;plan["removalBeforeIndex"]=index;
    }
    if(syntax.originalNominalGain)
        plan["gainBasis"]=QJsonObject{{"kind","original_source_nominal"},{"unitGain",1.0},
            {"sourceIdentity",source},{"sourceContentId",nominalContent},{"currentGain",row["volume"]}};
    if(syntax.target.uniqueRole)
        plan["ownerLocator"]=QJsonObject{{"version",1},{"kind","unique_role"},{"targetId",target},{"assetId",row["assetId"]},{"role",syntax.target.role}};
    if(!syntax.target.exactName.isEmpty()){
        const auto named=OwnerLocator::resolveVisible(doc,{0,0,OwnerLocator::Kind::ExplicitName,syntax.target.exactName,syntax.target.role,false});
        if(!named.valid()||named.id!=target||named.row!=row)return {};
        plan["ownerLocator"]=QJsonObject{{"version",1},{"kind","visible_name"},{"targetId",target},{"assetId",named.assetId},
            {"labelHash",ScopeEvidence::promptHash(syntax.target.exactName)},{"labelSource",named.labelSource},{"role",syntax.target.role}};
    }
    return plan;
}
inline bool beforeMatches(const QJsonObject &binding,const QJsonObject &doc,const QString &prompt){
    const auto plan=binding["exactLegacyPlan"].toObject();
    return !plan.isEmpty()&&binding["projectId"]==doc["id"]&&
        compile(doc,prompt,binding["referenceTarget"].toString(),binding["referencePriorAction"].toString())==plan;
}
inline bool candidateMatches(const QJsonObject &candidate,const QJsonObject &command,const QJsonObject&doc={}){
    auto c=candidate;
    for(auto key:{"clipIds","name","replaceVoiceClipIds","sourceVoice"})if(c.value(key).isNull())c.remove(key);
    if(command.value("type")=="remove"&&c.value("ripple").isBool()&&!c.value("ripple").toBool())c.remove("ripple");
    if(command.value("type")=="setFade"){
        // An optional, explicitly unchanged edge may be echoed by the
        // helper. Only the owner-omitted edge can be normalized away, and
        // only if it matches the independently persisted current value.
        const auto row=ScopeEvidence::referenceRow(doc,command.value("clipId").toString());
        if(row.isEmpty())return false;
        for(auto key:{"fadeInMs","fadeOutMs"})if(!command.contains(key)&&c.contains(key)&&
            c.value(key).isDouble()&&c.value(key).toInteger(-1)==row.value(key).toInteger())c.remove(key);
    }
    return c==command;
}
// Native split obtains an unpredictable new ID. Normalize exactly the single
// independently proved new child only; validate EVERY other row and field.
inline QString resultHash(const QJsonObject &before,QJsonObject after,const QJsonObject &command){
    const auto type=command["type"].toString(),id=command["clipId"].toString();
    const auto targetRow=ScopeEvidence::referenceRow(before,id);
    if(type=="move"){
        const auto at=command.value("startMs").toInteger(-1);
        if(command.size()!=3||at<0||!independentVideo(before,targetRow)||at==targetRow.value("startMs").toInteger())return {};
        auto expected=before;
        auto rows=before.value("clips").toArray();
        qsizetype index=-1;
        for(qsizetype i=0;i<rows.size();++i)if(rows.at(i).toObject().value("id")==id){if(index>=0)return {};index=i;}
        if(index<0)return {};
        auto moved=targetRow;moved["startMs"]=at;rows.replace(index,moved);
        expected["clips"]=rows;
        // Native placement can ripple a neighbour or move a linked caption.
        // This request only admits a position delta on the selected row.
        return ScopeEvidence::semanticHash(expected)==ScopeEvidence::semanticHash(after)?ScopeEvidence::semanticHash(after):QString{};
    }
    if(type=="remove"){
        if(command.size()!=2||!removalTarget(before,targetRow))return {};
        auto expected=before;auto rows=expected.value("clips").toArray();qsizetype index=-1;
        for(qsizetype i=0;i<rows.size();++i)if(rows.at(i).toObject().value("id")==id){if(index>=0)return {};index=i;}
        if(index<0)return {};rows.removeAt(index);expected["clips"]=rows;
        // Native automatic fps may legitimately depend on timeline assets.
        // This exact finite grant does not authorize any project geometry
        // change, so refuse if native removal would change even that field.
        return ScopeEvidence::semanticHash(expected)==ScopeEvidence::semanticHash(after)?ScopeEvidence::semanticHash(after):QString{};
    }
    if(type=="setFade"||type=="subtitle"){
        auto expected=targetRow;
        if(type=="setFade"){
            if(!visualFadeTarget(before,targetRow))return {};
            const auto fi=command.value("fadeInMs").toInteger(targetRow.value("fadeInMs").toInteger()),fo=command.value("fadeOutMs").toInteger(targetRow.value("fadeOutMs").toInteger());
            if(command.size()<3||command.size()>4||
               (!command.contains("fadeInMs")&&!command.contains("fadeOutMs"))||
               (command.contains("fadeInMs")&&command.value("fadeInMs").toInteger(-1)<0)||
               (command.contains("fadeOutMs")&&command.value("fadeOutMs").toInteger(-1)<0)||fi<0||fo<0||fi+fo>targetRow.value("durationMs").toInteger()||
               (fi==targetRow.value("fadeInMs").toInteger()&&fo==targetRow.value("fadeOutMs").toInteger()))return {};
            for(auto it=command.constBegin();it!=command.constEnd();++it)if(!QStringList{"type","clipId","fadeInMs","fadeOutMs"}.contains(it.key()))return {};
            if((targetRow.value("audioFadeInMs").isNull()&&fi!=targetRow.value("fadeInMs").toInteger())||
               (targetRow.value("audioFadeOutMs").isNull()&&fo!=targetRow.value("fadeOutMs").toInteger()))return {};
            // Absent audio keys use old effective visual fade; native
            // materializes them before changing visual values, not after.
            for(const auto &suffix:{QStringLiteral("InMs"),QStringLiteral("OutMs")})
                if(!expected.contains("audioFade"+suffix))expected["audioFade"+suffix]=targetRow.value("fade"+suffix).toInteger();
            expected["fadeInMs"]=fi;expected["fadeOutMs"]=fo;
        }else{
            const auto text=command.value("text").toString();
            if(!captionTarget(before,targetRow)||command.size()!=3||text.isEmpty()||text.trimmed()!=text||text==targetRow.value("text"))return {};
            expected["text"]=text;
            if(automaticCaption(targetRow)){
                const auto d=captionReadingDuration(text);expected["durationMs"]=d;expected["autoReadingMs"]=d;
                for(const auto &prefix:{QStringLiteral("fade"),QStringLiteral("audioFade")}){
                    const auto in=prefix+"InMs",out=prefix+"OutMs";
                    if(expected.contains(in)||expected.contains(out)){
                        const auto fi=std::min(expected.value(in).toInteger(),d);
                        expected[in]=fi;expected[out]=std::min(expected.value(out).toInteger(),d-fi);
                    }
                }
            }
        }
        auto a=before,b=after;const auto original=a.take("clips").toArray(),rows=b.take("clips").toArray();
        if(original.size()!=rows.size()||ScopeEvidence::semanticHash(a)!=ScopeEvidence::semanticHash(b))return {};
        bool found=false;for(qsizetype i=0;i<original.size();++i){
            const auto old=original.at(i).toObject(),actual=rows.at(i).toObject();
            if(old.value("id")==id){if(found||actual!=expected)return {};found=true;}
            else if(old!=actual)return {};
        }
        return found?ScopeEvidence::semanticHash(after):QString();
    }
    if(type=="volume"){
        if(!soundTarget(before,targetRow)||!command["volume"].isDouble())return {};
        const auto gain=command["volume"].toDouble(-1);
        if(!std::isfinite(gain)||gain<0||gain>4||targetRow["volume"]==command["volume"])return {};
        auto a=before,b=after;const auto original=a.take("clips").toArray(),rows=b.take("clips").toArray();
        if(original.size()!=rows.size()||ScopeEvidence::semanticHash(a)!=ScopeEvidence::semanticHash(b))return {};
        bool found=false;
        for(qsizetype i=0;i<original.size();++i){
            auto expected=original.at(i).toObject();const auto actual=rows.at(i).toObject();
            if(expected["id"]==id){
                if(found)return {};found=true;expected["volume"]=gain;
                // Native volume reads inactive audioDetached via non-const
                // lookup; its optional null insertion is not a route change.
                if(!expected.contains("audioDetached")&&actual.contains("audioDetached")&&actual["audioDetached"].isNull())
                    expected["audioDetached"]=QJsonValue::Null;
            }
            if(expected!=actual)return {};
        }
        return found?ScopeEvidence::semanticHash(after):QString();
    }
    if(!independentVideo(before,targetRow))return {};
    const auto original=before["clips"].toArray();auto rows=after["clips"].toArray();
    const bool split=type=="split";if(!split&&type!="trim")return {};
    if(rows.size()!=original.size()+(split?1:0))return {};
    auto beforeRest=before,afterRest=after;beforeRest.remove("clips");afterRest.remove("clips");
    if(ScopeEvidence::semanticHash(beforeRest)!=ScopeEvidence::semanticHash(afterRest))return {};
    QSet<QString> ids;for(auto v:original)ids.insert(v.toObject()["id"].toString());
    constexpr const char *placeholder="__antcut_exact_split_child__";if(ids.contains(placeholder))return {};
    bool found=false;int offset=0;
    for(qsizetype i=0;i<original.size();++i){
        const auto old=original.at(i).toObject();const auto actual=rows.at(i+offset).toObject();
        if(old["id"]!=id){if(old!=actual)return {};continue;}
        if(found)return {};found=true;
        auto head=old;const auto duration=old["durationMs"].toInteger();
        if(split){
            const auto at=command["atMs"].toInteger(-1),delta=at-old["startMs"].toInteger();
            if(delta<=0||delta>=duration)return {};
            auto tail=old;const auto actualTail=rows.at(i+1).toObject();const auto newId=actualTail["id"].toString();
            if(newId.isEmpty()||ids.contains(newId)||newId==placeholder)return {};
            tail["id"]=newId;tail["startMs"]=at;tail["inMs"]=old["inMs"].toInteger()+delta;tail["durationMs"]=duration-delta;
            head["durationMs"]=delta;
            for(auto key:{"pairId","generatedState","generatedCaption"})tail.remove(key);
            if(old.contains("speed")){head["sourceDurationMs"]=delta;tail["sourceDurationMs"]=duration-delta;}
            for(auto prefix:{QStringLiteral("fade"),QStringLiteral("audioFade")})if(old.contains(prefix+"InMs")||old.contains(prefix+"OutMs")){
                head[prefix+"InMs"]=0;head[prefix+"OutMs"]=0;tail[prefix+"InMs"]=0;tail[prefix+"OutMs"]=0;
            }
            if(actual!=head||actualTail!=tail)return {};
            tail["id"]=placeholder;rows.replace(i+1,tail);offset=1;
        }else{
            const auto in=command["inMs"].toInteger(-1),dur=command["durationMs"].toInteger(-1),oldIn=old["inMs"].toInteger();
            if(dur<=0||dur>=duration||in<oldIn||in+dur>oldIn+duration)return {};
            head["inMs"]=in;head["durationMs"]=dur;
            // The native non-const speed lookup inserts its default null and
            // then stores the explicit source span, preserving 1x semantics.
            if(!head.contains("speed"))head["speed"]=QJsonValue::Null;
            head["sourceDurationMs"]=dur;
            for(auto prefix:{QStringLiteral("fade"),QStringLiteral("audioFade")})if(old.contains(prefix+"InMs")||old.contains(prefix+"OutMs")){
                head[prefix+"InMs"]=0;head[prefix+"OutMs"]=0;
            }
            if(actual!=head)return {};
        }
    }
    if(!found)return {};
    after["clips"]=rows;return ScopeEvidence::semanticHash(after);
}
// Removal has no surviving target row. Derive the private stamp from
// the actual prewrite plan, and reconstruct the exact semantic predecessor
// from the actual committed result. An empty lookup alone is never proof.
inline QJsonObject removedRowStamp(const QJsonObject&plan){
    const auto row=plan.value("removalBeforeRow").toObject();
    const auto index=plan.value("removalBeforeIndex").toInteger(-1);const auto hash=ScopeEvidence::snapshotHash(row);
    if(index<0||row.value("id")!=plan.value("command").toObject().value("clipId")||
       hash.size()!=64||plan.value("targetRowHash")!=hash)return {};
    return {{"id",row.value("id")},{"rowHash",hash},{"index",index},{"assetId",row.value("assetId")}};
}
inline bool removalResultCurrent(const QJsonObject&binding,const QJsonObject&entry,const QJsonObject&receipt,const QJsonObject&after){
    const auto plan=binding.value("exactLegacyPlan").toObject(),cmd=entry.value("command").toObject();
    const auto stamp=removedRowStamp(plan),row=plan.value("removalBeforeRow").toObject();
    if(cmd.value("type")!="remove"||cmd!=plan.value("command")||stamp.isEmpty()||
       receipt.value("exactRemovedRow")!=stamp||!receipt.value("exactResultRows").isArray()||
       !receipt.value("exactResultRows").toArray().isEmpty()||after.value("id")!=binding.value("projectId")||
       receipt.value("projectId")!=binding.value("projectId")||receipt.value("stepId")!=entry.value("stepId")||
       receipt.value("beforeHash")!=binding.value("snapshotHash")||receipt.value("beforeRevision")!=binding.value("revision")||
       receipt.value("afterRevision").toInteger(-1)!=receipt.value("beforeRevision").toInteger(-3)+1||
       receipt.value("afterRevision")!=after.value("revision")||receipt.value("afterHash")!=ScopeEvidence::snapshotHash(after)||
       receipt.value("sourceIdentity")!=plan.value("sourceIdentity")||plan.value("sourceIdentity").toString().size()!=64||
       receipt.value("exactResultHash")!=entry.value("exactResultHash")||
       entry.value("exactResultHash")!=ScopeEvidence::semanticHash(after))return false;
    auto rows=after.value("clips").toArray();
    for(auto v:rows)if(v.toObject().value("id")==cmd.value("clipId"))return false;
    const auto index=stamp.value("index").toInteger(-1);
    if(index<0||index>rows.size())return false;
    auto reconstructed=after;rows.insert(index,row);reconstructed["clips"]=rows;
    return entry.value("beforeSemanticHash")==ScopeEvidence::semanticHash(reconstructed)&&
        plan.value("sourceIdentity")==sourceIdentity(reconstructed,row)&&
        resultHash(reconstructed,after,cmd)==entry.value("exactResultHash").toString();
}
// Receipt is written in the same SQLite transaction as the native delta.
// Source identity requires the imported signature to still match the file.
inline QJsonObject receiptTarget(const QJsonObject &job,const QJsonObject &entry,const QJsonObject &after){
    const auto cmd=entry["command"].toObject();const auto type=cmd["type"].toString();
    if(job["scopeBoundSteps"].toArray().size()!=1||type=="split"||type=="remove")return {};
    const auto target=cmd["clipId"].toString();const auto row=ScopeEvidence::referenceRow(after,target);
    const auto source=sourceIdentity(after,row);
    if(target.isEmpty()||source.size()!=64||ScopeEvidence::snapshotHash(row).size()!=64)return {};
    return {{"version",2},{"ownerTurn",job["messageId"]},{"ownerPromptHash",ScopeEvidence::promptHash(job["prompt"].toString())},
        {"targetId",target},{"targetRowHash",ScopeEvidence::snapshotHash(row)},{"targetSourceIdentity",source}};
}
inline QString verifyPrior(const QJsonObject &prior,const QJsonObject &owner,const QJsonObject &receipt,
    const QJsonObject &doc,bool applied){
    const auto project=doc["id"].toString(),turn=owner["id"].toString();
    const auto plan=prior["scopeBoundSteps"].toArray();
    if(!applied||turn.isEmpty()||project.isEmpty()||prior["status"]!="completed"||
        prior["scope"]!=project||prior["projectId"]!=project||prior["messageId"]!=turn||
        owner["role"]!="user"||owner["text"]!=prior["prompt"]||plan.size()!=1)return {};
    const auto step=plan.first().toObject(),cmd=step["command"].toObject(),anchor=prior["scopeReferenceAnchor"].toObject();
    const auto id=cmd["clipId"].toString(),type=cmd["type"].toString();
    if(id.isEmpty()||type=="split"||type=="remove"||receipt["projectId"]!=project||receipt["stepId"]!=step["stepId"]||
        receipt["beforeRevision"].toInteger(-1)<0||receipt["afterRevision"].toInteger(-1)!=receipt["beforeRevision"].toInteger(-3)+1||
        receipt["beforeHash"].toString().size()!=64||receipt["afterHash"].toString().size()!=64||
        doc["revision"].toInteger(-1)<receipt["afterRevision"].toInteger(0)||
        anchor["projectId"]!=project||anchor["turnId"]!=turn||anchor["targetId"]!=id)return {};
    const auto binding=prior["scopeAtSend"].toObject();
    if(binding["projectId"]!=project||binding["messageId"]!=turn||binding["promptHash"]!=ScopeEvidence::promptHash(prior["prompt"].toString())||
        binding["revision"]!=receipt["beforeRevision"]||binding["snapshotHash"]!=receipt["beforeHash"])return {};
    const auto row=ScopeEvidence::referenceRow(doc,id);const auto rowHash=ScopeEvidence::snapshotHash(row);
    if(rowHash.size()!=64||row["disabled"].toBool()||anchor["rowHash"]!=rowHash||anchor["track"]!=row["track"])return {};
    if(receipt["version"]==2){
        const auto source=sourceIdentity(doc,row);
        if(receipt["ownerTurn"]!=turn||receipt["ownerPromptHash"]!=binding["promptHash"]||receipt["targetId"]!=id||
            receipt["targetRowHash"]!=rowHash||source.size()!=64||receipt["targetSourceIdentity"]!=source||
            anchor["version"]!=2||anchor["sourceIdentity"]!=source)return {};
    }else{
        if(receipt.contains("version")&&receipt["version"]!=1)return {};
        // V1 lacks a durable target/source field. It may corroborate only an
        // entirely identical committed document and a presently valid source.
        const auto weak=ScopeEvidence::referenceAssetHash(doc,row);
        if(receipt["afterRevision"]!=doc["revision"]||receipt["afterHash"]!=ScopeEvidence::snapshotHash(doc)||
            weak.isEmpty()||anchor["assetHash"]!=weak||sourceIdentity(doc,row).size()!=64)return {};
    }
    return id;
}
// A historical proof is only a locator for a *new* owner edit. It must
// still name the unique active native AI round, even if manual edits happen
// to reconstruct the same row bytes after undo. Verify at admission, after
// provider response and in the native transaction for every legacy scope.
inline bool requiresPriorScopedProof(const QJsonObject&job){
    const auto b=job.value("scopeAtSend").toObject();
    return ClauseCertificate::priorDirectionalShortenSpeech(job.value("prompt").toString())||
        b.value("referenceKind")=="verified_prior";
}
inline bool priorScopedCurrent(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    if(!requiresPriorScopedProof(job))return true;
    const auto binding=job.value("scopeAtSend").toObject(),p=binding.value("referencePriorProof").toObject();
    const auto pid=doc.value("id").toString(),jid=p.value("jobId").toString(),mid=p.value("turnId").toString(),sid=p.value("stepId").toString();
    if(pid.isEmpty()||jid.isEmpty()||mid.isEmpty()||sid.isEmpty()||jid==job.value("id")||mid==job.value("messageId")||
       binding.value("projectId")!=pid||binding.value("referenceKind")!="verified_prior")return false;
    const auto prior=db.get("jobs",jid),owner=db.get("chat/"+pid,mid),receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
    const auto steps=prior.value("scopeBoundSteps").toArray();
    const auto asserted=binding.value("referencePriorAction").toString();
    const auto actual=steps.size()==1?steps.first().toObject().value("command").toObject().value("type").toString():QString();
    const bool directional=ClauseCertificate::priorDirectionalShortenSpeech(job.value("prompt").toString());
    if(steps.size()!=1||steps.first().toObject().value("stepId")!=sid||
       (!asserted.isEmpty()&&(receipt.value("version")!=2||actual!=asserted))||
       (directional&&(asserted!="trim"||actual!="trim"||receipt.value("version")!=2))||
       !db.hasSingleActiveAIRoundEdit(pid,jid)||!db.applied(jid+"/"+sid)||
       p.value("receiptHash")!=ScopeEvidence::snapshotHash(receipt))return false;
    const auto target=verifyPrior(prior,owner,receipt,doc,db.applied("delta/"+pid+"/"+jid+"/"+sid));
    return !target.isEmpty()&&target==binding.value("referenceTarget");
}
inline bool priorDirectionalCurrent(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    return !ClauseCertificate::priorDirectionalShortenSpeech(job.value("prompt").toString())||priorScopedCurrent(db,job,doc);
}

}
