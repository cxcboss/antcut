// Real current-project owner turn, two occurrences of one physical source,
// exact fixed-placement local native write, actual decoded A/V, no provider.
#define main original_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacycompoundcommit.h"
#include <QDir>
#include <QFile>
namespace {
using namespace LegacyCompoundCommit;
QString hash(const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"fixture byte hash");return QString::fromLatin1(h.result().toHex());}
QString mediaFixture(const QTemporaryDir&tmp,const QString&name,bool changing){
    const auto p=tmp.filePath(name);
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    QStringList a{"-nostdin","-v","error","-y"};
    if(changing)a<<QStringList{"-f","lavfi","-i","color=red:s=160x90:r=25:d=2","-f","lavfi","-i","color=blue:s=160x90:r=25:d=2",
        "-f","lavfi","-i","sine=frequency=660:sample_rate=48000:duration=4","-filter_complex","[0:v][1:v]concat=n=2:v=1:a=0[v]","-map","[v]","-map","2:a","-t","4"};
    else a<<QStringList{"-f","lavfi","-i","color=green:s=160x90:r=25:d=3","-f","lavfi","-i","sine=frequency=990:sample_rate=48000:duration=3","-map","0:v","-map","1:a","-t","3"};
    a<<QStringList{"-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",p};
    require(QProcess::execute("ffmpeg",a)==0&&QFileInfo(p).size()>0,"actual time changing video/audio fixture");return p;
}
void save(const QString&p,const QJsonObject&o){QFile f(p);const auto b=QJsonDocument(o).toJson(QJsonDocument::Indented);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size(),"actual isolated proof capture");}
QByteArray decode(const QString&p,QStringList args){QProcess q;QStringList all{"-nostdin","-v","error","-i",p};all<<args;q.start("ffmpeg",all);require(q.waitForStarted()&&q.waitForFinished(30000)&&q.exitCode()==0,"actual decoded MP4");return q.readAllStandardOutput();}
double rms(const QByteArray&pcm,int at){int start=at*16*2;require(start>=0&&start+3200<=pcm.size(),"decoded audio sample interval");double sum=0;for(int i=start;i<start+3200;i+=2){const auto v=qint16(quint16(uchar(pcm.at(i)))|(quint16(uchar(pcm.at(i+1)))<<8));sum+=double(v)*v;}return std::sqrt(sum/1600)/32768.;}
void actual(){
    const auto root=qEnvironmentVariable("ANTCUT_OCCURRENCE_HOST_CAPTURE");require(!root.isEmpty()&&QDir().mkpath(root),"actual private capture root");
    QTemporaryDir tmp(QDir(root).filePath("occurrence-host-XXXXXX"));require(tmp.isValid(),"actual isolated store");tmp.setAutoRemove(false);
    const auto source=mediaFixture(tmp,"same-original.mp4",true),peer=mediaFixture(tmp,"peer-original.mp4",false),hs=hash(source),hp=hash(peer);
    const auto store=tmp.filePath("store");QString pid,coldId;QJsonObject final;
    Loopback ep;ep.received=[&](const Capture&,QTcpSocket*sock){ep.error="Unexpected actual provider POST";Loopback::answer(sock,{{"reply","unexpected"},{"commands",QJsonArray{}}});};
    {
        MediaEngine media;Studio studio(store,&media);Store db(store);
        require(studio.saveConnection({{"id","occurrence-provider"},{"name","private loopback"},{"kind","api"},{"model","none"},{"endpoint",ep.url()},{"vision",false}}),studio.error());
        studio.newProject("Actual repeated occurrence");pid=studio.projectId();studio.setActiveConnectionId("occurrence-provider");
        studio.importUrls({QUrl::fromLocalFile(source),QUrl::fromLocalFile(peer)});
        waitFor([&]{return studio.timelineClips().size()==2&&!studio.busy();},"actual imported media");
        auto imported=db.get("documents",pid);auto clips=imported.value("clips").toArray();const auto original=clips.first().toObject(),other=clips.last().toObject();
        const auto aid=original.value("assetId").toString(),first=original.value("id").toString(),peerId=other.value("id").toString();
        studio.perform("trim",{{"clipId",first},{"inMs",1000},{"durationMs",2000}});
        studio.perform("move",{{"clipId",peerId},{"startMs",6500},{"magnetic",false}});
        studio.perform("addClip",{{"assetId",aid},{"track","video"},{"startMs",4000},{"inMs",1000},{"durationMs",2000}});
        studio.perform("subtitle",{{"startMs",6600},{"durationMs",500},{"text","Keep this separate caption"}});
        const auto before=db.get("documents",pid);QJsonObject target,protectedFirst,protectedPeer,caption;
        for(auto v:before.value("clips").toArray()){const auto r=v.toObject();if(r.value("id")==first)protectedFirst=r;
            else if(r.value("id")==peerId)protectedPeer=r;else if(r.value("track")=="subtitle")caption=r;
            else if(r.value("assetId")==aid&&r.value("startMs")==4000)target=r;}
        require(!target.isEmpty()&&!protectedFirst.isEmpty()&&!protectedPeer.isEmpty()&&!caption.isEmpty()&&target.value("inMs")==1000&&target.value("durationMs")==2000&&
            protectedFirst.value("startMs")==0&&protectedFirst.value("inMs")==1000&&protectedPeer.value("startMs")==6500,"actual manual repeated same source with distinct timeline instances");
        const auto tid=target.value("id").toString();studio.setSelectedClipId(first); // explicitly named interval must not inherit selected occurrence
        const auto send=[&](const QString&p){require(studio.send(p),studio.error());
            waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,p));},"actual occurrence owner terminal",120000);
            require(ep.error.isEmpty()&&ep.posts.isEmpty(),"local exact owner should never send planner payload");return jobFor(db,pid,p);};
        for(const auto&p:QStringList{QStringLiteral("把当前时间线上4秒到5秒的主轨视频从开头剪掉0.5秒，保持起点不变，不移动其他片段"),
            QStringLiteral("把当前时间线上4秒到6秒的字幕从开头剪掉0.5秒，保持起点不变，不移动其他片段")}){
            const auto j=send(p);require(j.value("status")=="awaiting_input"&&!j.value("needsInputQuestion").toString().isEmpty()&&db.get("documents",pid)==before&&!db.hasRoundEdits(pid,j.value("id").toString()),"unresolved interval or wrong role local no-write clarification");}
        const auto owner=QStringLiteral("把当前时间线上4秒到6秒的主轨视频从开头剪掉0.5秒，保持起点不变，不移动其他片段");
        const auto j=send(owner),after=db.get("documents",pid);const auto jid=j.value("id").toString();const auto receipt=db.get(receiptSpace,jid);
        require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&j.value("authorityMode")=="local_exact_occurrence_fixed"&&
            j.value("localExactCompoundSteps")==1&&db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(appliedKey(jid))&&receipt.value("kind")==OccurrenceOwner::kind&&receipt.value("stepCount")==1&&
            receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,"actual single atomic native occurrence round");
        const auto actual=ScopeEvidence::referenceRow(after,tid);require(actual.value("inMs")==1500&&actual.value("durationMs")==1500&&actual.value("startMs")==4000&&
            ScopeEvidence::referenceRow(after,first)==protectedFirst&&ScopeEvidence::referenceRow(after,peerId)==protectedPeer&&ScopeEvidence::referenceRow(after,caption.value("id").toString())==caption&&after.value("assets")==before.value("assets"),"correct occurrence, first identical source at other time protected");
        save(tmp.filePath("actual-round.json"),{{"before",before},{"after",after},{"job",j},{"receipt",receipt},{"sourceSHA",hs},{"peerSHA",hp}});
        const auto output=tmp.filePath("actual-edit.mp4");studio.exportTo(QUrl::fromLocalFile(output));waitFor([&]{return QFileInfo(output).size()>0&&!media.exporting();},"actual native edited film");
        const auto pixels=decode(output,{"-vf","scale=160:90","-f","rawvideo","-pix_fmt","rgb24","-"});constexpr int frameBytes=160*90*3;
        // Actual first occurrence source slides from red to blue at 1s;
        // ONLY second occurrence now switches at timeline4.5s, no ripple.
        require(pixels.size()%frameBytes==0&&(pixels.size()/frameBytes==237||pixels.size()/frameBytes==238),"actual encoded 9.5-second timeline frame count");
        QProcess probe;probe.start("ffprobe",{"-v","error","-show_entries","format=duration:stream=avg_frame_rate","-of","json",output});require(probe.waitForFinished(30000)&&probe.exitCode()==0,"actual exported timeline clock");
        const auto profile=QJsonDocument::fromJson(probe.readAllStandardOutput()).object();require(std::abs(profile.value("format").toObject().value("duration").toString().toDouble()-9.5)<.06,"actual fixed-position film duration");
        const auto channel=[&](int f,int c){return uchar(pixels.at(f*frameBytes+(45*160+80)*3+c));};
        for(auto pair:{std::pair<int,int>{12,0},{37,2},{105,0},{122,2},{177,1}}){const auto f=pair.first,c=pair.second;require(channel(f,c)>70&&channel(f,c)>2*channel(f,(c+1)%3)&&channel(f,c)>2*channel(f,(c+2)%3),"actual independent source-clock and unchanged peer picture");}
        for(int frame:{80,145})for(int c=0;c<3;++c)require(channel(frame,c)<30,"actual explicit fixed-position gap, not ripple");
        const auto pcm=decode(output,{"-vn","-ar","16000","-ac","1","-f","s16le","-"});require(rms(pcm,500)>.01&&rms(pcm,4700)>.01&&rms(pcm,7000)>.01&&rms(pcm,3000)<.006&&rms(pcm,5800)<.006,"actual source audio and deliberately retained gaps");
        studio.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"actual one undo exact rows");
        studio.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"actual redo exact rows");final=db.get("documents",pid);
        const auto cancelOwner=QStringLiteral("把当前时间线上4秒到5.5秒的主轨视频从末尾剪掉0.25秒，保持起点不变，不移动其他片段");
        require(studio.send(cancelOwner),studio.error());const auto pending=jobFor(db,pid,cancelOwner);const auto cancelId=pending.value("id").toString();
        require(!cancelId.isEmpty()&&pending.contains(grantKey),"actual accepted local occurrence before scheduled pump");studio.cancelJob(cancelId);waitFor([&]{return terminal(db.get("jobs",cancelId));},"actual cancellation");
        require(!db.hasRoundEdits(pid,cancelId)&&!db.applied(appliedKey(cancelId))&&db.get("documents",pid)==final,"actual cancel no write");
        const auto coldOwner=QStringLiteral("把当前时间线上4秒到5.5秒的主轨视频从开头剪掉0.2秒，保持起点不变，不移动其他片段");require(studio.send(coldOwner),studio.error());
        const auto cold=jobFor(db,pid,coldOwner);coldId=cold.value("id").toString();require(!coldId.isEmpty()&&cold.contains(grantKey)&&!db.hasRoundEdits(pid,coldId),"actual persisted unreplayed occurrence");
    }
    {MediaEngine media;Studio studio(store,&media);Store db(store);studio.openProject(pid);studio.resumeAfterOpen();waitFor([&]{return terminal(db.get("jobs",coldId));},"real cold old lease rejection");const auto reopened=db.get("documents",pid);
        require(ScopeEvidence::snapshotHash(reopened)==ScopeEvidence::snapshotHash(final)&&!db.hasRoundEdits(pid,coldId)&&!db.applied(appliedKey(coldId))&&ep.posts.isEmpty(),"actual cold no replay/current document preserved");
        save(tmp.filePath("actual-cold.json"),{{"document",reopened},{"job",db.get("jobs",coldId)}});}
    require(hash(source)==hs&&hash(peer)==hp,"actual original source bytes protected");
    std::cout<<"PASS repeat-asset current timeline exact occurrence real host/receipt/A-V/undo/redo/cancel/cold, zero provider POST\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_LEGACY_COMPOUND_ENABLE","1");qputenv("ANTCUT_OCCURRENCE_OWNER_FIXED_ENABLE","1");qputenv("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","1");
    try{actual();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
