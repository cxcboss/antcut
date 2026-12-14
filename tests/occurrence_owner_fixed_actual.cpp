// Independent source-only test. When executed, generate a real synthetic
// video, use genuine full held source-byte proof and actual SQLite native
// commit/receipt/history. No provider and no user's file. This fixture does
// not pretend to be the separate Studio UI route/cancellation test.
#include "legacycompoundcommit.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QProcess>
#include <QStandardPaths>
#include <QFile>
#include <QDir>
#include <cstdio>
namespace {
using namespace LegacyCompoundCommit;
void capture(const QString&path,const QJsonObject&o){QFile f(path);const auto b=QJsonDocument(o).toJson(QJsonDocument::Indented);if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly)||f.write(b)!=b.size())throw std::runtime_error("actual isolated capture");}
bool check(bool ok,const char*tag){if(!ok)std::fprintf(stderr,"FAIL %s\n",tag);return ok;}
QString hashFile(const QString&path){
    QFile file(path);if(!file.open(QIODevice::ReadOnly))return {};
    return QString::fromLatin1(QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256).toHex());
}
bool makeMedia(const QString&ffmpeg,const QString&path){
    QProcess p;p.start(ffmpeg,{"-v","error","-y","-f","lavfi","-i","color=c=blue:s=96x64:r=25",
                              "-t","4","-c:v","mpeg4","-pix_fmt","yuv420p","-an",path});
    if(!p.waitForStarted(10000))return false;
    if(!p.waitForFinished(30000)){p.kill();p.waitForFinished();return false;}
    return p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0&&QFileInfo(path).size()>0;
}
const QString prompt=QStringLiteral("把当前时间线上4秒到6秒的主轨视频从开头剪掉0.5秒，保持起点不变，不移动其他片段");
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    using namespace LegacyCompoundCommit;
    // Pure owner grammar controls. The direct AST is not source authority.
    const auto ast=OccurrenceOwner::parse(prompt);
    if(!check(ast.valid&&ast.timeline.start==4000&&ast.timeline.end==6000&&
              ast.edge==OccurrenceEditPrep::Edge::Head&&ast.cut==500,"exact-owner-ast"))return 1;
    const auto tail=OccurrenceOwner::parse(QStringLiteral("当前时间线4秒到6秒的主画面片段末尾裁去250毫秒，保持时间线起点不变，其他片段保持不变"));
    bool ok=check(tail.valid&&tail.edge==OccurrenceEditPrep::Edge::Tail&&tail.cut==250,"exact-tail");
    const auto shared=OccurrenceOwner::parse(QStringLiteral("把当前时间线4到6秒的主轨视频开头剪去半秒，保持起点不变，不进行波纹移动"));
    ok &= check(shared.valid&&shared.timeline.start==4000&&shared.timeline.end==6000&&shared.cut==500,"shared-time-unit");
    const QString unknown=QStringLiteral("把当前时间线4秒到6秒的字幕从开头剪掉0.5秒，保持起点不变，不移动其他片段");
    ok &= check(OccurrenceOwner::attempt(unknown)&&!OccurrenceOwner::parse(unknown).valid,"unknown-role-claimed");
    const QString ripple=QStringLiteral("把当前时间线4秒到6秒的主轨视频开头剪掉0.5秒，其他片段前移");
    ok &= check(OccurrenceOwner::attempt(ripple)&&!OccurrenceOwner::parse(ripple).valid,"ripple-not-authorized");
    ok &= check(!OccurrenceOwner::attempt(QStringLiteral("把第二段视频剪短1秒")),"unrelated-ordinary");
    ok &= check(!OccurrenceOwner::attempt(QStringLiteral("原片4秒到6秒从开头剪掉0.5秒")),"source-clock-not-timeline");
    ok &= check(!OccurrenceOwner::parse(QStringLiteral("如果把时间线4秒到6秒的主轨视频开头剪掉0.5秒")).valid,"conditional");
    if(!ok)return 1;
    const auto ffmpeg=argc>1?QString::fromLocal8Bit(argv[1]):QStandardPaths::findExecutable("ffmpeg");
    const auto captureRoot=qEnvironmentVariable("ANTCUT_OCCURRENCE_OWNER_CAPTURE");
    if(!check(!captureRoot.isEmpty()&&QDir().mkpath(captureRoot),"actual capture root"))return 1;
    QTemporaryDir temp(QDir(captureRoot).filePath("occurrence-XXXXXX"));if(!check(temp.isValid()&&!ffmpeg.isEmpty(),"fixture-prerequisite"))return 1;temp.setAutoRemove(false);
    const QString media=temp.filePath("actual.mp4"),state=temp.filePath("state");
    if(!check(makeMedia(ffmpeg,media),"actual-synthetic-media"))return 1;
    const auto digest=hashFile(media);
    const auto canonical=QFileInfo(media).canonicalFilePath();
    auto doc=Edit::newDocument("Occurrence fixture");
    const auto pid=doc.value("id").toString(),aid=newId(),first=newId(),second=newId(),turn=newId(),jid=newId();
    const QJsonObject asset{{"id",aid},{"kind","video"},{"path",canonical},{"name","actual.mp4"},
        {"imported",true},{"size",QFileInfo(media).size()},{"contentId",digest},{"contentSignature",analysisFileSignature(canonical)},
        {"durationMs",4000},{"width",96},{"height",64},{"fps",25},{"hasAudio",false}};
    const QJsonObject row1{{"id",first},{"assetId",aid},{"track","video"},{"videoLane",""},{"startMs",0},
        {"inMs",1000},{"durationMs",2000},{"speed",1},{"sourceDurationMs",2000}};
    auto row2=row1;row2["id"]=second;row2["startMs"]=4000;
    const QJsonObject caption{{"id",newId()},{"track","subtitle"},{"startMs",0},{"durationMs",6000},{"text","Keep exact text"}};
    doc["assets"]=QJsonArray{asset};doc["clips"]=QJsonArray{row1,row2,caption};doc["fps"]=25;
    qputenv("ANTCUT_LEGACY_COMPOUND_ENABLE","1");qunsetenv("ANTCUT_OCCURRENCE_OWNER_FIXED_ENABLE");
    ok &= check(OccurrenceOwner::compile(doc,prompt,turn).isEmpty(),"default-off");
    qputenv("ANTCUT_OCCURRENCE_OWNER_FIXED_ENABLE","1");
    const auto cert=OccurrenceOwner::compile(doc,prompt,turn);
    if(!check(!cert.isEmpty(),"compile-current-occurrence"))return 1;
    const auto command=cert.value("steps").toArray().first().toObject().value("command").toObject();
    const auto candidate=QJsonArray{command};
    ok &= check(command==QJsonObject{{"type","trim"},{"clipId",second},{"inMs",1500},{"durationMs",1500}},"native-target-and-geometry");
    ok &= check(LegacyCompound::current(cert,doc,prompt,turn)&&LegacyCompound::stepCount(cert),"current-kind");
    auto old=cert;old["kind"]="exact_disjoint_fixed_placement";
    ok &= check(!LegacyCompound::stepCount(old)&&!LegacyCompound::current(old,doc,prompt,turn),"existing-minimum-two");
    auto narrow=prompt;narrow.replace("4秒到6秒","4秒到5秒");
    ok &= check(OccurrenceOwner::attempt(narrow)&&OccurrenceOwner::compile(doc,narrow,turn).isEmpty(),"not-whole-occurrence");
    auto ambiguous=doc;auto twin=row2;twin["id"]=newId();ambiguous["clips"]=QJsonArray{row1,row2,twin,caption};
    ok &= check(OccurrenceOwner::compile(ambiguous,prompt,turn).isEmpty(),"duplicate-occurrence-ambiguous");
    auto wrong=command;wrong["clipId"]=first;
    ok &= check(!LegacyCompound::candidateMatches(cert,doc,QJsonArray{wrong}),"same-source-wrong-instance");
    QJsonObject saved;
    {
        Store store(state);store.saveDocument(doc);
        const auto route=ProjectRoute::resolve(prompt,pid,store.list("projects"));
        if(!check(route.state==ProjectRoute::State::Active&&route.target==pid&&route.effective==prompt,"current-project-route"))return 1;
        const auto routeCert=ProjectRoute::certificate(route,pid,turn,prompt,doc);
        const QJsonObject owner{{"id",turn},{"role","user"},{"text",prompt},{"status","running"},
                                {"ownerProjectRoute",routeCert},{grantKey,cert}};
        const QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",turn},{"prompt",prompt},
            {"status","running"},{"stage","compound_prepare"},{"requiresTimelineEdit",true},
            {"authorityMode","local_exact_occurrence_fixed"},{"ownerProjectRoute",routeCert},{grantKey,cert},
            {"commands",QJsonArray{}},{"wantsExport",false}};
        store.put("chat/"+pid,turn,owner);store.put("jobs",jid,job);
        const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
        const auto held=HeldSources::prepare(doc,cert,prompt,turn,monitor);
        if(!check(held.current(doc,cert)&&held.proofHash().size()==64,"actual-held-video-bytes"))return 1;
        const auto live=[&]{return !monitor->cancelled.load();};
        auto stale=doc;stale["revision"]=1;store.saveDocument(stale);
        ok &= check(commit(store,pid,jid,cert,candidate,held,live).status==Status::Rejected&&
            store.get("documents",pid)==stale&&!store.hasRoundEdits(pid,jid),"stale-revision-no-write");
        store.saveDocument(doc);
        ok &= check(commit(store,pid,jid,cert,QJsonArray{wrong},held,live).status==Status::Rejected&&
            store.get("documents",pid)==doc&&!store.hasRoundEdits(pid,jid),"wrong-occurrence-no-write");
        const auto canceledMonitor=std::make_shared<ProposalSourceProof::Monitor>();
        const auto canceled=HeldSources::prepare(doc,cert,prompt,turn,canceledMonitor);
        if(!check(canceled.current(doc,cert),"actual-held-before-cancel"))return 1;
        canceledMonitor->cancelled.store(true);
        ok &= check(commit(store,pid,jid,cert,candidate,canceled,[]{return true;}).status==Status::Rejected&&
            store.get("documents",pid)==doc&&!store.hasRoundEdits(pid,jid),"cancel-no-write");
        const auto outcome=commit(store,pid,jid,cert,candidate,held,live);
        if(!check(outcome.status==Status::Committed&&committed(store,store.get("jobs",jid)),"actual-atomic-commit"))return 1;
        saved=store.get("documents",pid);
        const auto target=ScopeEvidence::referenceRow(saved,second);
        const auto receipt=store.get(receiptSpace,jid);
        capture(temp.filePath("actual-round.json"),{{"before",doc},{"after",saved},{"job",store.get("jobs",jid)},{"receipt",receipt},{"sourceSHA",digest}});
        ok &= check(saved.value("revision")==1&&target.value("startMs")==4000&&target.value("inMs")==1500&&
            target.value("durationMs")==1500&&ScopeEvidence::referenceRow(saved,first)==row1&&
            ScopeEvidence::referenceRow(saved,caption.value("id").toString())==caption&&saved.value("assets")==doc.value("assets")&&
            receipt.value("kind")==OccurrenceOwner::kind&&receipt.value("stepCount")==1&&store.hasSingleActiveAIRoundEdit(pid,jid),
            "one-receipt-fixed-placement-peer-preservation");
        ok &= check(commit(store,pid,jid,cert,candidate,held,live).status==Status::Rejected&&
            store.get("documents",pid)==saved,"replay-no-write");
    }
    {
        Store cold(state);
        ok &= check(cold.get("documents",pid)==saved&&cold.hasSingleActiveAIRoundEdit(pid,jid),"cold-readback");
        // The process-local held lease no longer exists after reopen.
        ok &= check(commit(cold,pid,jid,cert,candidate,HeldSources{},[]{return false;}).status==Status::Rejected&&
                    cold.get("documents",pid)==saved,"cold-no-authority");
        const auto undo=cold.undoEntries(pid,false,true);
        if(!check(undo.size()==1,"one-native-undo-entry"))return 1;
        auto reverted=saved;
        const auto e=undo.first().toObject();
        if(!check(Edit::replay(reverted,e.value("patch").toArray(),true)==0&&
            ScopeEvidence::semanticHash(reverted)==ScopeEvidence::semanticHash(doc),"actual-undo"))return 1;
        reverted["revision"]=2;cold.transaction([&]{cold.saveDocument(reverted);cold.markUndo(e.value("seq").toInteger(),true);});
        const auto redo=cold.undoEntries(pid,true,false);
        if(!check(redo.size()==1,"one-native-redo-entry"))return 1;
        auto again=reverted;const auto r=redo.first().toObject();
        if(!check(Edit::replay(again,r.value("patch").toArray(),false)==0&&
             ScopeEvidence::semanticHash(again)==ScopeEvidence::semanticHash(saved),"actual-redo"))return 1;
        again["revision"]=3;cold.transaction([&]{cold.saveDocument(again);cold.markUndo(r.value("seq").toInteger(),false);});
        ok &= check(hashFile(media)==digest,"source-bytes-unchanged");
        capture(temp.filePath("actual-cold-replay.json"),{{"reverted",reverted},{"redo",again},{"sourceSHA",hashFile(media)}});
    }
    return ok?0:1;
}
