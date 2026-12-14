// Prospective actual Studio/AV qualification. Source-only until a supervisor
// gives the isolated native lane. No user source or external provider.
#define main original_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacycompoundcommit.h"
#include <QDir>
#include <QFile>
#include <QCryptographicHash>
namespace {
using namespace LegacyCompoundCommit;
QString shaFile(const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"native source bytes");return QString::fromLatin1(h.result().toHex());}
void saveProof(const QString&p,const QJsonObject&o){QFile f(p);const auto b=QJsonDocument(o).toJson(QJsonDocument::Indented);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size(),"isolated proof");}
QString av(const QTemporaryDir&t,const QString&name,const QString&color,int hz,bool switchColor=false){
    const auto path=t.filePath(name);
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-y"};
    if(switchColor)args<<QStringList{"-f","lavfi","-i","color=red:s=160x90:r=25:d=2","-f","lavfi","-i","color=blue:s=160x90:r=25:d=2",
        "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=4").arg(hz),"-filter_complex","[0:v][1:v]concat=n=2:v=1:a=0[v]","-map","[v]","-map","2:a","-t","4"};
    else args<<QStringList{"-f","lavfi","-i","color="+color+":s=160x90:r=25:d=3","-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),
        "-map","0:v","-map","1:a","-t","3"};
    args<<QStringList{"-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",path};
    require(QProcess::execute("ffmpeg",args)==0&&QFileInfo(path).size()>0,"actual distinct native A/V source");return path;
}
QByteArray decode(const QString&p,QStringList args){QProcess q;QStringList all{"-nostdin","-v","error","-i",p};all+=args;q.start("ffmpeg",all);require(q.waitForStarted()&&q.waitForFinished(30000)&&q.exitCode()==0,"actual native MP4 decode");return q.readAllStandardOutput();}
double rms(const QByteArray&pcm,int at){
    const int start=at*16*2;require(start>=0&&start+3200<=pcm.size(),"decoded audio interval");
    double sum=0;for(int i=start;i<start+3200;i+=2){const auto v=qint16(quint16(uchar(pcm.at(i)))|(quint16(uchar(pcm.at(i+1)))<<8));sum+=double(v)*v;}
    return std::sqrt(sum/1600)/32768.;
}
void actualRippleOwner(){
    const auto dir=qEnvironmentVariable("ANTCUT_OCCURRENCE_RIPPLE_CAPTURE");require(!dir.isEmpty()&&QDir().mkpath(dir),"private capture directory");
    QTemporaryDir t(QDir(dir).filePath("ripple-host-XXXXXX"));require(t.isValid(),"isolated fixture");t.setAutoRemove(false);
    const auto source=av(t,"repeated.mp4","red",440,true),peer=av(t,"green.mp4","green",660),tail=av(t,"yellow.mp4","yellow",880);
    const auto independent=t.filePath("independent.wav");
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","sine=frequency=1230:sample_rate=48000:duration=1",
        "-c:a","pcm_s16le",independent})==0,"actual independent audio");
    const auto h1=shaFile(source),h2=shaFile(peer),h3=shaFile(tail),h4=shaFile(independent),path=t.filePath("studio");
    const auto mode=qEnvironmentVariable("ANTCUT_OCCURRENCE_RIPPLE_CASE","full");
    require(QStringList{"full","fixed","ripple","overlap","peer","source","structural","structural-refusal"}.contains(mode),"isolated actual mode");
    const auto verifySource=[&]{require(shaFile(source)==h1&&shaFile(peer)==h2&&shaFile(tail)==h3&&shaFile(independent)==h4,"physical source bytes unchanged");};
    QJsonObject final;QString pid,coldJob;
    Loopback ep;ep.received=[&](const Capture&,QTcpSocket*s){ep.error="Unexpected external model path";Loopback::answer(s,{{"reply","invalid"},{"commands",QJsonArray{}}});};
    {
        MediaEngine media;Studio studio(path,&media);Store db(path);
        require(studio.saveConnection({{"id","ripple-guard"},{"name","isolated"},{"kind","api"},{"endpoint",ep.url()},{"model","unused"},{"vision",false}}),studio.error());
        studio.newProject("Independent occurrence placement");pid=studio.projectId();studio.setActiveConnectionId("ripple-guard");
        studio.importUrls({QUrl::fromLocalFile(source),QUrl::fromLocalFile(peer),QUrl::fromLocalFile(tail)});
        waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();},"actual imported media");
        const auto imported=db.get("documents",pid).value("clips").toArray();
        const auto first=imported.at(0).toObject(),second=imported.at(1).toObject(),third=imported.at(2).toObject();
        const auto a=first.value("id").toString(),b=second.value("id").toString(),c=third.value("id").toString(),aid=first.value("assetId").toString();
        studio.perform("trim",{{"clipId",a},{"inMs",1000},{"durationMs",2000}});
        studio.perform("move",{{"clipId",c},{"startMs",10000},{"magnetic",false}});
        studio.perform("move",{{"clipId",b},{"startMs",6500},{"magnetic",false}});
        studio.perform("addClip",{{"assetId",aid},{"track","video"},{"startMs",4000},{"inMs",1000},{"durationMs",2000}});
        // Independent audio and caption genuinely precede the edited
        // occurrence, so explicit primary ripple must leave them exact.
        studio.importUrls({QUrl::fromLocalFile(independent)});
        waitFor([&]{return studio.timelineClips().size()==5&&!studio.busy();},"actual independent audio row");
        QString independentId;
        for(auto v:db.get("documents",pid).value("clips").toArray()){
            const auto row=v.toObject();if(row.value("track")=="audio")independentId=row.value("id").toString();
        }
        require(!independentId.isEmpty(),"independent audio identity");
        studio.perform("move",{{"clipId",independentId},{"startMs",2500},{"magnetic",false}});
        studio.perform("subtitle",{{"startMs",500},{"durationMs",500},{"text","Protected prefix subtitle"}});
        const auto initial=db.get("documents",pid);QString prefixCaption;
        for(auto v:initial.value("clips").toArray()){
            const auto row=v.toObject();if(row.value("track")=="subtitle")prefixCaption=row.value("id").toString();
        }
        require(!prefixCaption.isEmpty()&&ScopeEvidence::referenceRow(initial,independentId).value("startMs")==2500,
            "actual independent prior audio and caption");
        QString target;for(auto v:initial.value("clips").toArray()){
            const auto row=v.toObject();if(row.value("assetId")==aid&&row.value("startMs")==4000){require(target.isEmpty(),"unique actual occurrence");target=row.value("id").toString();}}
        require(!target.isEmpty()&&ScopeEvidence::referenceRow(initial,a).value("startMs")==0&&
            ScopeEvidence::referenceRow(initial,b).value("startMs")==6500&&ScopeEvidence::referenceRow(initial,c).value("startMs")==10000,
            "actual independent prefix/target/suffix with unrelated gaps");
        studio.setSelectedClipId(a);
        auto send=[&](const QString&owner){
            require(studio.send(owner),studio.error());
            waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"actual owner operation terminal",120000);
            require(ep.error.isEmpty()&&ep.posts.isEmpty(),"no generic provider fallback");return jobFor(db,pid,owner);
        };
        if(mode=="structural-refusal"){
            QJsonArray deniedJobs;
            for(const auto&owner:QStringList{
                "时间线上4到6秒的主轨视频末尾裁掉半秒，后续主轨片段前移半秒，保持片段起点不变，然后删掉字幕",
                "时间线上4到6秒的主轨视频末尾裁掉「半秒」，后续主轨片段前移半秒，保持片段起点不变",
                "时间线上4到6秒的主轨视频末尾裁掉半秒，等我确认后再前移后续主轨片段，保持片段起点不变",
                "时间线上4到6秒的主轨视频末尾裁掉半秒，后续主轨片段前移半秒，保持片段起点不变，别动草稿"}){
                const auto denied=send(owner);require(denied.value("status")=="awaiting_input"&&db.get("documents",pid)==initial&&
                    !db.hasRoundEdits(pid,denied.value("id").toString())&&ep.posts.isEmpty(),"extra/quoted/deferred/hold cannot acquire occurrence authority");
                deniedJobs.append(denied);
            }
            saveProof(t.filePath("structural-refusal.json"),{{"jobs",deniedJobs},{"document",initial}});verifySource();return;
        }
        if(mode=="fixed"||mode=="peer"||mode=="structural"){
            if(mode=="peer")studio.perform("volume",{{"clipId",b},{"volume",.7}});
            const auto base=db.get("documents",pid);
            const auto p=mode=="fixed"?QStringLiteral("当前时间线4到6秒的主轨视频末尾裁掉500毫秒，保持起点不变，不移动其他片段"):
                mode=="structural"?QStringLiteral("时间线上4到6秒的主轨视频末尾裁掉半秒，后面的同一主轨片段向前移动本次裁剪长度，保持片段起点不变"):
                QStringLiteral("保持片段起点不变，把当前时间线上4秒至6秒的主轨视频从末尾剪去500毫秒，后续主轨片段前移本次裁剪的时长");
            const auto done=send(p),after=db.get("documents",pid);const auto jobId=done.value("id").toString();
            const auto receipt=db.get(receiptSpace,jobId);
            require(done.value("status")=="completed"&&db.hasSingleActiveAIRoundEdit(pid,jobId)&&db.applied(appliedKey(jobId))&&
                receipt.value("kind")==(mode=="fixed"?OccurrenceOwner::kind:OccurrenceOwner::rippleKind)&&
                receipt.value("beforeHash")==ScopeEvidence::snapshotHash(base)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after),
                "actual isolated fixed or peer ripple receipt");
            const auto actual=ScopeEvidence::referenceRow(after,target);
            require(actual.value("startMs")==4000&&actual.value("inMs")==1000&&actual.value("durationMs")==1500,"exact independent tail range");
            auto checkedB=ScopeEvidence::referenceRow(base,b),checkedC=ScopeEvidence::referenceRow(base,c);
            if(mode!="fixed"){checkedB["startMs"]=6000;checkedC["startMs"]=9500;}
            require(ScopeEvidence::referenceRow(after,b)==checkedB&&ScopeEvidence::referenceRow(after,c)==checkedC&&
                ScopeEvidence::referenceRow(after,a)==ScopeEvidence::referenceRow(base,a)&&
                ScopeEvidence::referenceRow(after,independentId)==ScopeEvidence::referenceRow(base,independentId)&&
                ScopeEvidence::referenceRow(after,prefixCaption)==ScopeEvidence::referenceRow(base,prefixCaption)&&after.value("assets")==base.value("assets"),
                "every peer exact except explicit suffix positions");
            saveProof(t.filePath(mode+"-native.json"),{{"before",base},{"after",after},{"job",done},{"receipt",receipt}});
            const auto output=t.filePath(mode+".mp4");studio.exportTo(QUrl::fromLocalFile(output));
            waitFor([&]{return QFileInfo(output).size()>0&&!media.exporting();},"actual isolated encoded output");
            const auto raw=decode(output,{"-vf","scale=160:90","-f","rawvideo","-pix_fmt","rgb24","-"});
            const int expected=mode=="fixed"?325:313;
            require(raw.size()%(160*90*3)==0&&qAbs(raw.size()/(160*90*3)-expected)<=2,"actual encoded duration");
            const auto sound=decode(output,{"-vn","-ar","16000","-ac","1","-f","s16le","-"});
            require(rms(sound,3000)>.01&&rms(sound,4500)>.01&&rms(sound,5750)<.006&&rms(sound,7000)>.01,"actual independent audio and gap");
            studio.undo();require(db.get("documents",pid).value("clips")==base.value("clips"),"isolated single undo");
            studio.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"isolated single redo");
            verifySource();return;
        }
        if(mode=="source"){
            const auto owner=QStringLiteral("当前时间线4到6秒的主轨视频从末尾剪去500毫秒，保持时间线起点不变，后续同一主轨片段前移500毫秒");
            require(studio.send(owner),studio.error());const auto queued=jobFor(db,pid,owner);const auto id=queued.value("id").toString();
            require(!id.isEmpty()&&queued.contains(grantKey),"actual accepted grant before mutation");
            QFile f(peer);require(f.open(QIODevice::ReadOnly),"fixture source read");const auto original=f.readAll();f.close();
            auto altered=original;require(altered.size()>100,"fixture source size");altered[altered.size()/2]=char(uchar(altered.at(altered.size()/2))^0x01);
            require(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(altered)==altered.size(),"fixture suffix bytes changed");f.close();
            waitFor([&]{return terminal(db.get("jobs",id));},"affected source freshness rejection",120000);
            const auto stale=db.get("jobs",id);
            require(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(original)==original.size(),"restore isolated source");f.close();
            require(stale.value("status")!="completed"&&db.get("documents",pid)==initial&&!db.hasRoundEdits(pid,id)&&!db.applied(appliedKey(id))&&ep.posts.isEmpty(),
                "suffix drift denies complete atomic plan");
            saveProof(t.filePath("isolated-source-drift.json"),{{"job",stale},{"before",initial},{"after",db.get("documents",pid)},{"restoredSHA",shaFile(peer)}});
            verifySource();return;
        }
        // Negative: independently scoped placement is absent or contradicts
        // the known duration. Never global closeVideoGaps or silent fixup.
        for(const auto&owner:QStringList{
            "把当前时间线4到6秒的主轨视频从开头剪掉半秒，保持起点不变，自动收拢空隙",
            "当前时间线4秒到6秒的主画面开头裁去0.5秒，保持起点不变，后续主轨视频前移1秒"}){
            const auto job=send(owner);require(job.value("status")=="awaiting_input"&&db.get("documents",pid)==initial&&
                !db.hasRoundEdits(pid,job.value("id").toString()),"missing/conflicting placement no write");}
        studio.perform("subtitle",{{"startMs",6700},{"durationMs",500},{"text","Independent synchronized subtitle"}});
        const auto withCaption=db.get("documents",pid);QString caption;for(auto v:withCaption.value("clips").toArray())if(v.toObject().value("track")=="subtitle"&&v.toObject().value("startMs")==6700)caption=v.toObject().value("id").toString();
        const auto conflict=QStringLiteral("当前时间线4秒至6秒的主轨视频开头裁去半秒，保持起点不变，后续主轨片段前移本次裁剪的时长");
        const auto denied=send(conflict);require(!caption.isEmpty()&&denied.value("status")=="awaiting_input"&&db.get("documents",pid)==withCaption,
            "ambiguous synchronization cannot move independent subtitle");
        studio.perform("remove",{{"clipId",caption}});
        studio.perform("move",{{"clipId",independentId},{"startMs",6700},{"magnetic",false}});
        const auto withAudio=db.get("documents",pid);
        const auto audioConflict=send(QStringLiteral("当前时间线4秒到6秒的主画面末尾裁去250毫秒，保持起点不变，后续主轨片段前移250毫秒"));
        require(audioConflict.value("status")=="awaiting_input"&&db.get("documents",pid)==withAudio,"ambiguous independent audio cannot silently desync");
        studio.perform("move",{{"clipId",independentId},{"startMs",2500},{"magnetic",false}});
        const auto before=db.get("documents",pid);
        if(mode=="overlap"){
            saveProof(t.filePath("overlap-denied.json"),{{"captionJob",denied},{"audioJob",audioConflict},{"afterManualRestore",before}});
            verifySource();return;
        }
        const auto owner=QStringLiteral("保持时间线起点不变，把当前时间线上4到6秒的主画面片段开头剪去0.5秒，后续同一主轨视频向前移动这次裁掉的时长");
        const auto job=send(owner),after=db.get("documents",pid);const auto jid=job.value("id").toString();const auto receipt=db.get(receiptSpace,jid);
        require(job.value("status")=="completed"&&job.value("authorityMode")=="local_exact_occurrence_ripple"&&
            receipt.value("kind")==OccurrenceOwner::rippleKind&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&
            receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
            receipt.value("operationAstHash")==ScopeEvidence::snapshotHash(job.value(grantKey).toObject().value("operationAst").toObject())&&
            receipt.value("affectedSourceRowsHash")==ScopeEvidence::snapshotHash(QJsonObject{{"rows",job.value(grantKey).toObject().value("affectedSourceRows")}})&&
            db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(appliedKey(jid))&&
            after.value("revision").toInteger()==before.value("revision").toInteger()+1,"one atomic native composed placement receipt");
        const auto c0=ScopeEvidence::referenceRow(after,target);
        require(c0.value("inMs")==1500&&c0.value("durationMs")==1500&&c0.value("startMs")==4000&&
            ScopeEvidence::referenceRow(after,a)==ScopeEvidence::referenceRow(before,a),"correct occurrence only");
        auto eb=ScopeEvidence::referenceRow(before,b);eb["startMs"]=6000;
        auto ec=ScopeEvidence::referenceRow(before,c);ec["startMs"]=9500;
        require(ScopeEvidence::referenceRow(after,b)==eb&&ScopeEvidence::referenceRow(after,c)==ec&&
            ScopeEvidence::referenceRow(after,independentId)==ScopeEvidence::referenceRow(before,independentId)&&
            ScopeEvidence::referenceRow(after,prefixCaption)==ScopeEvidence::referenceRow(before,prefixCaption)&&after.value("assets")==before.value("assets"),
            "only exact suffix positions, earlier and unrelated existing gaps preserved");
        saveProof(t.filePath("ripple-native.json"),{{"before",before},{"after",after},{"job",job},{"receipt",receipt}});
        const auto out=t.filePath("ripple.mp4");studio.exportTo(QUrl::fromLocalFile(out));waitFor([&]{return QFileInfo(out).size()>0&&!media.exporting();},"actual ripple film");
        const auto pixel=decode(out,{"-vf","scale=160:90","-f","rawvideo","-pix_fmt","rgb24","-"});constexpr int bytes=160*90*3;
        require(pixel.size()%bytes==0&&qAbs(pixel.size()/bytes-313)<=2,"actual timeline shortened 0.5 seconds");
        const auto rgb=[&](int ms,int chan){const int frame=ms*25/1000;return uchar(pixel.at(frame*bytes+(45*160+80)*3+chan));};
        require(rgb(4250,0)>2*rgb(4250,2)&&rgb(4750,2)>2*rgb(4750,0)&&rgb(6300,1)>2*rgb(6300,0),"actual retained source clock and shifted green peer");
        for(int at:{3000,5750,9250})for(int chan=0;chan<3;++chan)require(rgb(at,chan)<30,"pre-existing and unrelated timeline gaps remain");
        const auto pcm=decode(out,{"-vn","-ar","16000","-ac","1","-f","s16le","-"});require(rms(pcm,4500)>.01&&rms(pcm,6500)>.01&&rms(pcm,9800)>.01&&rms(pcm,3000)>.01&&
            rms(pcm,2250)<.006&&rms(pcm,3750)<.006&&rms(pcm,5750)<.006&&rms(pcm,9250)<.006,"actual synchronized A/V and gap silence");
        studio.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"whole ripple single undo");
        studio.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"whole ripple single redo");
        if(mode=="ripple"){verifySource();return;}
        // Genuine manual + independent AI next turn operates on visible new
        // timeline clock; it may not inherit old ripple permission.
        studio.perform("volume",{{"clipId",b},{"volume",.7}});
        const auto manual=db.get("documents",pid),fixed=send(QStringLiteral("当前时间线4到5.5秒的主轨视频末尾裁掉250毫秒，保持起点不变，不移动其他片段"));
        final=db.get("documents",pid);
        require(fixed.value("status")=="completed"&&ScopeEvidence::referenceRow(final,target).value("durationMs")==1250&&
            ScopeEvidence::referenceRow(final,b)==ScopeEvidence::referenceRow(manual,b)&&
            ScopeEvidence::referenceRow(final,c)==ScopeEvidence::referenceRow(manual,c),"manual peer adjustment preserved by following fixed AI operation");
        const auto fixedDoc=final;
        const auto tailJob=send(QStringLiteral("当前时间线4秒到5.25秒的主轨视频从末尾剪掉250毫秒，保持起点不变，后续主轨片段前移250毫秒"));
        final=db.get("documents",pid);
        auto shiftedPeer=ScopeEvidence::referenceRow(fixedDoc,b);shiftedPeer["startMs"]=5750;
        auto shiftedTail=ScopeEvidence::referenceRow(fixedDoc,c);shiftedTail["startMs"]=9250;
        require(tailJob.value("status")=="completed"&&ScopeEvidence::referenceRow(final,target).value("durationMs")==1000&&
            ScopeEvidence::referenceRow(final,b)==shiftedPeer&&ScopeEvidence::referenceRow(final,c)==shiftedTail&&
            ScopeEvidence::referenceRow(final,independentId)==ScopeEvidence::referenceRow(fixedDoc,independentId)&&
            ScopeEvidence::referenceRow(final,prefixCaption)==ScopeEvidence::referenceRow(fixedDoc,prefixCaption),
            "actual tail ripple in independent later turn, exact protected peer gain and prior lanes");
        const auto cancelOwner=QStringLiteral("当前时间线4到5秒的主轨视频从末尾剪掉100毫秒，保持起点不变，后续主轨片段前移100毫秒");
        require(studio.send(cancelOwner),studio.error());const auto pendingCancel=jobFor(db,pid,cancelOwner);
        const auto cancelId=pendingCancel.value("id").toString();require(!cancelId.isEmpty()&&pendingCancel.contains(grantKey),"queued cancel grant");
        studio.cancelJob(cancelId);waitFor([&]{return terminal(db.get("jobs",cancelId));},"actual cancel terminal");
        require(db.get("documents",pid)==final&&!db.hasRoundEdits(pid,cancelId)&&!db.applied(appliedKey(cancelId)),"cancel no write");
        const auto coldOwner=QStringLiteral("当前时间线4秒到5秒的主轨视频从开头剪掉200毫秒，保持起点不变，后续主轨片段前移200毫秒");
        require(studio.send(coldOwner),studio.error());const auto pending=jobFor(db,pid,coldOwner);
        coldJob=pending.value("id").toString();require(!coldJob.isEmpty()&&pending.contains(grantKey)&&!db.hasRoundEdits(pid,coldJob),"accepted queued exact operation");
    }
    {MediaEngine media;Studio studio(path,&media);Store db(path);studio.openProject(pid);studio.resumeAfterOpen();
        waitFor([&]{return terminal(db.get("jobs",coldJob));},"cold stale lease terminal");
        require(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(final)&&!db.hasRoundEdits(pid,coldJob)&&ep.posts.isEmpty(),"cold pending owner cannot mint lease");
        saveProof(t.filePath("cold.json"),{{"document",db.get("documents",pid)},{"job",db.get("jobs",coldJob)}});
        studio.setActiveConnectionId("ripple-guard");
        const auto beforeDrift=db.get("documents",pid);
        // Mutate an affected suffix's physical bytes AFTER the owner
        // grant and before the queued native worker runs. Restore only the
        // private synthetic fixture after verifying no native write.
        const auto driftOwner=QStringLiteral("当前时间线4到5秒的主轨视频从末尾剪去125毫秒，保持起点不变，后续主轨片段前移125毫秒");
        require(studio.send(driftOwner),studio.error());const auto queued=jobFor(db,pid,driftOwner);
        const auto driftId=queued.value("id").toString();require(!driftId.isEmpty()&&queued.contains(grantKey),"actual suffix source bound before mutation");
        QFile f(peer);require(f.open(QIODevice::ReadOnly),"fixture source read");const auto original=f.readAll();f.close();
        auto altered=original;require(altered.size()>100,"fixture source size");altered[altered.size()/2]=char(uchar(altered.at(altered.size()/2))^0x01);
        require(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(altered)==altered.size(),"fixture suffix bytes changed");f.close();
        waitFor([&]{return terminal(db.get("jobs",driftId));},"actual affected source freshness rejection",120000);
        require(db.get("jobs",driftId).value("status")!="completed"&&db.get("documents",pid)==beforeDrift&&
            !db.hasRoundEdits(pid,driftId)&&!db.applied(appliedKey(driftId))&&ep.posts.isEmpty(),"affected suffix source drift denies complete atomic plan");
        require(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(original)==original.size(),"restore isolated test bytes");f.close();
        saveProof(t.filePath("suffix-source-drift.json"),{{"job",db.get("jobs",driftId)},{"unchangedDocument",db.get("documents",pid)},{"restoredSHA",shaFile(peer)}});
    }
    require(shaFile(source)==h1&&shaFile(peer)==h2&&shaFile(tail)==h3&&shaFile(independent)==h4,"actual original physical bytes unchanged, deliberate fixture drift restored");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    // One coherent current W33+W34 owner profile, not a per-case choice
    // that disables competing ordinary routes to force this branch.
    for(auto k:{"ANTCUT_LEGACY_COMPOUND_ENABLE","ANTCUT_OCCURRENCE_OWNER_FIXED_ENABLE","ANTCUT_OWNER_OPERATION_AST_ENABLE",
        "ANTCUT_OWNER_TURN_ARBITRATION_ENABLE","ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE","ANTCUT_TYPED_INTENT_ENABLE",
        "ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE",
        "ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE",
        "ANTCUT_PROVIDER_READ_ALIAS_ENABLE","ANTCUT_PROVIDER_DIRECTIONAL_ALIAS_ENABLE","ANTCUT_DIRECTIONAL_SOURCE_FRESH_ENABLE",
        "ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE"})qputenv(k,"1");
    try{actualRippleOwner();std::cout<<"PASS prospective scoped ripple native host gate\n";return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
