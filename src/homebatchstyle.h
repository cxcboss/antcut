#pragma once
#include "homescope.h"
#include "providerrebuildscope.h"
#include "core/sourceanalysis.h"
#include "core/visualtextevidence.h"
#include "core/edits.h"
#include "scopeevidence.h"
#include <algorithm>
#include <limits>
namespace HomeBatchStyle {
inline bool requested(const QJsonObject&job){
    return job.contains("homeBatchStyleProof")||
        job.value("homeChildBasis").toObject().value("operation").toObject().contains("homeBatchStyle");
}
inline QJsonObject baseStyle(const Store&db,const QJsonObject&job){
    if(!HomeScope::childCurrent(db,job)||!job.value("batch").toBool()||
       job.value("homeChildBasis").toObject().value("createdHere")!=true||
       job.value("homeChildBasis").toObject().value("kind")!="edit"||
       job.value("sourcePaths").toArray().size()!=1||job.value("attachments").toArray().size()!=1||
       job.value("wantsExport").toBool())return {};
    const auto op=job.value("homeChildBasis").toObject().value("operation").toObject();
    const auto style=op.value("homeBatchStyle").toObject();
    const auto parent=db.get("jobs",job.value("homeManagerId").toString());
    if(style.isEmpty()||style!=job.value("style").toObject()||style.value("id")!=op.value("styleId")||
       style!=parent.value("homeScopeAtSend").toObject().value("selectedVideoBatchStyle")||
       !HomeScope::selectedVideoBatch(parent.value("prompt").toString(),parent.value("attachments").toArray(),style))return {};
    if(QFileInfo(job.value("sourcePaths").toArray().first().toString()).canonicalFilePath()!=
       QFileInfo(job.value("attachments").toArray().first().toObject().value("path").toString()).canonicalFilePath())return {};
    return style;
}
inline QJsonObject freeze(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto style=baseStyle(db,job);
    const auto id=job.value("id").toString(),pid=job.value("projectId").toString();
    if(style.isEmpty()||doc.value("id")!=pid||doc.value("assets").toArray().size()!=1||
       doc.value("clips").toArray().size()!=1||!db.applied(id+"/source"))return {};
    const auto a=doc.value("assets").toArray().first().toObject(),row=doc.value("clips").toArray().first().toObject();
    const auto aid=a.value("id").toString(),path=a.value("path").toString();
    const auto dur=a.value("durationMs").toInteger(-1);const auto digest=a.value("contentId").toString();
    if(a.value("kind")!="video"||aid.isEmpty()||digest.size()!=64||dur<=0||
       QFileInfo(path).canonicalFilePath()!=QFileInfo(job.value("sourcePaths").toArray().first().toString()).canonicalFilePath()||
       row.value("assetId")!=aid||row.value("track")!="video"||row.value("inMs").toInteger(-1)!=0||
       row.value("startMs").toInteger(-1)!=0||row.value("durationMs").toInteger(-1)!=dur)return {};
    const auto desc=ProviderRebuild::sourceDescriptor(a);
    const auto h=db.history(pid,1,false);
    if(!desc.value("available").toBool()||h.isEmpty()||h.first().toObject().value("roundId")!=id||
       h.first().toObject().value("actor")!="AI")return {};
    return {{"version",1},{"childId",id},{"projectId",pid},{"ownerHash",ScopeEvidence::promptHash(job.value("prompt").toString())},
        {"styleHash",ScopeEvidence::snapshotHash(style)},{"revision",doc.value("revision")},
        {"initialHash",ScopeEvidence::semanticHash(doc)},{"historyHead",h.first().toObject().value("seq")},
        {"asset",a},{"primary",row},{"sources",QJsonObject{{aid,desc}}}};
}
inline bool validPicture(const QJsonObject&proof,const QJsonObject&doc){
    const auto a=proof.value("asset").toObject(),base=proof.value("primary").toObject();
    if(doc.value("assets").toArray()!=QJsonArray{a})return false;
    QSet<QString> ids;int pictures=0;
    for(auto v:doc.value("clips").toArray()){
        const auto r=v.toObject();const auto id=r.value("id").toString();
        if(id.isEmpty()||ids.contains(id))return false;ids.insert(id);
        const auto start=r.value("startMs").toInteger(-1),dur=r.value("durationMs").toInteger(-1);
        if(start<0||dur<=0||start>std::numeric_limits<qint64>::max()-dur)return false;
        if(r.value("track")=="video"){
            ++pictures;
            const auto in=r.value("inMs").toInteger(-1),span=r.value("sourceDurationMs").toInteger(dur);
            if(r.value("assetId")!=a.value("id")||!r.value("videoLane").toString().isEmpty()||r.value("disabled").toBool()||
               in<0||span<=0||span>a.value("durationMs").toInteger()-in||
               r.value("speed").toDouble(1)!=1||r.value("volume").toDouble(1)!=base.value("volume").toDouble(1)||
               r.value("transition")!=base.value("transition"))return false;
            for(auto key:{"audioDetached","audioEffects","mixDb","audioFadeInMs","audioFadeOutMs","audioEnvelope","audioDisabled","audioGain"})
                if(r.value(key)!=base.value(key))return false;
        }else if(r.value("track")=="subtitle"){
            if(!r.value("assetId").toString().isEmpty()||r.value("text").toString().trimmed().isEmpty())return false;
        }else return false;
    }
    return pictures>0;
}
inline QJsonObject current(const Store&db,const QJsonObject&job,const QJsonObject&doc){
    const auto proof=job.value("homeBatchStyleProof").toObject(),style=baseStyle(db,job);
    const auto aid=proof.value("asset").toObject().value("id").toString(),pid=job.value("projectId").toString(),id=job.value("id").toString();
    if(proof.value("version")!=1||style.isEmpty()||proof.value("childId")!=id||proof.value("projectId")!=pid||
       proof.value("ownerHash")!=ScopeEvidence::promptHash(job.value("prompt").toString())||
       proof.value("styleHash")!=ScopeEvidence::snapshotHash(style)||!validPicture(proof,doc)||
       ProviderRebuild::sourceDescriptor(proof.value("asset").toObject())!=proof.value("sources").toObject().value(aid))return {};
    auto before=doc;
    const auto h=db.history(pid,1,false);
    const auto baseline=proof.value("historyHead").toInteger(-1);
    if(h.isEmpty()||baseline<1)return {};
    if(h.first().toObject().value("seq").toInteger()!=baseline){
        const auto entries=db.undoEntries(pid,false,true);
        if(entries.isEmpty()||entries.size()>120)return {};
        const auto history=db.history(pid,int(entries.size()),false);
        bool reached=false;
        for(qsizetype i=0;i<entries.size();++i){
            const auto entry=entries.at(i).toObject();
            if(entry.value("seq").toInteger()==baseline){reached=true;break;}
            if(i>=history.size())return {};
            const auto row=history.at(i).toObject();
            if(entry.value("seq")!=row.value("seq")||row.value("roundId")!=id||row.value("actor")!="AI"||
               row.value("undone").toBool()||Edit::replay(before,entry.value("patch").toArray(),true)!=0)return {};
        }
        if(!reached)return {};
    }
    if(ScopeEvidence::semanticHash(before)!=proof.value("initialHash"))return {};
    return proof;
}
inline QJsonObject observation(const Store&db,const QJsonObject&job,const QJsonObject&proof){
    const auto refs=job.value("analysis").toArray();
    if(refs.size()!=1)return {};
    const auto ref=refs.first().toObject(),a=proof.value("asset").toObject();
    if(ref.value("contentId")!=a.value("contentId")||!ProviderRebuild::record(proof,ref))return {};
    const auto data=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
    if(data.value("segments").toArray().isEmpty())return {};
    auto row=ref;row["analysis"]=data;return row;
}
inline bool captionEvidence(const QJsonObject&observation,const QString&text,const QJsonObject&job){
    if(text.isEmpty()||!ProviderRequest::validText(text,160))return false;
    const auto prompt=job.value("prompt").toString();
    if(prompt.contains("「"+text+"」")||prompt.contains("“"+text+"”"))return true;
    // Remote scene descriptions are editorial observations, not a
    // provenance grant for product numbers or claims. Exact owner text or
    // the existing local high-confidence OCR contract is needed for those.
    static const QRegularExpression factual(QStringLiteral(
        R"((?:\p{Nd}|[零〇一二三四五六七八九十百千万两]+(?:元|块钱|个|条|毫米|厘米|米|升|毫升|克|斤|秒|分钟|小时|天|年|月|日|度|倍|%|％)|售价|价格|原价|报价|折扣|规格|容量|长度|重量|日期|时长|赠送|运费|保修|保证|承诺|品牌|型号|成分|产地|认证|功效|治愈))"));
    const bool fact=factual.match(text).hasMatch();
    const auto analysis=observation.value("analysis").toObject();
    const bool localHighOcr=VisualTextEvidence::current(analysis);
    for(auto v:analysis.value("segments").toArray()){
        const auto s=v.toObject();
        const auto sample=s.value("sampleMs").toInteger(-1);
        if(!VisualTextEvidence::scopedSample(observation,sample)||sample<s.value("startMs").toInteger(-1)||
           sample>=s.value("endMs").toInteger(-1))continue;
        if(localHighOcr)for(auto o:s.value("ocr").toArray())if(o.toString()==text)return true;
        if(fact)continue;
        for(auto k:{"description","localDescription"})if(s.value(k).toString().contains(text))return true;
    }
    return false;
}
inline bool command(const QJsonObject&proof,const QJsonObject&observation,const QJsonObject&job,QJsonObject&doc,const QJsonObject&cmd){
    const auto type=cmd.value("type").toString();
    if(!QStringList{"trim","trimLeft","trimRight","split","move","remove","removeClips","assembleVideo","closeVideoGaps",
        "setTransform","setLook","setFade","setAdjustments","framePicture","subtitle"}.contains(type))return false;
    for(auto k:{"path","sourcePath","filePath","directory","outputPath","projectId","projectIds","audioId","replaceVoiceClipIds","sourceVoice"})
        if(!cmd.value(k).isUndefined()&&!cmd.value(k).isNull()&&!(cmd.value(k).isArray()&&cmd.value(k).toArray().isEmpty()))return false;
    const auto clips=doc.value("clips").toArray();
    const auto isPicture=[&](const QJsonValue&id){for(auto v:clips)if(v.toObject().value("id")==id&&v.toObject().value("track")=="video")return true;return false;};
    if(type=="subtitle"){
        if(CreativeAuthority::protection(job.value("prompt").toString(),doc).value("forbidNewCaption").toBool()||
           !cmd.value("clipId").toString().isEmpty()||!captionEvidence(observation,cmd.value("text").toString(),job))return false;
        const auto start=cmd.value("startMs").toInteger(-1),duration=cmd.value("durationMs").toInteger(-1);
        if(start<0||duration<=0||Edit::videoCueDuration(doc,start,duration)!=duration)return false;
    }else{
        if(cmd.value("clipId").isString()&&!cmd.value("clipId").toString().isEmpty()&&!isPicture(cmd.value("clipId")))return false;
        for(auto id:cmd.value("clipIds").toArray())if(!isPicture(id))return false;
    }
    const auto before=doc;
    try{Edit::apply(doc,type,without(cmd,{"stepId"}));}catch(...){return false;}
    if(!validPicture(proof,doc)||Edit::diff(before,doc).isEmpty())return false;
    // Existing captions may never be silently trimmed/repositioned by
    // another picture operation. New captions are independently scoped.
    QJsonArray prior,next;
    for(auto v:before.value("clips").toArray())if(v.toObject().value("track")=="subtitle")prior.append(v);
    for(auto v:doc.value("clips").toArray())if(v.toObject().value("track")=="subtitle")next.append(v);
    if(type=="subtitle")return next.size()==prior.size()+1&&std::all_of(prior.begin(),prior.end(),[&](const QJsonValue&v){return next.contains(v);});
    return prior==next;
}
inline bool plan(const Store&db,const QJsonObject&job,const QJsonArray&commands){
    auto doc=db.get("documents",job.value("projectId").toString());const auto proof=current(db,job,doc),ref=observation(db,job,proof);
    if(proof.isEmpty()||ref.isEmpty()||commands.isEmpty()||commands.size()>40)return false;
    for(auto v:commands)if(!command(proof,ref,job,doc,v.toObject()))return false;
    return true;
}
}
