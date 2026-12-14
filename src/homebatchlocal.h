#pragma once
#include "common.h"
#include "core/store.h"
#include "core/edits.h"
#include "core/analysisinput.h"
#include "scopeevidence.h"
#include "typedproposalproof.h"
#include <QSet>
#include <functional>

// Explicit attached-directory, separate native drafts with owner-literal
// narration/captions. This is not a style/model authority or a search route.
namespace HomeDirectoryBatch {
inline QJsonObject intent(const QString &prompt) {
    const auto turn=ClauseCertificate::classify(prompt);
    if(!turn.complete||turn.spans.size()<2||turn.spans.size()>6)return {};
    bool each=false,voice=false,caption=false,output=false,holdOutput=false;
    QString speech; int count=0;
    const auto matches=[](const QString&t,const QString&rx){return QRegularExpression("^(?:"+rx+")$").match(t).hasMatch();};
    for(auto span:turn.spans){
        auto t=ClauseCertificate::text(prompt,span).trimmed();
        t.remove(QRegularExpression(QStringLiteral("^(?:请你|请|帮我|麻烦你|麻烦|这次|现在)\\s*")));
        t.remove(QRegularExpression(QStringLiteral("^(?:然后|同时|并且|并|再)\\s*")));
        using A=ClauseCertificate::Act;
        if(span.act==A::Deferred||span.act==A::QueryNow||span.act==A::GlobalHold)return {};
        static const QRegularExpression batch(QStringLiteral(R"rx(^(?:把|将|给|为)?(?:这个|当前|所附|附件里的|整个|这批|该)?(?:文件夹|目录)(?:里|内|里的|内的|中的)?(?:的)?(?:全部|所有)?([0-9]{1,2}|[一二两三四五六七八九十])?(?:条|个|段)?(?:视频|原片|素材)(?:(?:每条|每个|每段|逐条|逐个|分别|各自|单独)){1,2}(?:剪辑|剪|编辑|处理)$)rx"));
        const auto m=batch.match(t);
        if(m.hasMatch()&&!each){
            each=true;
            const auto n=m.captured(1);
            if(!n.isEmpty()){
                bool ok=false;count=n.toInt(&ok);
                if(!ok)count=n=="两"?2:int(QStringLiteral("一二三四五六七八九十").indexOf(n))+1;
                if(count<1||count>24)return {};
            }
            continue;
        }
        if(matches(t,QStringLiteral(R"((?:给每条(?:视频)?|每条(?:视频)?)?(?:添加|加上|新增|制作|生成)(?:对应|同步)?(?:字幕(?:和|及|与)旁白|旁白(?:和|及|与)字幕|字幕|旁白|配音))"))){
            if(span.act==A::LocalHold)return {};
            const bool c=t.contains("字幕"),v=t.contains("旁白")||t.contains("配音");
            if((c&&caption)||(v&&voice))return {};caption|=c;voice|=v;continue;
        }
        static const QRegularExpression literal(QStringLiteral(R"rx(^(?:每条(?:视频)?(?:的)?)?(?:旁白|配音)(?:说|内容是|文案为|文案是|说的是)\s*(?:「([^」]{1,80})」|“([^”]{1,80})”|"([^"]{1,80})")$)rx"));
        const auto words=literal.match(t);
        if(words.hasMatch()&&speech.isEmpty()){
            speech=words.captured(1);if(speech.isEmpty())speech=words.captured(2);if(speech.isEmpty())speech=words.captured(3);
            if(speech!=speech.trimmed()||speech.contains(QRegularExpression(QStringLiteral(R"([\r\n\x00-\x1f])"))))return {};
            continue;
        }
        if(!output&&!holdOutput&&matches(t,QStringLiteral(R"((?:每条|每个|每段|逐条|逐个|逐一|各自|分别)(?:视频|成片)?(?:单独|分别)?(?:导出|输出成品))"))){
            if(span.act==A::LocalHold)return {};output=true;continue;
        }
        if(!output&&!holdOutput&&matches(t,QStringLiteral(R"((?:不要|不用|不必|暂不|不|先不)导出|(?:只|仅)(?:保存|保留)草稿)"))){holdOutput=true;continue;}
        return {};
    }
    // The user must specify the content. We do not invent script, captions
    // or edit decisions. Separate editing with literal speech is a real
    // draft edit, retaining the source uncut when no cut was specified.
    if(!each||!voice||speech.isEmpty())return {};
    return {{"version",1},{"count",count},{"caption",caption},{"speech",speech},{"export",output}};
}
inline QJsonObject style(){return {{"id","home-local-literal"},{"voicePreset","system"}};}
inline QSet<QString> priorOutputs(const Store&db){
    QSet<QString> out;
    for(auto v:db.list("jobHeads")){const auto p=v.toObject().value("outputPath").toString();if(!p.isEmpty())out.insert(QFileInfo(p).canonicalFilePath());}
    for(auto v:db.list("exports")){const auto p=v.toObject().value("path").toString();if(!p.isEmpty())out.insert(QFileInfo(p).canonicalFilePath());}
    return out;
}
inline QJsonObject descriptors(const Store&db,const QJsonArray&attachments,const QJsonObject&action){
    if(action.isEmpty()||attachments.size()!=1)return {};
    const auto a=attachments.first().toObject();
    const auto role=a.value("role").toString();
    const QFileInfo root(a.value("path").toString());
    if(a.value("kind")!="directory"||!QStringList{"auto","source"}.contains(role)||
       a.value("id").toString().isEmpty()||!root.isDir()||root.isSymLink()||!root.isReadable())return {};
    const auto dir=root.canonicalFilePath();if(dir.isEmpty())return {};
    const auto outputs=priorOutputs(db);
    QJsonObject files;QSet<QString> seen;int entries=0;qint64 bytes=0;bool ok=true;
    std::function<void(QString,int)> visit=[&](QString path,int depth){
        if(depth>8||!ok){ok=false;return;}
        for(const auto& f:QDir(path).entryInfoList(QDir::AllEntries|QDir::NoDotAndDotDot,QDir::Name)){
            if(++entries>4096){ok=false;return;}
            if(f.isSymLink())continue; // never follow any symlink
            if(f.isDir()){
                if(f.fileName()=="剪辑成片"||f.fileName().startsWith('.')||f.isBundle())continue;
                if(!f.isReadable()){ok=false;return;}
                visit(f.canonicalFilePath(),depth+1);if(!ok)return;continue;
            }
            if(pathKind(f.absoluteFilePath())!="video")continue;
            const auto real=f.canonicalFilePath();if(outputs.contains(real))continue;
            if(!f.isFile()||!f.isReadable()||real.isEmpty()||!includesPath(dir,real)||
               seen.contains(real)||f.size()<=0||files.size()>=24||f.size()>2LL*1024*1024*1024-bytes){ok=false;return;}
            const auto stamp=ProposalSourceProof::nativeFileStamp(real),signature=analysisFileSignature(real);
            if(stamp.isEmpty()||signature.isEmpty()){ok=false;return;}
            seen.insert(real);bytes+=f.size();files[real]=QJsonObject{{"path",real},{"signature",signature},{"objectStamp",stamp},{"bytes",f.size()}};
        }
    };
    visit(dir,0);
    if(!ok||files.isEmpty()||(action.value("count").toInt()>0&&files.size()!=action.value("count").toInt()))return {};
    return files;
}
inline QJsonObject atSend(const Store&db,const QJsonObject&owner,const QString&outputDir){
    const auto action=intent(owner.value("text").toString());
    if(action.isEmpty())return {};
    const auto att=owner.value("attachments").toArray();
    // Exact directory grammar with a missing/mixed input is a local
    // clarification, never an opportunity for another manager route.
    const QFileInfo output(outputDir);
    const auto target=outputDir.isEmpty()?QString{}:output.isDir()?output.canonicalFilePath():output.absoluteFilePath();
    return {{"version",1},{"intent",action},{"attachment",att.size()==1?att.first():QJsonValue{}},{"files",descriptors(db,att,action)},
        {"outputDirectory",target},{"style",style()}};
}
inline bool descriptorCurrent(const QJsonObject&d){
    const auto path=d.value("path").toString();const QFileInfo f(path);
    return !path.isEmpty()&&f.isFile()&&!f.isSymLink()&&f.canonicalFilePath()==path&&f.isReadable()&&f.size()==d.value("bytes").toInteger(-1)&&
        analysisFileSignature(path)==d.value("signature").toString()&&
        ProposalSourceProof::nativeFileStamp(path)==d.value("objectStamp").toString();
}
inline bool proofMatches(const QJsonObject&files,const QJsonObject&proof){
    if(files.isEmpty()||files.keys()!=proof.keys())return false;
    for(auto it=files.begin();it!=files.end();++it){
        const auto d=it.value().toObject(),p=proof.value(it.key()).toObject();
        if(!descriptorCurrent(d)||p.value("sha256").toString().size()!=64||p.value("signature")!=d.value("signature")||
           p.value("objectStamp")!=d.value("objectStamp")||p.value("bytes")!=d.value("bytes"))return false;
    }return true;
}
inline QJsonObject sent(const QJsonObject&parent){return parent.value("homeScopeAtSend").toObject().value("localDirectoryBatch").toObject();}
inline bool managerCurrent(const Store&db,const QJsonObject&j){
    const auto b=sent(j),action=b.value("intent").toObject(),files=b.value("files").toObject(),proof=j.value("homeDirectoryProof").toObject();
    return b.value("version")==1&&b.value("style")==style()&&action==intent(j.value("prompt").toString())&&!action.isEmpty()&&
        j.value("attachments").toArray()==QJsonArray{b.value("attachment")}&&files==descriptors(db,j.value("attachments").toArray(),action)&&
        proofMatches(files,proof)&&j.value("sourcePaths").toArray()==QJsonArray::fromStringList(files.keys())&&
        j.value("homeScopeBasis").toObject().value("focus").toArray().isEmpty();
}
inline bool requested(const QJsonObject&j){
    return j.contains("homeDirectoryInput")||j.value("homeChildBasis").toObject().value("operation").toObject().contains("localDirectoryBatch");
}
inline QString outputFolder(const QJsonObject&basis,const QString&path){
    const auto configured=basis.value("outputDirectory").toString();
    return QDir::cleanPath(QFileInfo(configured.isEmpty()?QFileInfo(path).dir().filePath("剪辑成片"):configured).absoluteFilePath());
}
inline QJsonObject childInput(const QJsonObject&parent,const QString&path){
    const auto b=sent(parent),d=b.value("files").toObject().value(path).toObject(),proof=parent.value("homeDirectoryProof").toObject().value(path).toObject();
    if(d.isEmpty()||proof.isEmpty()||!descriptorCurrent(d)||!proofMatches(QJsonObject{{path,d}},QJsonObject{{path,proof}}))return {};
    return {{"descriptor",d},{"proof",proof},{"intent",b.value("intent")},{"outputDirectory",outputFolder(b,path)}};
}
inline bool outputLocationCurrent(const QJsonObject&j){
    const auto path=j.value("homeDirectoryInput").toObject().value("outputDirectory").toString();
    const QFileInfo d(path);
    if(path.isEmpty()||d.isSymLink())return false;
    if(!d.exists())return QFileInfo(d.absolutePath()).canonicalFilePath()==d.absolutePath();
    return d.isDir()&&d.canonicalFilePath()==path;
}
inline bool siblingPending(const Store&db,const QJsonObject&j){
    for(auto v:db.jobsForMessages({j.value("messageId").toString()})){
        const auto head=v.toObject();
        if(head.value("id")!=j.value("id")&&head.value("homeManagerId")==j.value("homeManagerId")&&
           head.value("batchId")==j.value("batchId")&&QStringList{"queued","running","paused"}.contains(head.value("status").toString()))return true;
    }
    return false;
}
inline QString receiptSpace(){return "homeDirectoryWriteReceipts";}
inline QString sourceStep(const QJsonObject&j){return j.value("id").toString()+"/source";}
inline QString speechStep(const QJsonObject&j){return j.value("id").toString()+"/home-directory-speech";}
inline QJsonObject sourceAsset(const QJsonObject&j,const QJsonObject&doc){
    const auto input=j.value("homeDirectoryInput").toObject(),desc=input.value("descriptor").toObject(),proof=input.value("proof").toObject();
    QJsonObject asset;
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();
        if(a.value("path")==desc.value("path")&&a.value("contentId")==proof.value("sha256")&&
           a.value("contentSignature")==desc.value("signature")&&a.value("kind")=="video"){
            if(!asset.isEmpty())return {};asset=a;
        }
    }
    return asset;
}
inline bool basePicture(const QJsonObject&j,const QJsonObject&doc){
    const auto a=sourceAsset(j,doc);
    if(a.isEmpty()||doc.value("id")!=j.value("projectId")||doc.value("assets").toArray().size()!=1||doc.value("clips").toArray().size()!=1)return false;
    const auto row=doc.value("clips").toArray().first().toObject();
    return row.value("track")=="video"&&row.value("assetId")==a.value("id")&&row.value("startMs").toInteger(-1)==0&&
        row.value("inMs").toInteger(-1)==0&&row.value("durationMs")==a.value("durationMs")&&row.value("durationMs").toInteger()>0&&
        row.value("volume").toDouble(1)==1&&!row.value("disabled").toBool()&&!row.value("audioDetached").toBool();
}
inline QJsonObject planned(const QJsonObject&j,const QJsonObject&doc){
    if(!basePicture(j,doc))return {};
    const auto a=j.value("homeDirectoryInput").toObject().value("intent").toObject();
    return {{"type","narrate"},{"stepId","home-directory-speech"},{"text",a.value("speech")},
        {"caption",a.value("caption")},{"startMs",0},{"durationMs",sourceAsset(j,doc).value("durationMs")}};
}
inline bool validSpeechResult(const QJsonObject&j,const QJsonObject&before,const QJsonObject&after);
inline bool receiptCurrent(const Store&db,const QJsonObject&j,const QJsonObject&doc,const QString&step){
    const auto pid=j.value("projectId").toString();
    const bool speech=step==speechStep(j);
    const int count=speech?2:1;
    if(!speech&&step!=sourceStep(j))return false;
    const auto history=db.history(pid,count,false),entries=db.undoEntries(pid,false,true);
    if(history.size()!=count||entries.size()!=count||!db.hasActiveAIRoundEdits(pid,j.value("id").toString(),count))return false;
    auto actual=doc;
    auto revision=doc.value("revision").toInteger(-1);
    for(int i=0;i<count;++i){
        const auto at=i==0&&speech?speechStep(j):sourceStep(j);
        const auto r=db.get(receiptSpace(),at),h=history.at(i).toObject(),entry=entries.at(i).toObject();
        if(r.value("version")!=1||r.value("jobId")!=j.value("id")||r.value("projectId")!=pid||r.value("step")!=at||
           r.value("input")!=j.value("homeDirectoryInput")||r.value("afterRevision").toInteger(-2)!=revision||
           r.value("afterHash")!=ScopeEvidence::semanticHash(actual)||!db.applied(at)||!db.applied("delta/"+pid+"/"+at)||
           r.value("seq")!=h.value("seq")||h.value("seq")!=entry.value("seq")||h.value("actor")!="AI"||
           h.value("roundId")!=j.value("id")||h.value("undone").toBool()||
           r.value("patchHash")!=ScopeEvidence::snapshotHash(QJsonObject{{"patch",entry.value("patch")}}))return false;
        auto previous=actual;
        if(Edit::replay(previous,entry.value("patch").toArray(),true)!=0||
           r.value("beforeHash")!=ScopeEvidence::semanticHash(previous)||
           (i==0&&speech?!validSpeechResult(j,previous,actual):!basePicture(j,actual)))return false;
        auto roundtrip=previous;
        if(Edit::replay(roundtrip,entry.value("patch").toArray(),false)!=0||
           ScopeEvidence::semanticHash(roundtrip)!=ScopeEvidence::semanticHash(actual))return false;
        actual=previous;--revision;
    }
    return revision==j.value("homeChildBasis").toObject().value("initialRevision").toInteger(-2)&&
        actual.value("assets").toArray().isEmpty()&&actual.value("clips").toArray().isEmpty();
}
inline bool validSpeechResult(const QJsonObject&j,const QJsonObject&before,const QJsonObject&after){
    if(!basePicture(j,before))return false;
    const auto input=j.value("homeDirectoryInput").toObject(),action=input.value("intent").toObject();
    const auto caption=action.value("caption").toBool();
    const auto clips=after.value("clips").toArray(),assets=after.value("assets").toArray();
    if(clips.size()!=(caption?3:2)||assets.size()!=2||!assets.contains(before.value("assets").toArray().first())||
       !clips.contains(before.value("clips").toArray().first()))return false;
    QJsonObject voice,sub,generated;
    for(auto v:assets)if(v!=before.value("assets").toArray().first())generated=v.toObject();
    for(auto v:clips){const auto c=v.toObject();if(c.value("track")=="voice")voice=c;else if(c.value("track")=="subtitle")sub=c;}
    const auto start=voice.value("startMs").toInteger(-1),dur=voice.value("durationMs").toInteger(-1);
    if(voice.isEmpty()||generated.value("kind")!="audio"||generated.value("id")!=voice.value("assetId")||start!=0||dur<=0||
       dur>sourceAsset(j,before).value("durationMs").toInteger()||dur!=generated.value("durationMs").toInteger()||
       voice.value("pairId").toString().isEmpty()||generated.value("name")!=action.value("speech").toString().left(32)||
       generated.value("contentId").toString().size()!=64||
       generated.value("contentSignature")!=analysisFileSignature(generated.value("path").toString())||
       generated.value("homeVoiceObjectStamp")!=ProposalSourceProof::nativeFileStamp(generated.value("path").toString()))return false;
    if(caption&&(sub.value("pairId")!=voice.value("pairId")||sub.value("text")!=action.value("speech")||
       sub.value("startMs")!=voice.value("startMs")||sub.value("durationMs")!=voice.value("durationMs")))return false;
    // Apart from the two exact additions, the native document is identical.
    return ScopeEvidence::semanticHash(without(before,{"assets","clips"}))==ScopeEvidence::semanticHash(without(after,{"assets","clips"}));
}
}
