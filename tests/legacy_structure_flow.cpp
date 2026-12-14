// New synthetic native suite for composition of scope/operation/units.
// No private acceptance prompts or media. Existing registered gates unchanged.
#define main legacy_structure_chat_fixture_main
#include "chat_routing.cpp"
#undef main
#include "legacyscoped.h"
#include "core/edits.h"
#include "ownerroute.h"
#include "typedintent.h"
#include <iostream>
namespace {
void need(bool ok,const QString&s){if(!ok)throw std::runtime_error(s.toStdString());}
bool wait(std::function<bool()>ready,int limit=20000){QElapsedTimer t;t.start();while(!ready()&&t.elapsed()<limit){QCoreApplication::processEvents(QEventLoop::AllEvents,5);QThread::msleep(1);}return ready();}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","awaiting_input"}.contains(j["status"].toString());}
QJsonObject job(Store &db,const QString&pid,const QString&prompt){for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==prompt)return j;}return {};}
QJsonObject row(QJsonObject d,int n){return d["clips"].toArray().at(n).toObject();}
QString digest(const QString&p){QFile f(p);need(f.open(QIODevice::ReadOnly),"source file");return QString::fromLatin1(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex());}
QJsonObject turn(Studio&s,Store&db,const QString&pid,const QString&prompt,Endpoint *endpoint=nullptr,QJsonArray commands={}){
    need(s.send(prompt),"send failed "+prompt);
    if(endpoint){
        need(wait([&]{return endpoint->pending||terminal(job(db,pid,prompt));}),"loopback plan timed out "+prompt);
        need(endpoint->pending!=nullptr,"actual loopback request missing "+prompt+" "+job(db,pid,prompt)["error"].toString());
        endpoint->answer(7,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply",commands.isEmpty()?QStringLiteral("请明确操作参数。"):QStringLiteral("候选方案。")},{"commands",commands}}).toJson(QJsonDocument::Compact)));
    }
    need(wait([&]{return terminal(job(db,pid,prompt));}),"terminal timeout "+prompt);
    const auto j=job(db,pid,prompt);std::cout<<prompt.toStdString()<<" => "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<" "<<j["reply"].toString().toStdString()<<std::endl;return j;
}
QJsonObject proof(Store&db,const QJsonObject&j,const QJsonObject&before,const QJsonObject&after,const QJsonObject&expected){
    const auto steps=j["scopeBoundSteps"].toArray();need(j["status"]=="completed"&&steps.size()==1&&!j.contains("typedIntentKey"),"exclusive exact host route");
    const auto entry=steps.first().toObject(),cmd=entry["command"].toObject();
    const auto pid=j["projectId"].toString(),jid=j["id"].toString(),sid=entry["stepId"].toString();
    const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
    need(cmd==expected&&receipt["beforeHash"]==ScopeEvidence::snapshotHash(before)&&receipt["afterHash"]==ScopeEvidence::snapshotHash(after)&&
        receipt["exactResultHash"]==LegacyScoped::resultHash(before,after,expected)&&
        db.applied(jid+"/"+sid)&&db.applied("delta/"+pid+"/"+jid+"/"+sid)&&db.hasRoundEdits(pid,jid)&&
        after["revision"].toInteger()==before["revision"].toInteger()+1,"actual native exact receipt");
    need(j["analysis"].toArray().isEmpty()&&j["analysisRanges"].toObject().isEmpty(),"exact host geometry decoded unrelated source");
    return receipt;
}
void zero(Store&db,const QJsonObject&j,const QJsonObject&before,bool query=false){
    const auto pid=before["id"].toString();
    need((query?j["status"]=="completed":j["status"]!="completed")&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&
        !db.hasRoundEdits(pid,j["id"].toString()),"incorrect terminal/no write outcome");
    if(j["scopeAtSend"].toObject()["exactLegacyRequired"].toBool())
        need(j["analysis"].toArray().isEmpty()&&j["analysisRanges"].toObject().isEmpty(),"exact refusal read unrelated source");
}
QJsonObject setup(Studio&s,Store&db,const QStringList&paths){
    s.newProject("W5 isolated structure fixture");QVariantList u;for(auto p:paths)u.append(QUrl::fromLocalFile(p));s.importUrls(u);
    const auto id=s.projectId();need(wait([&]{return db.get("documents",id)["clips"].toArray().size()==paths.size();}),"native import missing");
    return db.get("documents",id);
}
QJsonObject trim(QString id,qint64 in,qint64 dur){return {{"type","trim"},{"clipId",id},{"inMs",in},{"durationMs",dur}};}
QJsonObject split(QString id,qint64 at){return {{"type","split"},{"clipId",id},{"atMs",at}};}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const bool on=app.arguments().contains("--on");
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE"})qputenv(flag,on?"1":"0");
    qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","0");qputenv("ANTCUT_TARGET_ENABLE","0");qputenv("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","0");
    try{
        QTemporaryDir area;need(area.isValid(),"scratch");QStringList paths,hashes;
        for(int i=0;i<3;++i){const auto p=area.filePath(QString("fixture-%1.mp4").arg(i));
#ifdef Q_OS_WIN
            const auto encoder="libopenh264";
#else
            const auto encoder="libx264";
#endif
            need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=8").arg(QStringList{"cyan","magenta","yellow"}.at(i)),"-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=8").arg(370+i*100),"-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","8",p})==0,"synthetic MP4");paths.append(p);hashes.append(digest(p));}
        const auto root=area.filePath("state");QDir().mkpath(root);QString pid,second;
        if(on){
            // Exercise independently supported legacy arbitration before
            // observing the separate experimental typed compiler.
            MediaEngine media;Studio s(root,&media);Store db(root);auto before=setup(s,db,paths);pid=before["id"].toString();second=row(before,1)["id"].toString();
            auto j=turn(s,db,pid,"只在第二段视频的原素材时间第3秒处分割，其余片段不动");
            auto after=db.get("documents",pid);proof(db,j,before,after,split(second,11000));
            need(after["clips"].toArray().size()==4&&row(after,2)["inMs"]==3000,"experimental exact split fallback");
            before=after;
            auto query=turn(s,db,pid,"先不要实际修改草稿，告诉我如何把第二段切开");
            need(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&
                !db.hasRoundEdits(pid,query["id"].toString()),"query or explicit hold reached exact write");
            zero(db,turn(s,db,pid,"第二段视频保留前1秒，但第二段视频不动"),before);
            std::cout<<"W5 ON exact legacy arbitration independently passed"<<std::endl;
            // A current genuine typed host proof must remain higher priority.
            // If the pre-existing experimental compiler cannot bind even
            // this simple request, retain the actual limitation as a red
            // test instead of enabling a broad legacy fallback.
            const auto mutePrompt=QStringLiteral("把第2个视频静音");
            const auto preflight=TypedIntent::freeze(mutePrompt,before,"structure-preflight",{},0,{},false);
            std::cout<<"typed preflight state="<<preflight["state"].toString().toStdString()<<" reason="<<preflight["reason"].toString().toStdString()<<std::endl;
            j=turn(s,db,pid,mutePrompt);after=db.get("documents",pid);
            const auto basis=db.get("typedIntentBases",j["typedIntentKey"].toString());
            std::cout<<"typed terminal stage="<<j["stage"].toString().toStdString()<<" reply="<<j["reply"].toString().toStdString()
                <<" basis="<<basis["state"].toString().toStdString()<<" reason="<<basis["reason"].toString().toStdString()<<std::endl;
            need(preflight["state"]=="bound"&&j["status"]=="completed"&&j.contains("typedIntentKey")&&
                row(after,1)["volume"]==0&&row(after,0)==row(before,0),"existing typed bound proof priority");
            std::cout<<"W5 ON separate arbitration passed"<<std::endl;
            return 0;
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);auto before=setup(s,db,paths);pid=before["id"].toString();second=row(before,1)["id"].toString();
            s.setSelectedClipId(row(before,2)["id"].toString());
            auto j=turn(s,db,pid,"仅处理第二段视频：从片头删掉1.25秒，第一段视频保持原样");
            auto after=db.get("documents",pid);const auto r=proof(db,j,before,after,trim(second,1250,6750));
            need(r["version"]==2&&r["targetId"]==second&&j["analysis"].toArray().isEmpty(),"no unrelated source observation");
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"undo");s.redo();need(db.get("documents",pid)["clips"]==after["clips"],"redo");
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
            auto before=db.get("documents",pid);const auto third=row(before,2)["id"].toString();s.perform("volume",{{"clipId",third},{"volume",0.47}});
            before=db.get("documents",pid);need(row(before,2)["volume"]==0.47,"actual unrelated manual edit");
            auto j=turn(s,db,pid,"再缩短750毫秒");
            auto after=db.get("documents",pid);proof(db,j,before,after,trim(second,1250,6000));
            before=after;j=turn(s,db,pid,"把同一段视频剪短到3秒");
            after=db.get("documents",pid);proof(db,j,before,after,trim(second,1250,3000));
            before=after;j=turn(s,db,pid,"仅在第二段视频原素材时间第2秒处切分，其余片段不动");
            after=db.get("documents",pid);auto r=proof(db,j,before,after,split(second,8750));
            need(r["exactResultRows"].toArray().size()==2&&row(after,1)["durationMs"]==750&&row(after,2)["durationMs"]==2250&&
                row(after,2)["inMs"]==2000&&j["scopeReferenceAnchor"].toObject().isEmpty(),"split child conservation");
            before=after;zero(db,turn(s,db,pid,"再保留最后1秒"),before);
            s.setSelectedClipId(third);
            j=turn(s,db,pid,"针对选中的视频，从片段开头起第2秒处分割");
            after=db.get("documents",pid);proof(db,j,before,after,split(third,18000));
            before=after;const auto last=row(before,4)["id"].toString();
            j=turn(s,db,pid,"只把最后一个视频保留尾部一秒半，不重排时间线");
            after=db.get("documents",pid);proof(db,j,before,after,trim(last,6500,1500));
            before=after;
            s.setSelectedClipId(last);
            j=turn(s,db,pid,"从片段开头起第0.5秒切开选中的视频");
            after=db.get("documents",pid);proof(db,j,before,after,split(last,18500));
            need(row(after,4)["durationMs"]==500&&row(after,5)["inMs"]==7000,"location-first exact selected split");
            before=after;const auto first=row(before,0)["id"].toString();
            j=turn(s,db,pid,"第一个视频片头，裁掉三百毫秒，不挪动其他片段");
            after=db.get("documents",pid);proof(db,j,before,after,trim(first,300,7700));
            before=after;
            const QJsonObject realContentJob{{"projectId",pid},{"scope",pid},{"prompt","听一下第一段视频在说什么"},{"sourceStudy",true}};
            need(!metadataOnlyTimelineRequest(realContentJob,before)&&!requiredVideoRanges(realContentJob,before).isEmpty(),
                "exact metadata latch swallowed actual source-read range");
            for(auto q:QStringList{"第一段视频保留开头1秒，第一段视频不要动","第一段视频保留开头1秒，第二段视频剪成2秒",
                "第一段视频保留前2秒，但声音不要动","如果第一段视频保留前2秒","第一段视频在2秒处切开"})zero(db,turn(s,db,pid,q),before);
            zero(db,turn(s,db,pid,"怎么把第一段视频修剪成两秒？先告诉我做法"),before,true);
            Endpoint ep;need(s.saveConnection({{"id","structure-fixture"},{"name","isolated loopback"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),"connection");
            s.setActiveConnectionId("structure-fixture");
            j=turn(s,db,pid,"仅把第一段视频保留前2秒",&ep,QJsonArray{QJsonObject{{"type","trim"},{"clipId","C2"},{"inMs",1250},{"durationMs",200}}});
            zero(db,j,before);
            j=turn(s,db,pid,"第一段视频保留最后2秒",&ep,QJsonArray{});zero(db,j,before);
            // Unsupported focused edit, old effect classifier may have no
            // native mapping; a commandless provider reply cannot be success.
            const auto unsupported=QStringLiteral("把第一段视频做成双重曝光");
            need(EditOutcome::expected(unsupported,true).isEmpty(),"fixture must exercise unknown-effect completion fallback");
            j=turn(s,db,pid,unsupported,&ep,QJsonArray{});zero(db,j,before);
            j=turn(s,db,pid,"如何让第一段视频呈现双重曝光？请说明操作方法",&ep,QJsonArray{});zero(db,j,before,true);
            j=turn(s,db,pid,"只对第一段视频保留前1秒，其他内容保持原样",&ep,QJsonArray{QJsonObject{{"type","trim"},{"clipId","C1"},{"inMs",300},{"durationMs",1000}}});
            after=db.get("documents",pid);proof(db,j,before,after,trim(first,300,1000));
            // Keep the independently proved older two-object, no-edge
            // duration/mute path. A valid single exact action must not
            // monopolize an already safe multi-step legacy contract.
            before=after;
            const auto wrong=QJsonArray{QJsonObject{{"type","trim"},{"clipId","C1"},{"inMs",300},{"durationMs",600}},
                QJsonObject{{"type","volume"},{"clipId","C3"},{"volume",0}}};
            const auto multiPrompt=QStringLiteral("第1个视频裁成0.6秒，第2个视频静音");
            need(!LegacyScoped::requiresExact(multiPrompt)&&ScopeEvidence::legacyAllowances(before,multiPrompt).size()==2,
                "old independent no-edge compound proof suppressed");
            j=turn(s,db,pid,multiPrompt,&ep,wrong);zero(db,j,before);
            j=turn(s,db,pid,"第1个视频剪成0.6秒，第2个视频静音",&ep,QJsonArray{
                QJsonObject{{"type","trim"},{"clipId","C1"},{"inMs",300},{"durationMs",600}},QJsonObject{{"type","volume"},{"clipId","C2"},{"volume",0}}});
            after=db.get("documents",pid);
            const auto steps=j["scopeBoundSteps"].toArray();const auto jid=j["id"].toString();
            need(j["status"]=="completed"&&steps.size()==2&&row(after,0)["inMs"]==300&&row(after,0)["durationMs"]==600&&row(after,1)["volume"]==0,
                "older correctly bound two-object compound regressed");
            auto lastHash=ScopeEvidence::snapshotHash(before);
            for(auto v:steps){const auto sid=v.toObject()["stepId"].toString(),key=jid+"/"+sid;
                const auto r=db.get("scopedWriteReceipts",key);need(r["beforeHash"]==lastHash&&db.applied("delta/"+pid+"/"+key),"compound actual receipt chain");lastHash=r["afterHash"].toString();}
            need(lastHash==ScopeEvidence::snapshotHash(after),"compound actual final receipt");
            for(int i=2;i<after["clips"].toArray().size();++i)need(row(after,i)==row(before,i),"compound changed protected row");
            const auto output=qEnvironmentVariable("ANTCUT_W5_LEGACY_EXPORT");
            if(!output.isEmpty()){s.exportTo(QUrl::fromLocalFile(output));need(wait([&]{return QFileInfo(output).size()>1000&&!s.busy();},30000),"MP4 export");
                need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-xerror","-i",output,"-f","null","-"})==0,"MP4 decode");}
        }
        for(qsizetype i=0;i<paths.size();++i)need(digest(paths[i])==hashes[i],"original bytes changed");
        std::cout<<"W5 OFF structural/native flow passed"<<std::endl;return 0;
    }catch(const std::exception&e){std::cerr<<"legacy_structure_flow: "<<e.what()<<std::endl;return 1;}
}
