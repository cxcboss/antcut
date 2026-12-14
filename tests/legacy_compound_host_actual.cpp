// Independently authored user-level compound current exact actions,
// actual synthetic source files, no remote planner, native real output.
#define ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "provider_opaque_finite_actual.cpp"
#undef ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "legacycompoundcommit.h"
#include <cmath>
#include "native_acceptance_capture.h"
namespace {
QString hashFile(const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"actual source open");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"actual source digest");return QString::fromLatin1(h.result().toHex());}
QByteArray decode(const QString&path,QStringList args){
    QProcess p;QStringList cmd{"-nostdin","-v","error","-i",path};cmd.append(args);p.start("ffmpeg",cmd);
    require(p.waitForFinished(30000)&&p.exitCode()==0,"actual decoded output");return p.readAllStandardOutput();
}
double rms(const QByteArray&pcm,int ms){
    constexpr int n=800,rate=16000;const int start=ms*rate/1000;require(pcm.size()>=(start+n)*2,"actual complete sample window");
    double e=0;for(int i=start;i<start+n;++i){
        const int a=uchar(pcm[i*2])|(int(uchar(pcm[i*2+1]))<<8);const double s=(a>=32768?a-65536:a)/32768.;e+=s*s;
    }return std::sqrt(e/n);
}
void compound(){
    qputenv("ANTCUT_LEGACY_COMPOUND_ENABLE","1");qputenv("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","1");
    QTemporaryDir tmp;require(tmp.isValid(),"owned source fixture");
    const auto capture=NativeAcceptanceCapture::folder("compound-owned-synthetic");
    const QStringList paths{source(tmp,"blue.mp4","blue",611),source(tmp,"red.mp4","red",853),source(tmp,"green.mp4","green",1193)};
    QStringList hashes;for(const auto&p:paths)hashes.append(hashFile(p));
    const auto root=tmp.filePath("state");QString pid,coldPending;QJsonObject final;
    Endpoint ep;
    {
        MediaEngine media;Studio studio(root,&media);Store db(root);
        require(studio.saveConnection({{"id","compound-api"},{"name","synthetic loopback"},{"kind","api"},{"model","model-alpha"},
            {"vision",false},{"endpoint",ep.url()}}),studio.error());
        studio.newProject("Independent compound");pid=studio.projectId();studio.setActiveConnectionId("local");
        studio.importUrls({QUrl::fromLocalFile(paths[0]),QUrl::fromLocalFile(paths[1]),QUrl::fromLocalFile(paths[2])});
        waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();});
        studio.perform("subtitle",{{"text","untouched peer caption"},{"startMs",1200},{"durationMs",500}});
        const auto before=db.get("documents",pid);const auto rows=before.value("clips").toArray();
        QList<QJsonObject> videos;QJsonObject caption;
        for(auto v:rows){const auto row=v.toObject();if(row.value("track")=="video")videos.append(row);else if(row.value("track")=="subtitle")caption=row;}
        require(videos.size()==3&&!caption.isEmpty(),"actual editable video and caption");
        studio.setActiveConnectionId("compound-api");
        const auto send=[&](const QString&owner){
            QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject().value("id").toString());
            require(studio.send(owner),studio.error());QString jid;
            waitFor([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("prompt")==owner&&!old.contains(j.value("id").toString()))jid=j.value("id").toString();}return !jid.isEmpty();});
            waitFor([&]{return done(db.get("jobs",jid))||ep.pending;});require(!ep.pending,"compound owner never needs raw remote identity");return db.get("jobs",jid);
        };
        const QString owner="第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒，其余内容保持原样";
        auto j=send(owner);const auto jid=j.value("id").toString();
        final=db.get("documents",pid);const auto receipt=db.get(LegacyCompoundCommit::receiptSpace,jid);
        require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&j.value("authorityMode")=="local_exact_compound"&&
            j.value("localExactCompoundSteps")==2&&db.hasSingleActiveAIRoundEdit(pid,jid)&&
            db.applied(LegacyCompoundCommit::appliedKey(jid))&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&
            receipt.value("afterHash")==ScopeEvidence::snapshotHash(final)&&receipt.value("stepCount")==2&&
            final.value("revision").toInteger()==before.value("revision").toInteger()+1&&ep.models.isEmpty(),"actual one atomic native owner round");
        const auto r0=ScopeEvidence::referenceRow(final,videos[0].value("id").toString()),r1=ScopeEvidence::referenceRow(final,videos[1].value("id").toString());
        require(r0.value("inMs")==0&&r0.value("durationMs")==2750&&r0.value("startMs")==0&&
            r1.value("inMs")==500&&r1.value("durationMs")==2500&&r1.value("startMs")==3000&&
            ScopeEvidence::referenceRow(final,videos[2].value("id").toString())==videos[2]&&
            ScopeEvidence::referenceRow(final,caption.value("id").toString())==caption&&final.value("assets")==before.value("assets"),"exact fixed-placement target and protected peers");
        const auto mp4=tmp.filePath("compound.mp4");studio.exportTo(QUrl::fromLocalFile(mp4));
        waitFor([&]{return QFileInfo(mp4).size()>0&&!media.exporting();});
        QProcess probe;probe.start("ffprobe",{"-v","error","-show_entries","format=duration:stream=width,height,avg_frame_rate","-of","json",mp4});
        require(probe.waitForFinished(30000)&&probe.exitCode()==0,"actual exported clock and geometry");
        const auto profile=QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
        require(std::abs(profile.value("format").toObject().value("duration").toString().toDouble()-9.)<.05,"actual fixed-placement film duration");
        const auto pixels=decode(mp4,{"-frames:v","225","-vf","scale=160:90","-f","rawvideo","-pix_fmt","rgb24","-"});constexpr int frameSize=160*90*3;
        require(pixels.size()==225*frameSize,"actual full nine-second frame count");
        const auto sample=[&](int frame,int channel){return uchar(pixels[frame*frameSize+(45*160+80)*3+channel]);};
        for(auto pair:{std::pair<int,int>{25,2},{100,0},{180,1}}){
            const auto f=pair.first,c=pair.second;require(sample(f,c)>70&&sample(f,c)>2*sample(f,(c+1)%3)&&sample(f,c)>2*sample(f,(c+2)%3),"actual decoded protected source order");
        }
        for(int f:{72,143})for(int c=0;c<3;++c)require(sample(f,c)<30,"actual fixed-position gap, not ripple");
        const auto pcm=decode(mp4,{"-vn","-ar","16000","-ac","1","-f","s16le","-"});
        require(rms(pcm,500)>.01&&rms(pcm,3500)>.01&&rms(pcm,6500)>.01&&rms(pcm,2800)<.006&&rms(pcm,5650)<.006,
            "actual source-aligned audio and two deliberate gaps");
        NativeAcceptanceCapture::files(capture,{{paths[0],"blue-original.mp4"},{paths[1],"red-original.mp4"},{paths[2],"green-original.mp4"},{mp4,"draft-export.mp4"}});
        NativeAcceptanceCapture::json(capture,"native-round.json",{{"before",before},{"after",final},{"job",j},{"receipt",receipt}});
        studio.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"one actual native undo restores both targets");
        studio.redo();require(db.get("documents",pid).value("clips")==final.value("clips"),"one actual native redo restores both targets");
        const auto stable=db.get("documents",pid);
        NativeAcceptanceCapture::json(capture,"redo.json",stable);
        // Explicit mutually conflicting target protection cannot be
        // converted into a partial positive or generalized raw plan.
        const QString bad="第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒，第二段视频保持原样";
        const auto no=send(bad);require(no.value("status")!="completed"&&!db.hasRoundEdits(pid,no.value("id").toString())&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(stable)&&ep.models.isEmpty(),"conflicting compound zero write and zero POST");
        final=db.get("documents",pid);
        const QString cancelOwner="第一段视频剪掉末尾0.2秒，第二段视频开头剪掉0.2秒，其余内容保持原样";
        require(studio.send(cancelOwner),studio.error());QString cancelled;
        for(auto v:db.list("jobs")){const auto q=v.toObject();if(q.value("prompt")==cancelOwner)cancelled=q.value("id").toString();}
        require(!cancelled.isEmpty()&&db.get("jobs",cancelled).contains(LegacyCompoundCommit::grantKey),"accepted current compound before scheduled pump");
        studio.cancelJob(cancelled);
        waitFor([&]{return done(db.get("jobs",cancelled));});
        require(!db.hasRoundEdits(pid,cancelled)&&!db.applied(LegacyCompoundCommit::appliedKey(cancelled))&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(final),"actual cancellation zero write");
        // Persist a current compound job but do NOT run the scheduled
        // event-loop pump. A new Studio process-local map has no lease.
        const QString coldOwner="第一段视频剪掉末尾0.3秒，第二段视频开头剪掉0.3秒，其余内容保持原样";
        require(studio.send(coldOwner),studio.error());
        for(auto v:db.list("jobs")){const auto q=v.toObject();if(q.value("prompt")==coldOwner)coldPending=q.value("id").toString();}
        require(!coldPending.isEmpty()&&db.get("jobs",coldPending).contains(LegacyCompoundCommit::grantKey)&&
            !db.hasRoundEdits(pid,coldPending),"actual persisted unreplayed owner job");
    }
    {
        MediaEngine media;Studio studio(root,&media);Store cold(root);studio.openProject(pid);studio.resumeAfterOpen();
        waitFor([&]{const auto j=cold.get("jobs",coldPending);return done(j);});
        require(ScopeEvidence::snapshotHash(cold.get("documents",pid))==ScopeEvidence::snapshotHash(final)&&
            !cold.hasRoundEdits(pid,coldPending)&&!cold.applied(LegacyCompoundCommit::appliedKey(coldPending))&&ep.models.isEmpty(),
            "cold reopen exact draft, old process grant cannot replay");
        NativeAcceptanceCapture::json(capture,"cold.json",{{"document",cold.get("documents",pid)},{"unreplayedJob",cold.get("jobs",coldPending)}});
    }
    for(qsizetype i=0;i<paths.size();++i)require(hashFile(paths[i])==hashes[i],"original media bytes protected");
    std::cout<<"LEGACY_COMPOUND_HOST_ACTUAL held sources one local native atomic round, decoded A/V, peer, undo-redo-cold, zero post conflict\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{compound();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
