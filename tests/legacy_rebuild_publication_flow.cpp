// Independent added instrumentation around the unmodified public synthetic
// provider-rebuild test helpers. The original executable/oracle is unchanged.
// All data and HTTP are private synthetic fixtures and localhost only.
#define main registered_provider_rebuild_original_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacypublication.h"
#include <QCryptographicHash>
#include <memory>

namespace {
enum class StopAt { None, PausePublished, CancelBefore, ManualBefore, SourceBefore, ForeignBefore, SourceAfter };
QString digest(const QString&path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"fixture source hash");
    return QString::fromLatin1(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex());
}
QByteArray bytes(const QString&path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"fixture source bytes");return f.readAll();
}
void replaceSourceBytes(const QString&path,const QByteArray&content,const QDateTime&mtime){
    QFile f(path);require(f.open(QIODevice::ReadWrite|QIODevice::Truncate),"fixture source replacement");
    require(f.write(content)==content.size()&&f.flush()&&f.setFileTime(mtime,QFileDevice::FileModificationTime),"fixture source same-size/mtime replacement");
    f.close();
}
QJsonObject publicationReceipt(const Store&db,const QJsonObject&j){return db.get(LegacyPublication::receiptSpace,j.value("id").toString());}
void zeroPublic(const Store&db,const QJsonObject&j,const QJsonObject&expected,const QJsonObject&peer){
    const auto id=j.value("id").toString(),pid=expected.value("id").toString();
    require(!id.isEmpty()&&j.value("status")!="completed"&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(expected)&&
        ScopeEvidence::snapshotHash(db.get("documents",peer.value("id").toString()))==ScopeEvidence::snapshotHash(peer)&&
        !db.hasRoundEdits(pid,id)&&publicationReceipt(db,j).isEmpty()&&!db.applied(LegacyPublication::appliedKey(id)),
        "unexpected public edit or publication receipt");
    // The fixture reached the *actual* native scratch write, not merely
    // an early parse failure. Its private mechanism must not count public.
    const auto scratch=db.get("documents",id);
    require(scratch.value("internalTimelineDraft").toBool()&&db.hasRoundEdits(id,id)&&
        !LegacyPublication::stepLedger(db,j,id).isEmpty(),"stopped fixture did not reach actual private native write");
}
void independentProof(const Store&db,const QJsonObject&job,const QJsonObject&before,const QJsonObject&after,
                      const QString&blueId,const QJsonObject&peer){
    const auto id=job.value("id").toString(),pid=before.value("id").toString();
    const auto r=publicationReceipt(db,job),basis=db.get(LegacyPublication::basisSpace,id);
    const auto h=db.history(pid,1,false),u=db.undoEntries(pid,false,true);
    require(job.value("projectId")==pid&&job.value("scope")==pid&&job.value("timelineRebuildPublished").toBool()&&
        !job.value("timelineRebuildTarget").isString()&&db.get("documents",id).isEmpty()&&db.history(id,1,false).isEmpty()&&
        db.applied(LegacyPublication::appliedKey(id))&&db.hasRoundEdits(pid,id),"actual public save / discarded scratch");
    require(r.value("version")==1&&r.value("jobId")==id&&r.value("projectId")==pid&&r.value("turnId")==job.value("messageId")&&
        r.value("ownerHash")==ScopeEvidence::promptHash(job.value("prompt").toString())&&
        r.value("beforeRevision")==before.value("revision")&&r.value("afterRevision").toInteger()==before.value("revision").toInteger()+1&&
        r.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&r.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
        r.value("basisHash")==ScopeEvidence::snapshotHash(basis)&&r.value("afterRevision")==after.value("revision"),"receipt exact before + actual public result");
    require(h.size()==1&&u.size()==1&&h.first().toObject().value("actor")=="AI"&&h.first().toObject().value("roundId")==id&&
        !h.first().toObject().value("undone").toBool()&&h.first().toObject().value("seq")==r.value("publicHistorySeq")&&
        u.first().toObject().value("seq")==r.value("publicHistorySeq"),"exact one native public undo entry");
    const auto patch=u.first().toObject().value("patch").toArray();
    auto inverse=after,forward=before;
    require(!patch.isEmpty()&&Edit::replay(inverse,patch,true)==0&&Edit::replay(forward,patch,false)==0&&
        ScopeEvidence::semanticHash(inverse)==ScopeEvidence::semanticHash(before)&&
        ScopeEvidence::semanticHash(forward)==ScopeEvidence::semanticHash(after),"actual full inverse and forward public document replay");
    const auto clips=after.value("clips").toArray();
    require(clips.size()==1&&clips.first().toObject().value("assetId")==blueId&&clips.first().toObject().value("inMs")==500&&
        clips.first().toObject().value("durationMs")==1400&&after.value("assets")==before.value("assets")&&
        after.value("markers").toArray().isEmpty()&&after.value("name")==before.value("name"),"actual public selection / asset order / native geometry");
    require(ScopeEvidence::snapshotHash(db.get("documents",peer.value("id").toString()))==ScopeEvidence::snapshotHash(peer),"peer document changed");
    const auto scratch=r.value("scratch").toObject();
    const auto steps=scratch.value("steps").toArray(),observed=scratch.value("observedSources").toArray();
    require(!steps.isEmpty()&&!scratch.value("nativePatches").toArray().isEmpty()&&observed.size()==2&&
        scratch.value("scratchId")==id&&r.value("sourceStampMode")=="canonical_size_mtime_metadata_change","actual scratch and observed source data receipt");
    for(auto v:steps){
        const auto sid=v.toObject().value("stepId").toString(),step=id+"/"+sid;
        require(db.applied(step)&&db.applied("delta/"+id+"/"+step)&&!db.applied("delta/"+pid+"/"+step),"must not fabricate public step delta");
    }
    require(LegacyPublication::current(db,job),"retained current proof");
    std::cout<<"PUBLICATION_ACTUAL jid="<<id.toStdString()<<" public_revision="<<after.value("revision").toInteger()
        <<" scratch_revision="<<scratch.value("revision").toInteger()<<" public_seq="<<r.value("publicHistorySeq").toInteger()
        <<" source_refs="<<observed.size()<<" current_proof=1 native_inverse_forward=1 no_fake_public_delta=1"<<std::endl;
}
struct Scenario {
    QString owner;
    StopAt stop=StopAt::None;
    QJsonObject before,expected,peer;
    bool stopped=false,published=false;
    int plan=0,verify=0,review=0;
    QString hookError;
    QJsonObject jobAtPublication;
};
class NativeFixture {
public:
    QTemporaryDir tmp;
    QString root,red,blue,peerPath,pid,peerId,blueId;
    QByteArray originalBlue;
    QDateTime originalBlueMtime;
    QStringList sourceHashes;
    Loopback ep;
    std::unique_ptr<MediaEngine> media;
    std::unique_ptr<Studio> studio;
    std::unique_ptr<Store> db;
    Scenario *scenario=nullptr;
    NativeFixture():tmp(qEnvironmentVariable("ANTCUT_LEGACY_PUBLICATION_OUTPUT").isEmpty()?QDir::tempPath()+"/antcut-rebuild-proof-XXXXXX":
            QDir(qEnvironmentVariable("ANTCUT_LEGACY_PUBLICATION_OUTPUT")).filePath("synthetic-XXXXXX")){
        require(tmp.isValid(),"isolated synthetic fixture");
        if(!qEnvironmentVariable("ANTCUT_LEGACY_PUBLICATION_OUTPUT").isEmpty())tmp.setAutoRemove(false);
        std::cout<<"SYNTHETIC_FIXTURE "<<tmp.path().toStdString()<<std::endl;
        root=tmp.filePath("store");
        red=video(tmp,"recut-amber-red.mp4","red");blue=video(tmp,"recut-cool-blue.mp4","blue");
        peerPath=video(tmp,"recut-peer-green.mp4","green");
        originalBlue=bytes(blue);originalBlueMtime=QFileInfo(blue).lastModified();
        for(auto p:{red,blue,peerPath})sourceHashes.append(digest(p));
        open(false);
        require(studio->saveConnection({{"id","publication-loopback"},{"name","Private publication fixture"},{"kind","api"},{"model","mimo-fixture"},
            {"vision",true},{"visionModel","mimo-fixture"},{"endpoint",ep.url()}}),studio->error());
        studio->newProject("Synthetic unrelated peer");peerId=studio->projectId();
        studio->importUrls({QUrl::fromLocalFile(peerPath)});
        waitFor([&]{return studio->timelineClips().size()==1;},"peer real import");
        studio->newProject("Synthetic publication fixture");pid=studio->projectId();
        studio->importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
        waitFor([&]{return studio->timelineClips().size()==2;},"two real source imports");
        studio->perform("subtitle",{{"text","Synthetic prior caption"},{"startMs",250},{"durationMs",600}});
        studio->perform("addMarker",{{"atMs",200},{"name","Synthetic prior marker"}});
        for(auto v:db->get("documents",pid).value("assets").toArray())
            if(QFileInfo(v.toObject().value("path").toString()).canonicalFilePath()==QFileInfo(blue).canonicalFilePath())blueId=v.toObject().value("id").toString();
        require(!blueId.isEmpty(),"actual blue source ID");
        studio->setActiveConnectionId("publication-loopback");
        ep.received=[this](const Capture&c,QTcpSocket*s){handle(c,s);};
    }
    ~NativeFixture(){close();}
    void close(){scenario=nullptr;studio.reset();media.reset();db.reset();}
    void open(bool resume=true){
        media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(root,media.get());db=std::make_unique<Store>(root);
        if(!pid.isEmpty())studio->openProject(pid);
        QObject::connect(studio.get(),&Studio::projectChanged,studio.get(),[this]{onPublished();});
        QObject::connect(studio.get(),&Studio::jobsChanged,studio.get(),[this]{beforePublish();});
        if(resume){studio->resumeAfterOpen();studio->setActiveConnectionId("publication-loopback");}
    }
    void alterSource(){
        auto changed=originalBlue;require(changed.size()>100,"tiny source fixture");
        changed[changed.size()-1]=char(uchar(changed.at(changed.size()-1))^1);
        const auto old=analysisFileSignature(blue);
        QThread::msleep(10);
        replaceSourceBytes(blue,changed,originalBlueMtime);
        require(QFileInfo(blue).size()==originalBlue.size()&&QFileInfo(blue).lastModified()==originalBlueMtime&&
            digest(blue)!=sourceHashes.at(1)&&analysisFileSignature(blue)!=old,"same-size/mtime real source byte+metadata change");
    }
    void restoreSource(){
        replaceSourceBytes(blue,originalBlue,originalBlueMtime);
        require(digest(blue)==sourceHashes.at(1),"synthetic source restored");
    }
    void onPublished(){
        if(!scenario||scenario->published)return;
        const auto j=jobFor(*db,pid,scenario->owner);
        if(j.value("stage")!="legacy_published"||j.value("status")!="running")return;
        scenario->published=true;scenario->jobAtPublication=j;
        try{
            const auto after=db->get("documents",pid);
            independentProof(*db,j,scenario->before,after,blueId,scenario->peer);
            if(scenario->stop==StopAt::PausePublished)studio->stopTask();
            if(scenario->stop==StopAt::SourceAfter)alterSource();
        }catch(const std::exception&e){scenario->hookError=QString::fromUtf8(e.what());}
    }
    void beforePublish(){
        if(!scenario||scenario->stopped||scenario->stop==StopAt::None||scenario->stop==StopAt::PausePublished||scenario->stop==StopAt::SourceAfter)return;
        auto j=jobFor(*db,pid,scenario->owner);const auto id=j.value("id").toString();
        if(j.value("stage")!="execute"||j.value("status")!="running"||j.value("timelineRebuildTarget")!=pid||
           j.value("completionReport").toString().isEmpty()||j.value("index").toInt(-1)!=j.value("commands").toArray().size()||
           j.value("verifiedRevision")!=db->get("documents",id).value("revision"))return;
        scenario->stopped=true;
        try{
            require(!LegacyPublication::stepLedger(*db,j,id).isEmpty()&&db->hasRoundEdits(id,id)&&
                publicationReceipt(*db,j).isEmpty()&&!db->hasRoundEdits(pid,id),"actual final scratch before-publication hook");
            switch(scenario->stop){
                case StopAt::CancelBefore:studio->cancelJob(id);break;
                case StopAt::SourceBefore:alterSource();break;
                case StopAt::ManualBefore:{
                    // A competing native Store transaction is deliberate,
                    // synthetic, and not a simulated user UI click. Its
                    // native patch/history must survive the failed recut.
                    auto after=scenario->before;
                    const auto label=Edit::applyTimelineAction(after,"addMarker",{{"atMs",700},{"name","Competing native manual edit"}});
                    require(!label.isEmpty(),"native marker helper");Edit::updateFrameRate(after);
                    const auto patch=Edit::diff(scenario->before,after);
                    require(!patch.isEmpty(),"competing native delta");
                    after["revision"]=scenario->before.value("revision").toInteger()+1;after["updatedAt"]=nowISO();
                    db->transaction([&]{db->saveDocument(after);db->record(pid,"用户",label,{},patch);});
                    scenario->expected=db->get("documents",pid);break;}
                case StopAt::ForeignBefore:
                    j["timelineRebuildTarget"]=peerId;db->put("jobs",id,j);break;
                default:break;
            }
        }catch(const std::exception&e){scenario->hookError=QString::fromUtf8(e.what());}
    }
    void handle(const Capture&c,QTcpSocket*s){
        require(scenario!=nullptr,"unexpected late provider call");
        auto &sc=*scenario;
        require(ScopeEvidence::snapshotHash(db->get("documents",pid))==ScopeEvidence::snapshotHash(sc.before),"public write before provider completion");
        require(!containsPrivate(c.context)&&!c.rawBody.contains("legacyPublicationBasisHash")&&!c.rawBody.contains("legacyRebuildPublication")&&
            !c.rawBody.contains(root.toUtf8())&&!c.rawBody.contains(peerId.toUtf8()),"private receipt or peer context in HTTP");
        if(c.context.value("prompt").isString()){
            require(c.context.value("prompt")==sc.owner&&c.context.value("timelineRebuild").toBool(),"wrong actual recut owner");
            const auto p=c.context.value("project").toObject();const auto clips=p.value("clips").toArray();
            require(p.value("id")!=pid&&p.value("id")!=peerId,"provider not private scratch");
            if(c.context.value("executionMode")=="verify"){
                ++sc.verify;require(clips.size()==1&&clips.first().toObject().value("assetId")==blueId&&
                    clips.first().toObject().value("durationMs")==1400,"real saved scratch verifier");
                Loopback::answer(s,{{"reply","实际 scratch 选片核对"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","已核对实际镜头"}}}});return;
            }
            ++sc.plan;require(clips.isEmpty(),"old public clips exposed in scratch planner");
            bool hasBlue=false;for(auto v:c.context.value("analysis").toArray())
                if(v.toObject().value("assetId")==blueId)hasBlue=true;
            require(hasBlue,"actual blue observation not present");
            Loopback::answer(s,{{"reply","按实测蓝色镜头重新剪辑"},{"commands",QJsonArray{QJsonObject{{"type","assembleVideo"},
                {"segments",QJsonArray{QJsonObject{{"assetId",blueId},{"inMs",500},{"durationMs",1400}}}}}}}});return;
        }
        if(c.context.value("timeline").isObject()&&c.context.value("technicalReview").isObject()){
            ++sc.review;bool seen=false;for(auto img:c.images)seen|=colorFraction(img,true)>.3;
            require(seen,"actual selected source review image");
            Loopback::answer(s,{{"approved",true},{"summary","实际画面通过"},{"fix",""}});return;
        }
        require(!c.images.isEmpty(),"actual visual observation needed");QJsonArray desc;
        for(auto img:c.images){
            if(colorFraction(img,true)>.7)desc.append("实测蓝色画面");
            else if(colorFraction(img,false)>.7)desc.append("实测红色画面");
            else require(false,"foreign/unknown source image");
        }
        Loopback::answer(s,{{"descriptions",desc}});
    }
    QJsonObject turn(Scenario&sc,const QString&owner,StopAt stop=StopAt::None){
        sc={};sc.owner=owner;sc.stop=stop;sc.before=db->get("documents",pid);sc.expected=sc.before;sc.peer=db->get("documents",peerId);
        scenario=&sc;ep.error.clear();require(ProviderRebuild::ownerPurpose(owner),"self-authored full recut grammar");
        require(studio->send(owner),studio->error());
        waitFor([&]{return !ep.error.isEmpty()||!sc.hookError.isEmpty()||terminal(jobFor(*db,pid,owner));},"actual legacy publication terminal",120000);
        require(ep.error.isEmpty(),ep.error);require(sc.hookError.isEmpty(),sc.hookError);
        const auto j=jobFor(*db,pid,owner);scenario=nullptr;
        std::cout<<"PUBLICATION_TERMINAL status="<<j.value("status").toString().toStdString()<<" error="<<j.value("error").toString().toStdString()
            <<" prehook="<<sc.stopped<<" publichook="<<sc.published<<" plan="<<sc.plan<<" verify="<<sc.verify<<" review="<<sc.review<<std::endl;
        require(sc.plan==1&&sc.verify>=1&&sc.review>=1,"fixture must use real provider plan/verify/review");
        return j;
    }
    void assertSources(){int i=0;for(auto p:{red,blue,peerPath})require(digest(p)==sourceHashes.at(i++),"unexpected original source byte modification");}
};

void runPublication(){
    NativeFixture f;Scenario r0;
    // Same existing registered positive utterance, separately instrumented;
    // prior original oracle remains untouched and is run as its own target.
    auto j=f.turn(r0,"清空现有时间线，用全部原片重新剪成一部蓝色主题短片，不导出。");
    auto after=f.db->get("documents",f.pid);
    require(j.value("status")=="completed"&&j.value("outcomeVerified").toBool()&&r0.published,"R0 actual public completion");
    independentProof(*f.db,j,r0.before,after,f.blueId,r0.peer);f.assertSources();
    const auto output=f.tmp.filePath("publication-rendered.mp4");
    f.studio->exportTo(QUrl::fromLocalFile(output));waitFor([&]{return QFileInfo(output).size()>0&&!f.media->exporting();},"native public export");
    checkImageExport(output);
    // A new model/result-like bool does not authenticate an actual save.
    const auto receipt=publicationReceipt(*f.db,j);const auto jid=j.value("id").toString();
    f.db->erase(LegacyPublication::receiptSpace,jid);
    require(!LegacyPublication::current(*f.db,j),"published/verified booleans without receipt");
    f.db->put(LegacyPublication::receiptSpace,jid,receipt);
    auto wrong=j;wrong["projectId"]=f.peerId;wrong["scope"]=f.peerId;
    require(!LegacyPublication::current(*f.db,wrong),"cross-project receipt reuse");
    auto wrongReceipt=receipt;wrongReceipt["publicPatchHash"]=QString(64,'0');f.db->put(LegacyPublication::receiptSpace,jid,wrongReceipt);
    require(!LegacyPublication::current(*f.db,j),"wrong public patch hash");f.db->put(LegacyPublication::receiptSpace,jid,receipt);
    // Real user undo and redo restore exact full semantic document, not
    // just row count; the receipt cannot be reused as fresh edit authority.
    f.studio->undoRound();require(ScopeEvidence::semanticHash(f.db->get("documents",f.pid))==ScopeEvidence::semanticHash(r0.before)&&
         !LegacyPublication::current(*f.db,j),"native undo exact / receipt no new authorization");
    f.studio->redo();require(ScopeEvidence::semanticHash(f.db->get("documents",f.pid))==ScopeEvidence::semanticHash(after)&&
         !LegacyPublication::current(*f.db,j),"native redo exact / new revision cannot reuse");
    f.studio->undoRound();f.assertSources();

    // Published transaction survived a real user stop with no terminal
    // completion. Close and reopen the same actual DB; no plan replay.
    Scenario cold;
    j=f.turn(cold,"清空当前时间线，拿这些原片重新剪成一部色彩短片，不导出。",StopAt::PausePublished);
    require(j.value("status")=="paused"&&j.value("outcomePartial").toBool()&&cold.published,"real stop after native public publication");
    const auto coldId=j.value("id").toString();const auto coldSaved=f.db->get("documents",f.pid);
    const auto coldReceipt=publicationReceipt(*f.db,j);
    independentProof(*f.db,j,cold.before,coldSaved,f.blueId,cold.peer);
    const auto posts=f.ep.posts.size();f.close();f.open();
    // On actual cold native retry, missing receipt cannot replay a plan.
    f.db->erase(LegacyPublication::receiptSpace,coldId);f.studio->retryJob(coldId);
    require(f.db->get("jobs",coldId).value("status")=="paused"&&f.ep.posts.size()==posts&&
        ScopeEvidence::snapshotHash(f.db->get("documents",f.pid))==ScopeEvidence::snapshotHash(coldSaved),"cold missing receipt no replay");
    f.db->put(LegacyPublication::receiptSpace,coldId,coldReceipt);f.studio->clearError();f.studio->retryJob(coldId);
    waitFor([&]{return terminal(f.db->get("jobs",coldId))&&f.db->get("jobs",coldId).value("status")!="paused";},"actual cold finalization");
    j=f.db->get("jobs",coldId);
    require(j.value("status")=="completed"&&j.value("outcomeVerified").toBool()&&f.ep.posts.size()==posts&&
        ScopeEvidence::snapshotHash(f.db->get("documents",f.pid))==ScopeEvidence::snapshotHash(coldSaved),"cold receipt-only finalization");
    independentProof(*f.db,j,cold.before,coldSaved,f.blueId,cold.peer);
    f.studio->undoRound();require(ScopeEvidence::semanticHash(f.db->get("documents",f.pid))==ScopeEvidence::semanticHash(cold.before),"cold single undo exact");

    Scenario cancel;
    j=f.turn(cancel,"清空当前时间线，用这些原片重新剪成一部镜头短片，不导出。",StopAt::CancelBefore);
    require(cancel.stopped&&j.value("status")=="cancelled"&&!cancel.published,"actual final scratch cancellation");
    zeroPublic(*f.db,j,cancel.expected,cancel.peer);
    QCoreApplication::processEvents(QEventLoop::AllEvents,50);zeroPublic(*f.db,j,cancel.expected,cancel.peer);
    f.assertSources();

    Scenario foreign;
    j=f.turn(foreign,"清空现有时间线，用这些原片重新剪成一部视觉短片，不导出。",StopAt::ForeignBefore);
    require(foreign.stopped&&!foreign.published&&j.value("status")=="failed","late synthetic route tampering rejected");
    zeroPublic(*f.db,j,foreign.expected,foreign.peer);

    Scenario manual;
    j=f.turn(manual,"清空当前时间线，用全部原片重新剪成一部素材短片，不导出。",StopAt::ManualBefore);
    require(manual.stopped&&!manual.published&&j.value("status")=="failed","late actual competing native Store delta rejected");
    zeroPublic(*f.db,j,manual.expected,manual.peer);f.studio->openProject(f.pid);
    f.studio->undo();require(ScopeEvidence::semanticHash(f.db->get("documents",f.pid))==ScopeEvidence::semanticHash(manual.before),"manual native delta remains independently undoable");

    Scenario drift;
    j=f.turn(drift,"清空原有时间线，用这些原片重新剪成一部简洁短片，不导出。",StopAt::SourceBefore);
    require(drift.stopped&&!drift.published&&j.value("status")=="failed","late same size/mtime source change rejected");
    zeroPublic(*f.db,j,drift.expected,drift.peer);f.restoreSource();f.assertSources();

    Scenario late;
    j=f.turn(late,"清空当前时间线，用原片重新剪成一部蓝色短片，不导出。",StopAt::SourceAfter);
    require(late.published&&j.value("status")=="failed"&&j.value("outcomePartial").toBool()&&!j.value("outcomeVerified").toBool()&&
        f.db->hasRoundEdits(f.pid,j.value("id").toString())&&!publicationReceipt(*f.db,j).isEmpty(),"source drift after publication reports actual saved partial, no false complete");
    const auto savedAfter=f.db->get("documents",f.pid);
    require(publicationReceipt(*f.db,j).value("afterHash")==ScopeEvidence::snapshotHash(savedAfter),"actual public save retained on late drift");
    require(!LegacyPublication::current(*f.db,j),"changed source cannot reverify publication");
    f.restoreSource();f.assertSources();
    f.studio->undoRound();require(ScopeEvidence::semanticHash(f.db->get("documents",f.pid))==ScopeEvidence::semanticHash(late.before),"late saved partial native undo exact");
    std::cout<<"LEGACY_PUBLICATION_NATIVE PASS R0, cold, cancel, foreign, real native competing edit, source pre/post drift, full native undo/redo/export"<<std::endl;
}
// Exact old-runtime cold migration fixture. The input DBs are actual
// read-only SQLite snapshots captured by an external instrumented *old*
// executable at the two running states, never reconstructed histories.
// Clone the DB and set only its private test endpoint to observe any POST.
void runOldCold(const QString&snapshot,bool wasPublished){
    const auto output=qEnvironmentVariable("ANTCUT_LEGACY_PUBLICATION_OUTPUT");
    QTemporaryDir tmp(output.isEmpty()?QDir::tempPath()+"/antcut-legacy-cold-XXXXXX":
        QDir(output).filePath("old-cold-XXXXXX"));
    require(tmp.isValid(),"old cold test clone");if(!output.isEmpty())tmp.setAutoRemove(false);
    const auto root=tmp.filePath("store");require(QDir().mkpath(root)&&
        QFile::copy(snapshot,QDir(root).filePath("library.sqlite3")),"old native SQLite snapshot clone");
    const auto snapshotHash=digest(snapshot);
    Store db(root);QJsonObject old;
    for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(j.value("status")!="running"||!j.value("timelineRebuild").toBool()||j.contains("creativeIntentKey"))continue;
        require(old.isEmpty(),"unexpected multiple old rebuild jobs");old=j;
    }
    const auto id=old.value("id").toString(),pid=old.value("scope").toString();
    require(!id.isEmpty()&&!pid.isEmpty()&&old.value("stage")=="execute"&&
        old.value("timelineRebuildPublished").toBool()==wasPublished&&!old.contains("legacyPublicationBasisHash")&&
        db.get(LegacyPublication::basisSpace,id).isEmpty()&&db.get(LegacyPublication::receiptSpace,id).isEmpty()&&
        !db.applied(LegacyPublication::appliedKey(id)),"actual old pre-receipt running state");
    const auto publicBefore=db.get("documents",pid),scratchBefore=db.get("documents",id);
    const auto publicHistory=db.history(pid,30,false),scratchHistory=db.history(id,30,false);
    const auto pubUndo=db.undoEntries(pid,false,true),scratchUndo=db.undoEntries(id,false,true);
    const auto steps=LegacyPublication::stepLedger(db,old,id);
    require(!steps.isEmpty()&&db.hasRoundEdits(pid,id)==wasPublished&&
        db.hasRoundEdits(id,id)==!wasPublished&&scratchBefore.isEmpty()==wasPublished,"actual old native round/scratch state");
    QJsonObject sourceDigests;
    for(auto entry:old.value("analysis").toArray()){
        const auto r=entry.toObject();const auto path=r.value("path").toString();
        if(!QFileInfo(path).isFile())continue;
        const auto sha=digest(path);require(sha==r.value("contentId"),"actual old source digest");
        sourceDigests[path]=sha;
    }
    require(sourceDigests.size()==2,"two actual original source byte identities");
    Loopback ep;ep.received=[](const Capture&,QTcpSocket*){require(false,"old cold rebuild must not POST");};
    const auto cid=old.value("connectionId").toString();auto connection=db.get("connections",cid);
    require(connection.value("kind")=="api","old synthetic provider connection");
    connection["endpoint"]=ep.url();db.put("connections",cid,connection);
    // No owner, job command, source or history field has been changed.
    MediaEngine media;Studio studio(root,&media);studio.openProject(pid);studio.resumeAfterOpen();
    waitFor([&]{return terminal(db.get("jobs",id))&&db.get("jobs",id).value("status")!="paused";},"actual old cold stop",30000);
    const auto stopped=db.get("jobs",id);
    require(stopped.value("status")=="failed"&&stopped.value("outcomeNotVerified").toBool()&&
        !stopped.value("outcomeVerified").toBool()&&stopped.value("outcomePartial").toBool()==wasPublished&&
        ep.posts.isEmpty()&&ep.error.isEmpty(),
        "old cold state false completion, public-claim error or new POST");
    if(!wasPublished)require(stopped.value("error")==QStringLiteral("旧重剪记录待核对，请重新发起。"),"unstamped old scratch did not stop at first advance");
    require(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(publicBefore)&&
        ScopeEvidence::snapshotHash(db.get("documents",id))==ScopeEvidence::snapshotHash(scratchBefore)&&
        db.history(pid,30,false)==publicHistory&&db.history(id,30,false)==scratchHistory&&
        db.undoEntries(pid,false,true)==pubUndo&&db.undoEntries(id,false,true)==scratchUndo&&
        LegacyPublication::stepLedger(db,stopped,id)==steps&&db.get(LegacyPublication::basisSpace,id).isEmpty()&&
        db.get(LegacyPublication::receiptSpace,id).isEmpty()&&!db.applied(LegacyPublication::appliedKey(id)),
        "old cold mutated native history or minted retrospective receipt");
    for(auto v:steps){
        const auto sid=v.toObject().value("stepId").toString();
        require(!db.applied("delta/"+pid+"/"+id+"/"+sid),"never fabricate public step delta on recovery");
    }
    for(auto it=sourceDigests.constBegin();it!=sourceDigests.constEnd();++it)
        require(digest(it.key())==it.value(),"old cold original source bytes changed");
    require(digest(snapshot)==snapshotHash,"sealed old snapshot changed");
    std::cout<<"OLD_COLD_ACTUAL published="<<wasPublished<<" public_round="<<db.hasRoundEdits(pid,id)
        <<" private_round="<<db.hasRoundEdits(id,id)<<" posts="<<ep.posts.size()
        <<" public_unchanged=1 scratch_unchanged=1 history_unchanged=1 source_bytes_exact=1 partial="
        <<stopped.value("outcomePartial").toBool()<<" error="<<stopped.value("error").toString().toStdString()
        <<" clone="<<tmp.path().toStdString()<<std::endl;
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE"})
        qputenv(k,"0");
    try{
        const auto args=app.arguments();
        if(args.size()==4&&args.at(1)=="--old-cold"){
            runOldCold(args.at(2),false);runOldCold(args.at(3),true);
        }else runPublication();
        return 0;
    }
    catch(const std::exception&e){std::cerr<<"legacy publication native: "<<e.what()<<"\n";return 1;}
}
