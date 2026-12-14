#pragma once
#include "turnexecutioncontract.h"
#include "providerwholescope.h"
#include "core/analysisinput.h"
#include "core/nativevisualevidence.h"
#include "core/sourceanalysis.h"
#include <exception>
#include <limits>
#include <algorithm>

// The selected-style shortening exception is a private current-timeline
// certificate. It is not a generic whole-library grant, a new editor
// capability, or permission to apply an arbitrary selected style's scripts.
namespace SelectedStyleComposition {
inline QJsonObject scope(const QJsonObject&doc,bool strictSound=false){
    QJsonArray primary;QJsonObject rows,assets,sources;QSet<QString> seen;
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();const auto id=a.value("id").toString();
        if(id.isEmpty()||assets.contains(id))return {};
        assets[id]=a;
    }
    for(auto v:doc.value("clips").toArray()){
        const auto c=v.toObject();const auto id=c.value("id").toString();
        if(id.isEmpty()||seen.contains(id))return {};seen.insert(id);
        if(c.value("track")!="video"||!c.value("videoLane").toString().isEmpty()||
           c.value("disabled").toBool()||c.value("opacity").toDouble(1)<=0)continue;
        const auto aid=c.value("assetId").toString();const auto a=assets.value(aid).toObject();
        const auto in=c.value("inMs").toInteger(-1),len=c.value("durationMs").toInteger(-1);
        const auto at=c.value("startMs").toInteger(-1);
        if(a.value("kind")!="video"||in<0||len<=1||in>2147483647LL||len>2147483647LL||
           at<0||at>std::numeric_limits<qint64>::max()-len||c.value("speed").toDouble(1)!=1||c.value("sourceDurationMs").toInteger(len)!=len||
           c.value("audioDetached").toBool())return {};
        auto desc=ProviderRebuild::sourceDescriptor(a);
        const auto dur=a.value("durationMs").toInteger(-1);
        if(desc.isEmpty()||!desc.value("available").toBool()||desc.value("signature").toString().isEmpty()||
           dur<0||in>dur||len>dur-in)return {};
        if(strictSound){
            // The audio-stream flag belongs to the imported file bytes, not
            // merely this pathname. Bind the original imported digest to the
            // freshly identified local observation before any candidate.
            static const QRegularExpression sha(QStringLiteral("^[a-f0-9]{64}$"));
            const auto h=a.value("contentId").toString();
            if(a.value("imported")!=true||!sha.match(h).hasMatch()||
               a.value("contentSignature")!=desc.value("signature"))return {};
            desc["importedContentId"]=h;
        }
        const auto rowHash=ScopeEvidence::snapshotHash(c);if(rowHash.size()!=64)return {};
        sources[aid]=desc;rows[id]=rowHash;primary.append(c);
    }
    if(primary.isEmpty())return {};
    auto pictures=doc;pictures["clips"]=primary;
    const auto ranges=Edit::videoSourceRanges(pictures);
    if(ranges.size()!=sources.size())return {};
    for(auto it=sources.begin();it!=sources.end();++it){
        auto d=it.value().toObject();const auto actual=ranges.value(it.key());
        if(!actual.isArray()||actual.toArray().isEmpty())return {};
        d["ranges"]=actual;it.value()=d;
    }
    return {{"rows",rows},{"ranges",ranges},{"sources",sources}};
}
inline QJsonObject freeze(const Store&db,const QJsonObject&turn,const QJsonObject&doc,const QJsonObject&style){
    if(!TurnExecutionContract::selectedStyle(turn)||!TurnExecutionContract::documentCurrent(turn,doc)||
       style.value("id").toString().isEmpty()||style.value("id")=="none")return {};
    auto p=scope(doc,turn.value("selectedStyleFullSound")==true);
    const auto h=ScopeEvidence::semanticHash(doc),styleHash=ScopeEvidence::snapshotHash(style);
    if(p.isEmpty()||h.size()!=64||styleHash.size()!=64)return {};
    const auto history=db.history(doc.value("id").toString(),1,false);
    p["version"]=1;p["projectId"]=doc.value("id");p["turnHash"]=ScopeEvidence::snapshotHash(turn);
    p["styleHash"]=styleHash;p["styleId"]=style.value("id");p["revision"]=doc.value("revision");
    if(turn.value("selectedStyleFullSound")==true)p["preserveOriginalSpan"]=true;
    p["semanticHash"]=h;p["historyHead"]=history.isEmpty()?QJsonValue(0):history.first().toObject().value("seq");
    return p;
}
inline bool requested(const QJsonObject&job){
    // Sticky routing identity only: even malformed/stale persisted markers
    // must fail inside the limited proof, never fall through to whole review.
    // current() independently rechecks the actual owner message and turn.
    // The disjoint whole-style starter route is independently sticky and
    // verifies its actual owner, sole source, empty baseline and receipt.
    if(!job.contains("selectedStyleProof")&&ProviderWholeScope::emptyBinStarter(job.value("prompt").toString())&&
       job.value("providerWholeScopeAtSend").toObject().value("constraints").toObject().value("emptyBinStarter")==true)
        return false;
    return job.contains("selectedStyleProof")||
        job.value("turnExecutionContract").toObject().contains("selectedStyleShorten")||
        TurnExecutionContract::inspect(job.value("prompt").toString()).selectedStyleShorten;
}
inline QJsonObject current(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto p=job.value("selectedStyleProof").toObject(),turn=job.value("turnExecutionContract").toObject();
    const auto pid=doc.value("id").toString(),jid=job.value("id").toString();
    const auto owner=db.get("chat/"+job.value("scope").toString(),job.value("messageId").toString());
    const auto style=job.value("style").toObject();
    if(!TurnExecutionContract::selectedStyle(turn)||!TurnExecutionContract::identity(turn,job,owner)||
       pid.isEmpty()||jid.isEmpty()||job.value("projectId")!=pid||job.value("scope")!=pid||p.value("version")!=1||
       p.value("projectId")!=pid||p.value("turnHash")!=ScopeEvidence::snapshotHash(turn)||p.value("revision")!=turn.value("revision")||
       (turn.value("selectedStyleFullSound")==true?p.value("preserveOriginalSpan")!=true:p.contains("preserveOriginalSpan"))||
       p!=owner.value("selectedStyleProof").toObject()||style!=owner.value("selectedStyleConfig").toObject()||
       p.value("styleHash")!=ScopeEvidence::snapshotHash(style)||p.value("styleId")!=style.value("id")||
       style.value("id")!=owner.value("styleId")||job.value("manager").toBool()||job.value("batch").toBool()||
       job.value("analysisOnly").toBool()||job.value("nameFromContent").toBool()||job.value("wantsExport").toBool()||
       job.value("typedIntentKey").isString()||job.value("creativeIntentKey").isString()||job.value("providerWholeScopeAtSend").isObject()||
       job.value("sourceScopeCertificate").isObject()||owner.value("sourceScopeCertificate").isObject()||
       job.value("retryBinding").isObject()||job.value("timelineRebuild").toBool()||
       !job.value("attachments").toArray().isEmpty()||!job.value("sourcePaths").toArray().isEmpty()||
       !job.value("guides").toArray().isEmpty()||!job.value("handling").toArray().isEmpty()||!job.value("acceptedGuides").toArray().isEmpty())
        return {};
    QJsonObject before;
    // Reuse existing durable project-history lineage rather than trusting
    // a newer current revision after the legitimate native edit.
    if(!ProviderWholeScope::nativeRoundCurrent(db,job,doc,p,&before))return {};
    if(!db.hasRoundEdits(pid,jid)&&!TurnExecutionContract::documentCurrent(turn,doc))return {};
    const auto base=scope(before,turn.value("selectedStyleFullSound")==true);
    if(base.isEmpty()||p.value("rows")!=base.value("rows")||p.value("ranges")!=base.value("ranges")||
       p.value("sources")!=base.value("sources"))return {};
    return p;
}
inline bool observation(const QJsonObject&p,const QString&aid,const QJsonObject&data){
    const auto ranges=p.value("ranges").toObject().value(aid).toArray();
    if(ranges.isEmpty()||(!data.value("audio").isUndefined()&&!data.value("audio").isNull())||
       !NativeVisualEvidence::current(data,ranges))return false;
    const auto source=data.value("source").toString();
    if(source!="Apple Vision · 本地抽帧"&&source!="FFmpeg + SqueezeNet + Tesseract")return false;
    for(auto v:data.value("segments").toArray()){
        const auto remote=v.toObject().value("visualProvider");
        if(!remote.isUndefined()&&!remote.isNull()&&(!remote.isString()||!remote.toString().isEmpty()))return false;
    }
    return true;
}
inline bool recordsCurrent(const Store&db,const QJsonObject&job,const QJsonObject&proof){
    const auto ranges=proof.value("ranges").toObject(),sources=proof.value("sources").toObject();
    const auto records=job.value("analysis").toArray();
    if(ranges.isEmpty()||job.value("analysisRanges")!=ranges||records.size()!=ranges.size())return false;
    static const QRegularExpression digest(QStringLiteral("^[a-f0-9]{64}$"));
    QSet<QString> seen;
    for(auto v:records){
        const auto ref=v.toObject();const auto aid=ref.value("assetId").toString();
        const auto source=sources.value(aid).toObject();
        if(proof.value("preserveOriginalSpan")==true&&ref.value("contentId")!=source.value("importedContentId"))return false;
        if(aid.isEmpty()||seen.contains(aid)||source.isEmpty()||ref.value("sourceRanges")!=ranges.value(aid)||
           ref.value("path")!=source.value("path")||ref.value("signature")!=source.value("signature")||
           !digest.match(ref.value("contentId").toString()).hasMatch()||ref.value("ref").toString().isEmpty()||
           !observation(proof,aid,db.get(SourceAnalysis::dataSpace,ref.value("ref").toString())))return false;
        seen.insert(aid);
    }
    return seen.size()==ranges.size();
}
// Measure only the certified, enabled primary-picture rows. Other lanes
// cannot mask an interior black gap introduced by this limited owner grant.
using TimelineRanges=QList<QPair<qint64,qint64>>;
inline bool rowRange(const QJsonObject&row,QPair<qint64,qint64>&out){
    const auto start=row.value("startMs").toInteger(-1),length=row.value("durationMs").toInteger(-1);
    if(start<0||length<=0||start>std::numeric_limits<qint64>::max()-length)return false;
    out={start,start+length};return true;
}
inline TimelineRanges primaryRanges(const QJsonObject&p,const QJsonObject&doc){
    const auto ids=p.value("rows").toObject();TimelineRanges ranges;QSet<QString> seen;
    if(ids.isEmpty())return {};
    for(auto v:doc.value("clips").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        if(!ids.contains(id))continue;
        QPair<qint64,qint64> range;
        if(seen.contains(id)||row.value("track")!="video"||!row.value("videoLane").toString().isEmpty()||
           row.value("disabled").toBool()||row.value("opacity").toDouble(1)<=0||!rowRange(row,range))return {};
        seen.insert(id);ranges.append(range);
    }
    if(seen.size()!=ids.size())return {};
    std::sort(ranges.begin(),ranges.end());TimelineRanges merged;
    for(const auto &r:ranges){
        if(merged.isEmpty()||r.first>merged.last().second)merged.append(r);
        else merged.last().second=qMax(merged.last().second,r.second);
    }
    return merged;
}
inline TimelineRanges gaps(const TimelineRanges&picture){
    TimelineRanges out;qint64 end=0;
    for(const auto &r:picture){
        if(r.first>end)out.append({end,r.first});
        end=r.second;
    }
    return out;
}
inline bool qualityPreserved(const QJsonObject&p,const QJsonObject&before,const QJsonObject&after){
    const auto original=primaryRanges(p,before),next=primaryRanges(p,after);
    if(original.isEmpty()||next.isEmpty())return false;
    const auto oldEnd=original.last().second,newEnd=next.last().second;
    // The requested main picture really becomes shorter. We have no
    // permission to shift other rows, or add/expand any preexisting gap.
    if(newEnd>=oldEnd)return false;
    const auto existingGaps=gaps(original);
    for(const auto &r:gaps(next)){
        bool covered=false;
        for(const auto &prior:existingGaps)
            if(r.first>=prior.first&&r.second<=prior.second){covered=true;break;}
        if(!covered)return false;
    }
    // A shorter picture endpoint must not silently crop playback of an
    // already-visible/audible non-target row during export. Leave preexisting
    // out-of-range content alone; never auto-trim/reflow it during review.
    const auto ids=p.value("rows").toObject();
    for(auto v:before.value("clips").toArray()){
        const auto row=v.toObject();
        if(ids.contains(row.value("id").toString())||row.value("disabled").toBool())continue;
        QPair<qint64,qint64> r;
        if(!rowRange(row,r))return false;
        if(r.first<oldEnd&&qMin(oldEnd,r.second)>newEnd)return false;
    }
    return true;
}

inline bool audioSpanCompatible(const QJsonObject&p,const QJsonObject&doc,const QJsonArray&commands){
    if(p.value("preserveOriginalSpan")!=true)return true;
    for(auto v:commands){
        const auto cmd=v.toObject();if(cmd.value("type")!="trim")continue;
        const auto row=ScopeEvidence::referenceRow(doc,cmd.value("clipId").toString());
        const auto source=p.value("sources").toObject().value(row.value("assetId").toString()).toObject();
        // Native imported proof must explicitly establish that the
        // source has no audio stream. Unknown old media is not silence.
        if(source.isEmpty()||source.value("hasAudio")!=false)return false;
    }
    return true;
}
// Actual trim candidate must be a proper subrange of an authorized primary
// row. Reuse native shadow behavior, preserve every other row/order/asset
// and permit only the established native speed/sourceSpan representation.
inline bool trimPlan(const QJsonObject&p,const QJsonObject&doc,const QJsonArray&commands,QJsonObject*result=nullptr){
    if(primaryRanges(p,doc).isEmpty()||!audioSpanCompatible(p,doc,commands))return false;
    auto shadow=doc;QSet<QString> used;
    for(auto v:commands){
        const auto c=v.toObject();const auto id=c.value("clipId").toString();
        if(c.value("type")!="trim"||!p.value("rows").toObject().contains(id)||used.contains(id))return false;
        used.insert(id);
        for(auto it=c.constBegin();it!=c.constEnd();++it){
            if(QStringList{"type","clipId","inMs","durationMs","stepId"}.contains(it.key()))continue;
            // The preexisting native reference/plan helpers read these
            // absent optionals into null. They cannot act as commands.
            if(!it.value().isNull()||!QStringList{"assetId","name","clipIds","assetIds","replaceVoiceClipIds","sourceVoice"}.contains(it.key()))return false;
        }
        const auto row=ScopeEvidence::referenceRow(shadow,id);
        const auto start=row.value("inMs").toInteger(-1),span=row.value("durationMs").toInteger(-1);
        const auto in=c.value("inMs").toInteger(-1),len=c.value("durationMs").toInteger(-1);
        if(row.isEmpty()||start<0||span<=1||start>2147483647LL||span>2147483647LL||
           !c.value("inMs").isDouble()||!c.value("durationMs").isDouble()||
           row.value("speed").toDouble(1)!=1||row.value("sourceDurationMs").toInteger(span)!=span||row.value("audioDetached").toBool()||
           len<qMin<qint64>(250,span-1)||len>=span||in<start||in>start+span||len>start+span-in)return false;
        auto next=shadow;
        try{
            auto label=Edit::applyTimelineAction(next,"trim",c);
            if(label.isEmpty())Edit::apply(next,"trim",c);else Edit::updateFrameRate(next);
        }catch(const std::exception&){return false;}
        const auto a=shadow.value("clips").toArray(),b=next.value("clips").toArray();
        if(a.size()!=b.size()||shadow.value("assets")!=next.value("assets"))return false;
        for(qsizetype i=0;i<a.size();++i){
            const auto before=a.at(i).toObject(),after=b.at(i).toObject();
            if(before.value("id")!=id){if(before!=after)return false;continue;}
            auto expected=before;expected["inMs"]=in;expected["durationMs"]=len;
            expected["sourceDurationMs"]=after.value("sourceDurationMs");
            if(after.value("sourceDurationMs").toInteger(-1)!=len)return false;
            if(!before.contains("speed")&&after.value("speed").isNull())expected["speed"]=QJsonValue::Null;
            if(expected!=after)return false;
        }
        if(!qualityPreserved(p,shadow,next))return false;
        shadow=next;
    }
    if(result)*result=shadow;
    return true;
}

// Review the actual saved native round, not a model's assertion or a
// persisted optimistic review flag. Reconstruct the frozen starting state;
// authorize only a replay-equivalent set of proper source-subrange trims.
inline bool reviewCurrent(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto p=current(db,job,doc);QJsonObject before;
    if(p.isEmpty()||!recordsCurrent(db,job,p)||!db.hasRoundEdits(doc.value("id").toString(),job.value("id").toString())||
       !ProviderWholeScope::nativeRoundCurrent(db,job,doc,p,&before)||!qualityPreserved(p,before,doc))return false;
    const auto ids=p.value("rows").toObject();
    // Actual verified steps record execution order; use those saved commands
    // rather than reverse-engineering a new plan from arbitrary changed rows.
    auto replay=before;int count=0;
    for(auto v:job.value("verifiedSteps").toArray()){
        const auto step=v.toObject(),command=step.value("command").toObject();
        QJsonObject next;
        if(step.value("result")!="saved"||command.value("type")!="trim"||!ids.contains(command.value("clipId").toString())||
           !trimPlan(p,replay,QJsonArray{command},&next))return false;
        replay=next;++count;
    }
    const auto hash=ScopeEvidence::semanticHash(replay);
    return count>0&&hash.size()==64&&hash==ScopeEvidence::semanticHash(doc);
}
}
