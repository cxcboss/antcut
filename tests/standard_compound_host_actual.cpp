// Installed Standard, no feature env. Genuine Studio/native Store/AV export.
// Independent synthetic assets and owner utterances; old experiments untouched.
#define ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "provider_opaque_finite_actual.cpp"
#undef ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "legacycompoundcommit.h"
#include <QProcessEnvironment>
#include <cmath>

namespace {
QString digest(const QString&path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"synthetic source");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source bytes");
    return QString::fromLatin1(h.result().toHex());
}
QByteArray decode(const QString&path,QStringList args){
    QProcess p;QStringList cmd{"-nostdin","-v","error","-i",path};cmd.append(args);p.start("ffmpeg",cmd);
    require(p.waitForFinished(30000)&&p.exitCode()==0,"genuine decode");return p.readAllStandardOutput();
}
double rms(const QByteArray&pcm,int ms){
    constexpr int n=800,rate=16000;const int start=ms*rate/1000;
    require(pcm.size()>=(start+n)*2,"actual sample window");
    double e=0;for(int i=start;i<start+n;++i){
        const int a=uchar(pcm[i*2])|(int(uchar(pcm[i*2+1]))<<8);
        const auto v=(a>=32768?a-65536:a)/32768.;e+=v*v;
    }return std::sqrt(e/n);
}
QJsonObject byPrompt(Store&db,const QString&prompt,const QSet<QString>&old={}){
    QJsonObject found;
    for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(j.value("prompt")==prompt&&!old.contains(j.value("id").toString())){
            require(found.isEmpty(),"one new job");found=j;
        }
    }return found;
}
void capture(const QString&label,const QJsonObject&before,const QJsonObject&after,const QJsonObject&job,const QJsonObject&receipt,int posts){
    qInfo().noquote()<<"STANDARD_COMPOUND_ACTUAL_CAPTURE"<<QString::fromUtf8(QJsonDocument(QJsonObject{
        {"label",label},{"before",before},{"after",after},{"job",job},{"receipt",receipt},{"posts",posts}}).toJson(QJsonDocument::Compact));
}
void actualStandard(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated synthetic fixture");tmp.setAutoRemove(false);
    qInfo().noquote()<<"STANDARD_COMPOUND_SYNTHETIC_ROOT"<<tmp.path();
    const QStringList paths{source(tmp,"amber-blue.mp4","blue",617),source(tmp,"brick-red.mp4","red",877),source(tmp,"fern-green.mp4","green",1171)};
    QStringList hashes;for(const auto&p:paths)hashes<<digest(p);
    const auto root=tmp.filePath("state");
    Endpoint endpoint;QString pid,peer,coldId,postCancelId;
    QJsonObject peerBefore,final;
    {
        MediaEngine media;Studio s(root,&media);Store db(root);
        require(s.saveConnection({{"id","installed-compound-api"},{"name","synthetic loopback"},{"kind","api"},{"model","model-alpha"},
            {"vision",false},{"visionAuto",false},{"endpoint",endpoint.url().section('?',0,0)}}),s.error());
        s.newProject("海湾独立稿");peer=s.projectId();s.setActiveConnectionId("local");
        s.importUrls({QUrl::fromLocalFile(paths[2])});
        waitFor([&]{return s.timelineClips().size()==1&&!s.busy();});peerBefore=db.get("documents",peer);
        s.newProject("山石独立稿");pid=s.projectId();s.importUrls({QUrl::fromLocalFile(paths[0]),QUrl::fromLocalFile(paths[1]),QUrl::fromLocalFile(paths[2])});
        waitFor([&]{return s.timelineClips().size()==3&&!s.busy();});
        s.perform("subtitle",{{"text","manual protected"}, {"startMs",1100},{"durationMs",450}});
        auto before=db.get("documents",pid);
        QList<QJsonObject> videos;QJsonObject cap;
        for(auto v:before.value("clips").toArray()){
            const auto c=v.toObject();if(c.value("track")=="video")videos<<c;else if(c.value("track")=="subtitle")cap=c;
        }
        require(videos.size()==3&&!cap.isEmpty(),"actual separate video and manual caption");
        const auto id0=videos[0].value("id").toString(),id1=videos[1].value("id").toString(),id2=videos[2].value("id").toString();
        // A real manual edit before authorization; its exact effect must persist.
        s.perform("volume",{{"clipId",id2},{"volume",.75}});
        before=db.get("documents",pid);const auto peerRow=ScopeEvidence::referenceRow(before,id2);
        require(peerRow.value("volume")==.75,"real manual gain edit");
        const auto baseline=tmp.filePath("baseline.mp4");s.exportTo(QUrl::fromLocalFile(baseline));
        waitFor([&]{return QFileInfo(baseline).size()>0&&!media.exporting();});
        s.setActiveConnectionId("installed-compound-api");
        const auto send=[&](const QString&text,bool waitTerminal=true){
            QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject().value("id").toString());
            require(s.send(text),s.error());const auto job=byPrompt(db,text,old);
            require(!job.isEmpty(),"actual synchronous owner claim/terminal");
            const auto jid=job.value("id").toString();
            if(waitTerminal)waitFor([&]{return done(db.get("jobs",jid))||endpoint.pending;});
            return db.get("jobs",jid);
        };
        const auto zero=[&](const QString&label,const QJsonObject&j,const QJsonObject&expected){
            const auto jid=j.value("id").toString();
            const auto actual=db.get("documents",pid),receipt=db.get(LegacyCompoundCommit::receiptSpace,jid);
            capture(label,expected,actual,j,receipt,endpoint.models.size());
            require(done(j)&&j.value("status")!="completed"&&receipt.isEmpty()&&!db.applied(LegacyCompoundCommit::appliedKey(jid))&&
                !db.hasRoundEdits(pid,jid)&&ScopeEvidence::snapshotHash(actual)==ScopeEvidence::snapshotHash(expected)&&
                ScopeEvidence::snapshotHash(db.get("documents",peer))==ScopeEvidence::snapshotHash(peerBefore)&&
                endpoint.models.isEmpty()&&endpoint.lastRaw.isEmpty()&&!endpoint.pending,"negative zero native write/POST/peer");
        };
        const QString owner="第一段视频剪掉末尾0.5秒，第二段视频音量调到50%，其余内容保持原样";
        require(LegacyCompound::standardAttempt(owner)&&LegacyCompound::standardSpeech(owner),"independent fully parsed conjunction");
        auto j=send(owner);const auto jid=j.value("id").toString();
        const auto mark=j.value(LegacyCompoundCommit::standardKey).toObject();
        final=db.get("documents",pid);const auto receipt=db.get(LegacyCompoundCommit::receiptSpace,jid);
        capture("positive",before,final,j,receipt,endpoint.models.size());
        require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&j.value("authorityMode")=="standard_local_exact_compound"&&
            !mark.isEmpty()&&db.get("chat/"+pid,j.value("messageId").toString()).value(LegacyCompoundCommit::standardKey)==mark&&
            receipt.value("standardClaimHash")==ScopeEvidence::snapshotHash(mark)&&
            receipt.value("authorityHash")==ScopeEvidence::snapshotHash(j.value(LegacyCompoundCommit::grantKey).toObject())&&
            receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(final)&&
            receipt.value("sourceGuardHash").toString().size()==64&&receipt.value("stepCount")==2&&
            final.value("revision").toInteger()==before.value("revision").toInteger()+1&&db.hasSingleActiveAIRoundEdit(pid,jid)&&
            db.applied(LegacyCompoundCommit::appliedKey(jid))&&endpoint.models.isEmpty()&&endpoint.lastRaw.isEmpty()&&
            j.value("commands").toArray().isEmpty()&&j.value("analysis").toArray().isEmpty(),"one Standard atomic round zero POST");
        const auto r0=ScopeEvidence::referenceRow(final,id0),r1=ScopeEvidence::referenceRow(final,id1);
        require(r0.value("durationMs")==2500&&r0.value("inMs")==0&&r0.value("startMs")==0&&r1.value("volume")==.5&&
            r1.value("durationMs")==3000&&r1.value("startMs")==3000&&ScopeEvidence::referenceRow(final,id2)==peerRow&&
            ScopeEvidence::referenceRow(final,cap.value("id").toString())==cap&&final.value("assets")==before.value("assets"),
            "trim fixed start, gain only, caption and non-target exact");
        const auto output=tmp.filePath("compound.mp4");s.exportTo(QUrl::fromLocalFile(output));
        waitFor([&]{return QFileInfo(output).size()>0&&!media.exporting();});
        const auto pixels=decode(output,{"-frames:v","225","-vf","scale=160:90","-f","rawvideo","-pix_fmt","rgb24","-"});
        constexpr int frameSize=160*90*3;require(pixels.size()==225*frameSize,"native9s frame clock");
        const auto sample=[&](int frame,int channel){return uchar(pixels[frame*frameSize+(45*160+80)*3+channel]);};
        for(auto pair:{std::pair<int,int>{25,2},{100,0},{180,1}}){
            const int f=pair.first,c=pair.second;require(sample(f,c)>70&&sample(f,c)>2*sample(f,(c+1)%3)&&sample(f,c)>2*sample(f,(c+2)%3),"native source order");
        }
        for(int c=0;c<3;++c)require(sample(69,c)<30,"actual gap preserved, not ripple");
        const auto a=decode(baseline,{"-vn","-ar","16000","-ac","1","-f","s16le","-"}),
            b=decode(output,{"-vn","-ar","16000","-ac","1","-f","s16le","-"});
        for(int ms:{500,3500,6500}){
            const auto x=rms(a,ms),y=rms(b,ms),want=ms==3500?.5:1.;
            require(x>.01&&std::abs(y/x-want)<.09,"actual separate native audio gain ratio");
        }
        require(rms(b,2750)<.006,"actual trim gap silent");
        s.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"one undo restores both rows/manual peer");
        s.redo();require(db.get("documents",pid).value("clips")==final.value("clips"),"one redo restores both rows");
        auto stable=db.get("documents",pid);
        for(const auto&bad:QStringList{
            "第一段视频剪掉末尾0.2秒，第一段视频音量调到40%",
            "第一段视频剪掉末尾0.2秒，第九段视频音量调到40%",
            "第一段视频剪掉末尾0.2秒，第二段视频音量调到40%，第二段视频保持原样",
            "第一段视频剪掉末尾0.2秒，第二段视频音量调到40%，暂时不要修改草稿",
            "第一段视频剪掉末尾0.2秒，第二段视频音量调到40%，等我确认后再修改",
            "第一段视频剪掉末尾0.2秒，第二段视频音量调到40%，「第三段剪短」",
            "第一段视频剪掉末尾0.2秒，第二段视频音量调到40%，自动收拢间隙",
            "第一段视频剪掉末尾0.2秒，第二段视频音量调到40%，导出视频"}){
            require(LegacyCompound::standardAttempt(bad),"claimed compound cannot fall back");zero("deny",send(bad),stable);
        }
        zero("foreign-project",send("切换到《海湾独立稿》，第一段视频剪掉末尾0.2秒，第二段视频音量调到40%"),stable);
        require(s.projectId()==pid,"claimed foreign compound never switched active project");
        j=send("第一段视频剪掉末尾0.19秒，第二段视频音量调到39%",false);
        const auto forgedId=j.value("id").toString();
        require(j.contains(LegacyCompoundCommit::standardKey),"real claim before marker drift");
        auto forgedMark=j.value(LegacyCompoundCommit::standardKey).toObject();forgedMark["ownerHash"]="forged";
        j[LegacyCompoundCommit::standardKey]=forgedMark;db.put("jobs",forgedId,j);
        waitFor([&]{return done(db.get("jobs",forgedId))||endpoint.pending;});
        zero("owner-job-marker-mismatch",db.get("jobs",forgedId),stable);
        j=send("第一段视频剪掉末尾0.21秒，第二段视频音量调到38%",false);
        const auto pairedId=j.value("id").toString(),pairedTurn=j.value("messageId").toString();
        auto ownerCopy=db.get("chat/"+pid,pairedTurn);
        // An internally consistent but different pair of durable owner/job
        // records is not the process-admitted utterance. Reconstruct exact
        // alternate cert/marker in this synthetic DB fault injection.
        const QString alternate="第一段视频剪掉末尾0.23秒，第二段视频音量调到36%";
        const auto altCert=LegacyCompound::compile(stable,alternate,pairedTurn);
        require(!altCert.isEmpty(),"independent alternate exact cert");
        ownerCopy["text"]=alternate;
        auto altRoute=ownerCopy.value("ownerProjectRoute").toObject();
        altRoute["rawHash"]=ProjectRoute::hash(alternate);altRoute["effectiveHash"]=ProjectRoute::hash(alternate);
        ownerCopy["ownerProjectRoute"]=altRoute;ownerCopy[LegacyCompoundCommit::grantKey]=altCert;
        const auto alternateMarker=LegacyCompoundCommit::standardMarker(ownerCopy,altCert,pairedId);
        require(!alternateMarker.isEmpty(),"internally consistent alternate marker");
        ownerCopy[LegacyCompoundCommit::standardKey]=alternateMarker;
        j["prompt"]=alternate;j["ownerProjectRoute"]=altRoute;j[LegacyCompoundCommit::grantKey]=altCert;j[LegacyCompoundCommit::standardKey]=alternateMarker;
        db.transaction([&]{db.put("chat/"+pid,pairedTurn,ownerCopy);db.put("jobs",pairedId,j);});
        waitFor([&]{return done(db.get("jobs",pairedId))||endpoint.pending;});
        zero("paired-marker-rewrite",db.get("jobs",pairedId),stable);
        const auto cancelOwner=QStringLiteral("第一段视频剪掉末尾0.15秒，第二段视频音量调到45%");
        j=send(cancelOwner,false);const auto cid=j.value("id").toString();
        require(j.contains(LegacyCompoundCommit::standardKey),"real owner lease before scheduled pump");
        s.cancelJob(cid);waitFor([&]{return done(db.get("jobs",cid));});zero("cancel-before",db.get("jobs",cid),stable);
        // Attack the same revision with a deterministic fixture-owned native Store write;
        // retain the injected peer value, never overwrite it with the old planned snapshot.
        j=send("第一段视频剪掉末尾0.18秒，第二段视频音量调到42%",false);const auto stale=j.value("id").toString();
        auto drift=stable;auto rows=drift.value("clips").toArray();
        for(qsizetype i=0;i<rows.size();++i){auto row=rows.at(i).toObject();if(row.value("id")==id2){row["volume"]=.63;rows.replace(i,row);}}
        drift["clips"]=rows;db.saveDocument(drift);
        waitFor([&]{return done(db.get("jobs",stale))||endpoint.pending;});zero("same-revision-peer-drift",db.get("jobs",stale),drift);
        stable=db.get("documents",pid);
        // Reopen current project to restore the actual externally changed native document.
        s.goHome();s.openProject(pid);s.setActiveConnectionId("installed-compound-api");
        stable=db.get("documents",pid);
        // Reentrant cancellation at actual refresh after the atomic receipt.
        j=send("第一段视频剪掉末尾0.17秒，第二段视频音量调到43%",false);postCancelId=j.value("id").toString();
        bool afterReceipt=false;
        const auto con=QObject::connect(&s,&Studio::projectChanged,&s,[&]{
            if(afterReceipt||db.get("jobs",postCancelId).value("stage")!="compound_native_committed")return;
            afterReceipt=true;s.cancelJob(postCancelId);
        });
        waitFor([&]{return done(db.get("jobs",postCancelId))||endpoint.pending;});QObject::disconnect(con);
        final=db.get("documents",pid);j=db.get("jobs",postCancelId);
        const auto lateReceipt=db.get(LegacyCompoundCommit::receiptSpace,postCancelId);
        capture("cancel-after-receipt",stable,final,j,lateReceipt,endpoint.models.size());
        require(afterReceipt&&j.value("status")=="cancelled"&&j.value("outcomePartial")==true&&j.value("outcomeNotVerified")==true&&
            db.hasSingleActiveAIRoundEdit(pid,postCancelId)&&db.applied(LegacyCompoundCommit::appliedKey(postCancelId))&&
            lateReceipt.value("afterHash")==ScopeEvidence::snapshotHash(final)&&endpoint.models.isEmpty(),"cancel after actual commit reports preserved receipt");
        j=send("第一段视频剪掉末尾0.12秒，第二段视频音量调到41%",false);coldId=j.value("id").toString();
        require(j.contains(LegacyCompoundCommit::standardKey)&&!db.hasRoundEdits(pid,coldId),"persisted owner before cold destruction");
    }
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
        waitFor([&]{return done(db.get("jobs",coldId));});
        const auto j=db.get("jobs",coldId),actual=db.get("documents",pid);
        capture("cold-no-replay",final,actual,j,db.get(LegacyCompoundCommit::receiptSpace,coldId),endpoint.models.size());
        require(j.value("status")=="failed"&&j.value("outcomePartial")==false&&
            ScopeEvidence::snapshotHash(actual)==ScopeEvidence::snapshotHash(final)&&!db.hasRoundEdits(pid,coldId)&&
            !db.applied(LegacyCompoundCommit::appliedKey(coldId))&&endpoint.models.isEmpty(),"cold no replay");
        s.retryJob(coldId);require(db.get("jobs",coldId)==j,"expired Standard UI retry cannot recreate proof");
        require(ScopeEvidence::snapshotHash(db.get("documents",peer))==ScopeEvidence::snapshotHash(peerBefore),"cross-project exact");
        s.goHome();s.newProject("源文件失效隔离稿");const auto movedProject=s.projectId();s.setActiveConnectionId("local");
        const auto first=tmp.filePath("source-drift.mp4");require(QFile::copy(paths[0],first),"owned isolated source copy");
        s.importUrls({QUrl::fromLocalFile(first),QUrl::fromLocalFile(paths[1])});
        waitFor([&]{return s.timelineClips().size()==2&&!s.busy();});s.setActiveConnectionId("installed-compound-api");
        const auto original=db.get("documents",movedProject);
        const QString owner="第一段视频剪掉末尾0.4秒，第二段视频音量调到37%";
        require(s.send(owner),s.error());auto movedJob=byPrompt(db,owner);const auto movedId=movedJob.value("id").toString();
        require(movedJob.contains(LegacyCompoundCommit::standardKey),"source drift real owner lease");
        const auto relocated=tmp.filePath("source-drift-relocated.mp4");require(QFile::rename(first,relocated),"owned source moved");
        waitFor([&]{return done(db.get("jobs",movedId))||endpoint.pending;});
        movedJob=db.get("jobs",movedId);
        capture("source-moved",original,db.get("documents",movedProject),movedJob,db.get(LegacyCompoundCommit::receiptSpace,movedId),endpoint.models.size());
        require(movedJob.value("status")!="completed"&&!db.hasRoundEdits(movedProject,movedId)&&
            !db.applied(LegacyCompoundCommit::appliedKey(movedId))&&ScopeEvidence::snapshotHash(db.get("documents",movedProject))==ScopeEvidence::snapshotHash(original)&&
            endpoint.models.isEmpty()&&digest(relocated)==hashes[0],"source drift rejected with original doc and bytes");

    }
    for(qsizetype i=0;i<paths.size();++i)require(digest(paths[i])==hashes[i],"original source SHA unchanged");
    qInfo()<<"STANDARD_COMPOUND_ACTUAL_COMPLETE"<<tmp.path();
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        for(const auto&key:QProcessEnvironment::systemEnvironment().keys())if(key.startsWith("ANTCUT_"))require(false,"inherited AntCut control: "+key);
        require(LegacyCompound::standardAvailable()&&!LegacyCompound::enabled()&&!OccurrenceOwner::enabled(),"installed Standard independent of experiments");
        actualStandard();return 0;
    }catch(const std::exception&e){qCritical()<<e.what();return 1;}
}
