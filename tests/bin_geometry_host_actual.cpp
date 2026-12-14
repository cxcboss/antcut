// Actual Studio, locally measured source frames, loopback planner, native
// SQLite geometry/assembly publication and rendered AV. Synthetic media only.
#define main original_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "core/bingeometry.h"
#include "typedintent.h"
#include "bingeometryproof.h"
#include "emptycreativeconstraints.h"
#include <QPainter>
#include <QPointer>
#include <QtEndian>
#include <cmath>
#include <cstdlib>

namespace {
QString shaGeometry(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"source open");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"sha");return QString::fromLatin1(h.result().toHex());}
QByteArray commandOutput(const QString &tool,const QStringList &args){QProcess p;p.start(tool,args);require(p.waitForFinished(30000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,QString::fromUtf8(p.readAllStandardError()));return p.readAllStandardOutput();}
void actualEdges(const QString &out,const QString &original){
    const auto prob=QJsonDocument::fromJson(commandOutput("ffprobe",{"-v","error","-select_streams","v:0","-show_entries","stream=width,height,r_frame_rate,nb_frames","-of","json",out})).object().value("streams").toArray().first().toObject();
    require(prob.value("width")==180&&prob.value("height")==320&&prob.value("r_frame_rate")=="20/1","actual output geometry");
    const auto frames=commandOutput("ffmpeg",{"-nostdin","-v","error","-i",out,"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"});
    require(frames.size()==180*320*3*64,"actual exact 64 frames");
    auto pixel=[&](int i,int x,int y,int c){return uchar(frames.at(((i*320+y)*180+x)*3+c));};
    for(int i=0;i<64;++i)require(pixel(i,5,160,0)>150&&pixel(i,5,160,2)<100&&pixel(i,174,160,2)>150&&pixel(i,174,160,0)<100&&pixel(i,90,30,0)<30&&pixel(i,90,290,0)<30,"actual uncropped source edges");
    const auto pcm=commandOutput("ffmpeg",{"-nostdin","-v","error","-i",out,"-map","0:a:0","-ar","48000","-ac","1","-af","apad=whole_dur=3.2","-f","s16le","-"});
    const auto raw=commandOutput("ffmpeg",{"-nostdin","-v","error","-i",original,"-map","0:a:0","-ar","48000","-ac","1","-f","s16le","-"});
    require(raw.size()>=130000&&pcm.size()>=240000,"actual PCM clock");
    double xx=0,xy=0,yy=0,silence=0;
    for(int i=4800;i<65000;++i){const double x=qFromLittleEndian<qint16>(raw.constData()+i*2),y=qFromLittleEndian<qint16>(pcm.constData()+i*2);xx+=x*x;xy+=x*y;yy+=y*y;}
    for(int i=82000;i<120000;++i){const double y=qFromLittleEndian<qint16>(pcm.constData()+i*2)/32768.;silence+=y*y;}
    const double corr=xy/std::sqrt(xx*yy),gain=std::sqrt(yy/xx),quiet=std::sqrt(silence/38000);
    require(corr>.99&&std::abs(gain-1)<.03&&quiet<.003,"actual preserved source waveform + silent still");
    std::cout<<"ACTUAL MP4 180x320,20fps,64 frames original PCM correlation="<<corr<<" gain="<<gain<<" stillRMS="<<quiet<<"\n";
}
void actual(bool coldSeed=false){
    const auto capture=qEnvironmentVariable("ANTCUT_GEOMETRY_HOST_CAPTURE");
    QTemporaryDir tmp(capture.isEmpty()?QDir::temp().filePath("geometry-host-XXXXXX"):QDir(capture).filePath("geometry-host-XXXXXX"));
    require(tmp.isValid(),"isolated native fixture");if(!capture.isEmpty())tmp.setAutoRemove(false);
    const auto still=tmp.filePath("PRIVACY_EDGES.png"),movie=tmp.filePath("PRIVACY_EDGES.mov");
    QImage im(320,180,QImage::Format_RGB32);im.fill(QColor("#eeeeee"));QPainter p(&im);p.fillRect(0,0,45,180,QColor("#ed1820"));p.fillRect(275,0,45,180,QColor("#1235ee"));p.end();require(im.save(still),"synthetic still");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-threads","1","-loop","1","-framerate","25","-i",still,"-f","lavfi","-i","sine=frequency=440:sample_rate=48000:duration=2","-t","2","-c:v",encoder,"-threads","1","-pix_fmt","yuv420p","-c:a","pcm_s16le",movie})==0,"synthetic video");
    const auto excluded=video(tmp,"skip.mp4","green"),peerPath=video(tmp,"PRIVACY_PEER.mp4","yellow");
    QMap<QString,QString> sourceHashes;for(const auto &f:QStringList{still,movie,excluded,peerPath})sourceHashes[f]=shaGeometry(f);
    const auto dbroot=tmp.filePath("store");auto media=std::make_unique<MediaEngine>();auto studio=std::make_unique<Studio>(dbroot,media.get());Store db(dbroot);Loopback ep;
    require(studio->saveConnection({{"id","geom-loopback"},{"name","fixture"},{"kind","api"},{"model","mimo-fixture"},{"endpoint",ep.url()},{"vision",true},{"visionModel","mimo-fixture"},{"visionAuto",false}}),studio->error());
    studio->newProject("geometry peer");const auto peerId=studio->projectId();studio->importBinUrls({QUrl::fromLocalFile(peerPath)});
    waitFor([&]{return studio->assets().size()==1&&!studio->busy();},"peer seed");const auto peerBefore=db.get("documents",peerId);
    studio->newProject("geometry current");const auto pid=studio->projectId();studio->setActiveConnectionId("geom-loopback");
    studio->importBinUrls({QUrl::fromLocalFile(movie),QUrl::fromLocalFile(still),QUrl::fromLocalFile(excluded)});
    waitFor([&]{return studio->assets().size()==3&&!studio->busy();},"current imports");const auto before=db.get("documents",pid);
    require(before.value("clips").toArray().isEmpty(),"empty timeline");
    QString mid,iid,eid;for(auto v:before.value("assets").toArray()){
        const auto a=v.toObject();const auto path=a.value("path").toString(),aid=a.value("id").toString();
        if(QFileInfo(path).fileName()==QFileInfo(movie).fileName())mid=aid;else if(QFileInfo(path).fileName()==QFileInfo(still).fileName())iid=aid;else if(QFileInfo(path).fileName()==QFileInfo(excluded).fileName())eid=aid;
    }
    require(!mid.isEmpty()&&!iid.isEmpty()&&!eid.isEmpty(),"unique imported IDs");
    const QJsonObject geometry{{"width",180},{"height",320},{"fps",20},{"fit",true}};
    const QJsonObject assemble{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId",mid},{"inMs",0},{"durationMs",1600}},QJsonObject{{"assetId",iid},{"inMs",0},{"durationMs",1600}}}}};
    QString owner;int mode=0,posts=0;bool proofCancelled=false,afterProofCancelled=false,switched=false;
    enum {Good,Extra,RawResize,CancelAtProof,CancelAfterProof,SwitchAtProof,Late,ColdSeed};
    ep.received=[&](const Capture&c,QTcpSocket*s){
        ++posts;require(!containsPrivate(c.context)&&!c.rawBody.contains(eid.toUtf8())&&!c.rawBody.contains(peerId.toUtf8()),"only authorized source projection");
        require(c.context.value("prompt")==owner&&c.images.isEmpty()&&c.context.value("editingTargets").toObject().value("outputGeometry")==geometry&&
            c.context.value("project").toObject().value("id")==pid,"owner geometry is immutable provider requirement");
        const auto assets=c.context.value("project").toObject().value("assets").toArray();require(assets.size()==2,"exact eligible imported scopes");
        QSet<QString> seen;for(auto a:c.context.value("analysis").toArray())seen.insert(a.toObject().value("assetId").toString());
        require(seen==QSet<QString>{mid,iid},"actual authorized observations only");
        if(!capture.isEmpty()){QFile f(tmp.filePath(QString("wire-%1.json").arg(posts)));require(f.open(QIODevice::WriteOnly)&&f.write(c.rawBody)==c.rawBody.size(),"wire capture");}
        auto cmd=assemble;if(mode==Extra)cmd["geometry"]=QJsonObject{{"width",640},{"height",480}};
        if(mode==RawResize)cmd={{"type","resize"},{"width",180},{"height",320},{"fps",20}};
        if(mode==Late){const auto j=jobFor(db,pid,owner);studio->cancelJob(j.value("id").toString());}
        Loopback::answer(s,{{"reply","候选主画面"},{"commands",QJsonArray{cmd}}});
    };
    QObject::connect(studio.get(),&Studio::jobsChanged,studio.get(),[&]{
        const auto j=jobFor(db,pid,owner);if(j.value("status")!="running")return;
        if(mode==CancelAfterProof&&!afterProofCancelled&&j.value("stage")=="execute"){
            afterProofCancelled=true;studio->cancelJob(j.value("id").toString());return;
        }
        if(j.value("stage")!="geometry_source_proof")return;
        if(mode==ColdSeed){std::cout<<"actual persisted geometry worker stage before process exit"<<std::endl;std::_Exit(74);}
        if(mode==CancelAtProof&&!proofCancelled){proofCancelled=true;studio->cancelJob(j.value("id").toString());}
        if(mode==SwitchAtProof&&!switched){switched=true;studio->openProject(peerId);}
    });
    const QString root="制作一部约3.2秒小电影，尺寸180×320，画面完整不裁剪，帧率20fps，不要用「skip.mp4」素材，保留原声，不加音乐";
    auto submit=[&](QString p){owner=p;require(studio->send(p),studio->error());waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,p));},"actual geometry terminal",90000);require(ep.error.isEmpty(),ep.error);return jobFor(db,pid,p);};
    auto noWrite=[&](const QJsonObject&job){require(job.value("status")!="completed"&&!db.hasRoundEdits(pid,job.value("id").toString())&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"zero unauthorized write");};
    if(coldSeed){qputenv("ANTCUT_EMPTY_GEOMETRY_ENABLE","1");mode=ColdSeed;(void)submit(root+"，氛围明净");throw std::runtime_error("cold worker stage never reached");}
    qputenv("ANTCUT_EMPTY_GEOMETRY_ENABLE","0");auto j=submit(root+"，氛围淡雅");noWrite(j);require(posts==0,"OFF no provider");
    qputenv("ANTCUT_EMPTY_GEOMETRY_ENABLE","1");
    for(const auto &invalid:QStringList{"制作一部小电影，尺寸181×320，不裁剪","制作一部小电影，尺寸180×320","制作一部小电影，尺寸180×320，不裁剪，帧率20fps，帧率25fps","制作一部小电影，尺寸180×320，不裁剪，添加旁白"}){
        const auto n=posts;noWrite(submit(invalid));require(posts==n,"unsupported geometry no provider");
    }
    mode=Extra;noWrite(submit(root+"，氛围克制"));mode=RawResize;noWrite(submit(root+"，氛围温和"));
    mode=Late;noWrite(submit(root+"，氛围明亮"));
    mode=CancelAtProof;noWrite(submit(root+"，氛围简洁"));require(proofCancelled,"actual proof cancellation stage reached");
    mode=CancelAfterProof;noWrite(submit(root+"，氛围清爽"));require(afterProofCancelled,"actual cancellation after fresh hash");
    mode=SwitchAtProof;noWrite(submit(root+"，氛围轻快"));require(switched&&studio->projectId()==peerId,"actual project switch before publication");
    require(ScopeEvidence::snapshotHash(db.get("documents",peerId))==ScopeEvidence::snapshotHash(peerBefore),"peer untouched");
    studio->openProject(pid);mode=Good;
    j=submit(root+"，氛围自然");
    const auto after=db.get("documents",pid),cmd=j.value("commands").toArray().first().toObject();const auto step=j.value("id").toString()+"/"+cmd.value("stepId").toString();
    const auto receipt=db.get("wholeStyleWriteReceipts",step),sources=receipt.value("geometrySourceProof").toObject();
    require(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&after.value("revision").toInt()==before.value("revision").toInt()+1&&
        after.value("width")==180&&after.value("height")==320&&after.value("fps")==20&&after.value("assets")==before.value("assets")&&
        receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&receipt.value("geometryAfterHash")==TypedIntent::fingerprint(after)&&
        receipt.value("binGeometry")==geometry&&sources.keys().size()==2&&sources.value(mid).toObject().value("sha256")==sourceHashes.value(movie)&&
        sources.value(iid).toObject().value("sha256")==sourceHashes.value(still)&&!sources.contains(eid)&&db.hasSingleActiveAIRoundEdit(pid,j.value("id").toString())&&db.applied(step)&&db.applied("delta/"+pid+"/"+step),
        "actual single geometry receipt with full source SHA proof");
    const auto out=tmp.filePath("actual-geometry.mp4");studio->exportTo(QUrl::fromLocalFile(out));waitFor([&]{return QFileInfo(out).size()>0&&!media->exporting();},"real export");actualEdges(out,movie);
    studio->undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"actual exact geometry undo");
    studio->redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"actual exact geometry redo");
    studio.reset();media.reset();media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(dbroot,media.get());studio->openProject(pid);
    require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"actual exact cold reopen");
    require(ScopeEvidence::snapshotHash(db.get("documents",peerId))==ScopeEvidence::snapshotHash(peerBefore),"cold peer unchanged");
    for(auto it=sourceHashes.constBegin();it!=sourceHashes.constEnd();++it)require(shaGeometry(it.key())==it.value(),"source bytes preserved");
    if(!capture.isEmpty()){QFile f(tmp.filePath("native-proof.json"));require(f.open(QIODevice::WriteOnly),"proof");f.write(QJsonDocument(QJsonObject{{"before",before},{"after",after},{"receipt",receipt},{"job",j}}).toJson());}
    // An actual same-size/mtime source mutation reaches the fresh proof
    // after genuine observation; it cannot write the stale draft.
    for(const bool postHash:{false,true}){
    const auto mutablePath=tmp.filePath(postHash?"mutable-source-after.mov":"mutable-source-before.mov");require(QFile::copy(movie,mutablePath),"copy synthetic mutation fixture");
    studio->newProject(postHash?"geometry stale after hash":"geometry stale before hash");const auto stalePid=studio->projectId();
    studio->setActiveConnectionId("geom-loopback");studio->importBinUrls({QUrl::fromLocalFile(mutablePath)});
    waitFor([&]{return studio->assets().size()==1&&!studio->busy();},"mutable import");
    const auto staleBefore=db.get("documents",stalePid);
    const auto mutableId=staleBefore.value("assets").toArray().first().toObject().value("id").toString();
    const QString staleOwner=postHash?"制作一部小电影，尺寸180×320，适应画布，帧率20fps，氛围平静":"制作一部小电影，尺寸180×320，适应画布，帧率20fps";
    bool changed=false;
    ep.received=[&](const Capture&c,QTcpSocket*s){
        require(c.context.value("prompt")==staleOwner&&c.context.value("editingTargets").toObject().value("outputGeometry")==geometry,"stale proof actual provider");
        Loopback::answer(s,{{"reply","候选"},{"commands",QJsonArray{QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId",mutableId},{"inMs",0},{"durationMs",1600}}}}}}}});
    };
    const auto mutationConnection=QObject::connect(studio.get(),&Studio::jobsChanged,studio.get(),[&]{
        const auto live=jobFor(db,stalePid,staleOwner);
        if(changed||live.value("stage")!=(postHash?"execute":"geometry_source_proof")||live.value("status")!="running")return;
        changed=true;const QFileInfo beforeFile(mutablePath);const auto mtime=beforeFile.lastModified();const auto size=beforeFile.size();const auto digest=shaGeometry(mutablePath);
        QFile f(mutablePath);require(f.open(QIODevice::ReadWrite)&&f.seek(size/2),"actual edit source bytes");
        const auto byte=f.read(1);require(byte.size()==1&&f.seek(size/2),"mutation position");const char next=char(uchar(byte.at(0))^1);
        require(f.write(&next,1)==1&&f.flush()&&f.setFileTime(mtime,QFileDevice::FileModificationTime),"same-size and mtime mutation");f.close();
        require(QFileInfo(mutablePath).size()==size&&QFileInfo(mutablePath).lastModified()==mtime&&shaGeometry(mutablePath)!=digest,"actual changed contents same size/mtime");
    });
    require(studio->send(staleOwner),studio->error());waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,stalePid,staleOwner));},"actual stale terminal");
    const auto staleJob=jobFor(db,stalePid,staleOwner);
    require(ep.error.isEmpty()&&changed&&staleJob.value("status")!="completed"&&db.get("documents",stalePid)==staleBefore&&
        !db.hasRoundEdits(stalePid,staleJob.value("id").toString()),"actual stale bytes rejected before write");
    QObject::disconnect(mutationConnection);std::cout<<"PASS actual source mutation "<<(postHash?"after":"before")<<" hash, same size/mtime\n";
    }
    std::cout<<"PASS actual native owner geometry, fresh source SHA, zero invalid/late/cancel/peer/stale writes, exact transaction and cold output\n";
    // Genuine process interruption during the persisted worker stage.
    // No old permit is recreated after cold startup.
    QTemporaryDir coldRoot;require(coldRoot.isValid(),"cold root");
    QProcess child;auto env=QProcessEnvironment::systemEnvironment();env.insert("ANTCUT_GEOMETRY_HOST_CAPTURE",coldRoot.path());
    child.setProcessEnvironment(env);child.start(QCoreApplication::applicationFilePath(),{"--cold-seed"});
    require(child.waitForFinished(90000)&&child.exitStatus()==QProcess::NormalExit&&child.exitCode()==74,
        QStringLiteral("actual interrupted worker seed: ")+QString::fromUtf8(child.readAllStandardOutput()+child.readAllStandardError()));
    const auto dirs=QDir(coldRoot.path()).entryList({"geometry-host-*"},QDir::Dirs|QDir::NoDotAndDotDot);
    require(dirs.size()==1,"cold isolated fixture directory");const auto coldDbPath=QDir(coldRoot.path()).filePath(dirs.first()+"/store");
    Store coldDb(coldDbPath);QString coldPid,coldJobId;for(auto v:coldDb.list("documents")){
        const auto d=v.toObject();if(d.value("name")=="geometry current")coldPid=d.value("id").toString();
    }
    require(!coldPid.isEmpty(),"real cold project id");auto coldBefore=coldDb.get("documents",coldPid);
    for(auto v:coldDb.list("jobs")){const auto d=v.toObject();if(d.value("scope")==coldPid&&d.value("stage")=="geometry_source_proof")coldJobId=d.value("id").toString();}
    require(!coldJobId.isEmpty()&&coldBefore.value("clips").toArray().isEmpty(),"persisted actual worker stage with zero write");
    MediaEngine coldMedia;Studio coldStudio(coldDbPath,&coldMedia);coldStudio.openProject(coldPid);coldStudio.resumeAfterOpen();
    waitFor([&]{return terminal(coldDb.get("jobs",coldJobId));},"cold no permit terminal");
    require(coldDb.get("jobs",coldJobId).value("status")!="completed"&&
        ScopeEvidence::snapshotHash(coldDb.get("documents",coldPid))==ScopeEvidence::snapshotHash(coldBefore)&&
        !coldDb.hasRoundEdits(coldPid,coldJobId),"cold interruption cannot rehash and write");
    std::cout<<"PASS real process exit at geometry proof stage, no cold replay or saved receipt\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE"})qputenv(k,"0");
    qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");try{actual(QCoreApplication::arguments().contains("--cold-seed"));return 0;}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
