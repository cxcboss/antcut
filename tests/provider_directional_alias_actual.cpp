// New alias companion to the untouched original native source/loopback gate. Independent synthetic media,
// persistent store, actual first held provider request, native receipt and
// undo. No real user source or external service. NOT run in this worktree.
#define main original_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "sourcescopecertificate.h"
#include "core/sourceanalysis.h"
#include <QDir>
#include <QFile>
#include <QCryptographicHash>
namespace {
void capture(const QString&p,const QJsonObject&o){QFile f(p);const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Indented);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size(),"actual proof capture");}
QString byteHash(const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"fixture source hash");return QString::fromLatin1(h.result().toHex());}
void actualDirectional(){
    const auto root=qEnvironmentVariable("ANTCUT_DIRECTIONAL_CAPTURE_DIR");
    require(!root.isEmpty()&&QDir().mkpath(root),"explicit private synthetic capture directory required");
    QTemporaryDir tmp(QDir(root).filePath("directional-XXXXXX"));require(tmp.isValid(),"isolated synthetic capture");tmp.setAutoRemove(false);
    const auto red=video(tmp,"PRIVACY_TARGET.mp4","red"),blue=video(tmp,"PRIVACY_PEER.mp4","blue"),green=video(tmp,"PRIVACY_PEER2.mp4","green");
    const auto targetDigest=byteHash(red),peerDigest=byteHash(blue),otherDigest=byteHash(green);
    for(const auto &mode:QStringList{"positive","wrong-target","extra-command","stale","cancel","empty","missing-target"}){
        const auto store=tmp.filePath("store-"+mode);require(QDir().mkpath(store),"private fixture store");
        MediaEngine media;Studio studio(store,&media);Store db(store);Loopback ep;
        require(studio.saveConnection({{"id","direction-provider"},{"name","fixture"},{"kind","api"},{"model","direction-fixture"},
            {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),studio.error());
        studio.newProject("Synthetic direction");const auto pid=studio.projectId();studio.setActiveConnectionId("direction-provider");
        studio.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green)});
        waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();},"actual three placed imports");
        auto initial=db.get("documents",pid);const auto rows=initial.value("clips").toArray();const auto wanted=rows.first().toObject().value("id").toString();
        studio.perform("trim",{{"clipId",wanted},{"inMs",100},{"durationMs",1900}});
        studio.perform("subtitle",{{"text","PRIVACY_PEER_CAPTION"},{"startMs",2300},{"durationMs",500}});
        const auto before=db.get("documents",pid),target=ScopeEvidence::referenceRow(before,wanted);const auto aid=target.value("assetId").toString();
        const auto peerRow=rows.at(1).toObject().value("id").toString();studio.setSelectedClipId(peerRow);
        const QString owner=mode=="missing-target"?"第九段太长了，节奏快一点":"第一段太长了，节奏快一点";
        QTcpSocket *held=nullptr;QString alias,dispatch;
        ep.received=[&](const Capture &cap,QTcpSocket*sock){
            require(held==nullptr&&ep.posts.size()==1,"one actual directional planning POST, no vision API frame/probe");
            const auto context=cap.context;capture(tmp.filePath(mode+"-wire-context.json"),context);
            QFile raw(tmp.filePath(mode+"-wire-http.json"));require(raw.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&raw.write(cap.rawBody)==cap.rawBody.size(),"raw synthetic wire");raw.close();
            require(cap.images.isEmpty()&&!containsPrivate(context)&&context.value("prompt")==owner&&context.value("executionMode")=="plan"&&
                context.value("requiresTimelineEdit")==true,"current finite text-only provider context");
            const auto job=jobFor(db,pid,owner),turn=job.value("turnExecutionContract").toObject(),cert=job.value("sourceScopeCertificate").toObject();
            const auto actualOwner=db.get("chat/"+pid,job.value("messageId").toString());
            require(TurnExecutionContract::directional(turn)&&SourceScope::finiteCurrent(cert,turn,job,actualOwner,before),"current persisted source proof");
            const QJsonArray ranges{QJsonObject{{"startMs",100},{"endMs",2000}}};
            require(cert.value("rowId")==wanted&&cert.value("ranges")==QJsonObject{{aid,ranges}}&&
                job.value("analysisRanges")==cert.value("ranges"),"exact pretrimmed source span, no other source or speech");
            const auto refs=job.value("analysis").toArray();require(refs.size()==1,"one actual persisted analysis record");
            const auto ref=refs.first().toObject(),native=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
            capture(tmp.filePath(mode+"-persisted-proof.json"),QJsonObject{{"job",job},{"owner",actualOwner},{"analysis",native}});
            require(ref.value("contentId")==targetDigest&&SourceScope::directionalRecordCurrent(cert,before,ref,native),"actual local bounded native measurement proof");
            const auto project=context.value("project").toObject();
            const auto clips=project.value("clips").toArray(),assets=project.value("assets").toArray();
            const auto measured=context.value("analysis").toArray();
            require(clips.size()==1&&assets.size()==1&&measured.size()==1,"one current necessary target/source/visual projection");
            alias=clips.first().toObject().value("id").toString();const auto assetAlias=assets.first().toObject().value("id").toString();
            dispatch=context.value("dispatch").toString();
            require(!alias.isEmpty()&&!assetAlias.isEmpty()&&alias!=wanted&&alias!=assetAlias&&assetAlias!=aid&&
                project.value("id")!=pid&&!dispatch.isEmpty()&&clips.first().toObject().value("assetId")==assetAlias&&
                measured.first().toObject().value("assetId")==assetAlias&&measured.first().toObject().value("sourceRanges")==ranges&&
                !measured.first().toObject().value("analysis").toObject().value("audio").isObject(),"closed ephemeral alias relation, exact authorized source interval");
            for(auto native:{pid,aid,wanted,peerRow,job.value("id").toString(),job.value("messageId").toString()})
                require(!cap.rawBody.contains(native.toUtf8()),"native identity escaped private projection");
            require(!cap.rawBody.contains("PRIVACY_PEER")&&!cap.rawBody.contains("PRIVACY_TARGET"),"unrelated source or title leaked");
            held=sock;
        };
        require(studio.send(owner),studio.error());
        waitFor([&]{return held||!ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"held current directional plan or terminal",120000);
        require(ep.error.isEmpty(),ep.error);
        if(mode=="missing-target"){
            require(held==nullptr&&ep.posts.isEmpty()&&db.get("documents",pid)==before&&jobFor(db,pid,owner).value("status")=="awaiting_input","unresolved ordinal honest no observation/write");continue;
        }
        require(held,"actual directional request must not be metadata-only or absent");
        const auto jid=jobFor(db,pid,owner).value("id").toString();QJsonObject expected=before;
        if(mode=="stale"){
            auto clips=expected.value("clips").toArray();auto row=clips.at(1).toObject();row["volume"]=.67;clips.replace(1,row);expected["clips"]=clips;db.saveDocument(expected);
        }
        if(mode=="cancel")studio.cancelJob(jid);
        else{
            QJsonArray commands{QJsonObject{{"type","trim"},{"clipId",mode=="wrong-target"?peerRow:alias},{"inMs",300},{"durationMs",1000}}};
            if(mode=="extra-command")commands.append(QJsonObject{{"type","remove"},{"clipId",peerRow}});
            if(mode=="empty")commands=QJsonArray{};
            Loopback::answer(held,{{"version",1},{"dispatch",dispatch},{"reply","candidate"},{"commands",commands}});
        }
        waitFor([&]{return terminal(jobFor(db,pid,owner));},"directional native terminal");
        const auto done=jobFor(db,pid,owner),after=db.get("documents",pid);capture(tmp.filePath(mode+"-terminal.json"),{{"before",before},{"after",after},{"job",done}});
        require(ep.posts.size()==1,"no generic post-write verification or second broad source request");
        if(mode=="positive"){
            require(done.value("status")=="completed"&&after.value("assets")==before.value("assets")&&
                after.value("revision").toInteger()==before.value("revision").toInteger()+1,"actual one native directional edit");
            const auto newRow=ScopeEvidence::referenceRow(after,wanted);
            require(newRow.value("inMs")==300&&newRow.value("durationMs")==1000&&newRow.value("startMs")==target.value("startMs"),"actual chosen shorter subrange, fixed placement");
            for(auto v:before.value("clips").toArray()){const auto r=v.toObject();if(r.value("id")!=wanted)require(ScopeEvidence::referenceRow(after,r.value("id").toString())==r,"unchanged peer row");}
            const auto steps=done.value("scopeBoundSteps").toArray();require(steps.size()==1,"one independent bounded native step");
            const auto sid=steps.first().toObject().value("stepId").toString();
            const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
            require(!sid.isEmpty()&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&
                db.applied("delta/"+pid+"/"+jid+"/"+sid),"actual atomic receipt");capture(tmp.filePath(mode+"-receipt.json"),receipt);
            const auto output=tmp.filePath("actual-positive.mp4");studio.exportTo(QUrl::fromLocalFile(output));
            waitFor([&]{return QFileInfo(output).size()>0&&!media.exporting();},"real alias edited MP4");
            // Independently decode a visible retained target sample and the original
            // independently protected blue peer at its original timeline position.
            for(const auto&sample:QList<QPair<QString,bool>>{{"0.50",false},{"3.50",true}}){
                const auto image=tmp.filePath("actual-positive-"+sample.first+".png");
                require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-ss",sample.first,"-i",output,"-frames:v","1","-y",image})==0&&colorFraction(QImage(image),sample.second)>.75,"native rendered target/peer color");
            }
            studio.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual undo exact clip rows");
            studio.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"actual redo exact clip rows");
        }else require(done.value("status")==((mode=="cancel")?QStringLiteral("cancelled"):(mode=="empty")?QStringLiteral("awaiting_input"):QStringLiteral("failed"))&&after==expected&&!db.hasRoundEdits(pid,jid),"negative no wrong native write");
    }
    require(byteHash(red)==targetDigest&&byteHash(blue)==peerDigest&&byteHash(green)==otherDigest,"all real synthetic source bytes untouched");
    std::cout<<"directional actual native source and receipt gate passed: "<<tmp.path().toStdString()<<'\n';
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE"})qputenv(k,"0");
    qputenv("ANTCUT_PROVIDER_DIRECTIONAL_ALIAS_ENABLE","1");qputenv("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","1");
    try{actualDirectional();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
