// Native admission-only actual fixture; no provider, recognition, timeline
// commit, export or semantic quality claim. Imports real synthetic files.
#define main ordinary_whole_source_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "ordinarywholeadmission.h"
#include "core/connectionkeys.h"
namespace {
struct OpenSnapshot {
    QJsonObject doc,head;
};
OpenSnapshot readOpenSnapshot(Store&db,const QString&pid){
    return {db.get("documents",pid),db.get("projects",pid)};
}
void requireSnapshot(Store&db,const QString&pid,const OpenSnapshot&before,const QString&message){
    const auto after=readOpenSnapshot(db,pid);
    require(after.doc==before.doc&&after.head==before.head,message);
}
OpenSnapshot explicitOpen(Studio&s,Store&db,const QString&pid,const OpenSnapshot&before){
    requireSnapshot(db,pid,before,"exact snapshot immediately before explicit open");
    const auto stamp=before.doc.value("openedAt").toString();
    require(!stamp.isEmpty()&&before.head.value("openedAt")==stamp,"known prior open timestamp on document and head");
    // Bounded fixture-only wait, no event pump or production timing change.
    // Do not let millisecond-resolution nowISO coincide with prior openedAt.
    QElapsedTimer clock;clock.start();
    while(nowISO()==stamp&&clock.elapsed()<1000)QThread::msleep(1);
    require(nowISO()!=stamp,"fixture clock advances before explicit open");
    s.openProject(pid);
    const auto after=readOpenSnapshot(db,pid);
    const auto openedAt=after.doc.value("openedAt").toString();
    auto expected=before;
    expected.doc["openedAt"]=openedAt;expected.head["openedAt"]=openedAt;
    require(s.projectId()==pid&&!openedAt.isEmpty()&&openedAt!=stamp&&
        after.doc==expected.doc&&after.head==expected.head,
        "actual open changes precisely openedAt on document and project head");
    std::cerr<<QJsonDocument(QJsonObject{{"stage","explicit-open-bookkeeping"},{"priorOpenedAt",stamp},
        {"openedAt",openedAt},{"exactOtherFields",true}}).toJson(QJsonDocument::Compact).constData()<<"\n";
    return after;
}
QString tokenOf(Studio&s,int n=3){
    const auto preview=s.prepareOrdinaryWholeDraft();
    require(preview.value("state").toString()=="qualification_only"&&preview.value("sourcePolicy").toString()=="current_imported"&&
        preview.value("sourceCount").toInt()==n&&!preview.value("writeAuthority").toBool()&&!preview.value("egressAuthority").toBool(),
        "actual native visible scope, qualification only");
    const auto token=preview.value("token").toString();require(!token.isEmpty(),"actual process-local token");
    return token;
}
void qualify(Studio&s,const QString&raw,bool positive){
    const auto token=tokenOf(s);
    const auto result=s.qualifyOrdinaryWholeDraft(token,raw);
    std::cerr<<QJsonDocument(QJsonObject{{"stage","native-admission"},{"text",raw},{"result",QJsonObject::fromVariantMap(result)}}).toJson(QJsonDocument::Compact).constData()<<"\n";
    if(positive){
        require(result.value("state").toString()=="qualified_preview"&&result.value("mode").toString()=="ordinary_whole_v1"&&
            result.value("sourceCount").toInt()==3&&RecognizedCreativeContract::digest(result.value("certificateHash").toString())&&
            !result.value("writeAuthority").toBool()&&!result.value("egressAuthority").toBool(),"actual ordinary typed entry");
    }else require(result.value("state").toString()=="clarify","actual unsupported goal rejected");
    require(s.qualifyOrdinaryWholeDraft(token,raw).value("state").toString()=="stale","native single use even on denial");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        // Independent flag only. No other whole/delegation feature switched on.
        for(auto key:{"ANTCUT_EMPTY_CREATIVE_V2_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE",
            "ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE",
            "ANTCUT_RECOGNIZED_CREATIVE_DELEGATION_ENABLE","ANTCUT_PROMPT_CREATIVE_INTERPRETATION_ENABLE"})qunsetenv(key);
        qunsetenv("ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated synthetic fixture");
        const auto a=makeVideo(tmp,"ordinary-red","red"),b=makeVideo(tmp,"ordinary-blue","blue"),c=makeVideo(tmp,"ordinary-green","green");
        const QStringList hashes{sha(a),sha(b),sha(c)};
        const auto root=tmp.filePath("library");
        // The exact synthetic namespace is unique to this temporary
        // fixture. Destruct after both Studios, before QTemporaryDir cleanup,
        // including on failed assertions. Never touch other keys.
        struct FixtureKeyCleanup {QString root;~FixtureKeyCleanup(){try{
            if(!root.isEmpty())ConnectionKeys::remove(root,"ordinary-unreachable");
        }catch(...){}}};
        FixtureKeyCleanup keyCleanup{root};
        Endpoint ep; // independently capture any unintended provider POST
        QString pid,peer,staleToken;
        OpenSnapshot finalOpen,finalPeer;
        QSet<QString> finalJobs;
        QJsonArray finalMessages,finalHistory,finalPeerMessages,finalPeerHistory;
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            require(s.saveConnection({{"id","ordinary-unreachable"},{"name","ordinary-unreachable"},{"kind","api"},
                {"model","edit-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)},{"apiKey","synthetic-A"}}),s.error());
            s.newProject("Isolated peer");peer=s.projectId();
            s.newProject("Isolated ordinary qualification");pid=s.projectId();
            s.setActiveConnectionId("ordinary-unreachable");
            require(s.prepareOrdinaryWholeDraft().value("state").toString()=="unavailable","default OFF scope");
            qputenv("ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE","1");
            require(s.prepareOrdinaryWholeDraft().value("state").toString()=="unavailable","empty source inventory");
            s.importBinUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b),QUrl::fromLocalFile(c)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3&&!s.busy();},"actual imported videos");
            const auto initial=readOpenSnapshot(db,pid),peerInitial=readOpenSnapshot(db,peer);
            const auto before=initial.doc;
            const auto peerMessages=db.list("chat/"+peer),peerHistory=db.history(peer);
            const auto jobs=jobIds(db);const auto messages=db.list("chat/"+pid);const auto history=db.history(pid);
            qualify(s,"剪个好看的短片",true);
            qualify(s,"帮我做个节奏快点的旅行视频",true);
            qualify(s,"这些素材剪成一条舒服自然的小片子",true);
            const QString exact="用现有视频剪个短片，成片时长4秒，不加字幕";
            qualify(s,exact,true);
            // Inspect source-only certificate independently, not from QML.
            const auto inventory=OrdinaryWholeAdmission::inventory(before);
            require(bool(inventory),"actual source inventory metadata");
            const auto cert=OrdinaryWholeAdmission::compile(exact,before,inventory,"qualification-owner",
                 QString(64,'a'),QString(64,'b'));
            const auto hard=cert.value("hard").toObject();
            require(cert.value("mode").toString()=="ordinary_whole_v1"&&cert.value("ownerHash")==ScopeEvidence::promptHash(exact)&&
                !cert.contains("delegations")&&hard.value("noExport")==true&&hard.value("noAdditions").toArray().size()==6&&
                hard.value("totalDuration").toObject().value("minMs")==4000&&hard.value("totalDuration").toObject().value("maxMs")==4000&&
                !cert.value("discretionary").toArray().contains("duration")&&hard.value("observedRanges")==inventory.ranges,
                "original hard authority and source scope preserved");
            for(const auto&raw:QStringList{"怎么剪才好看？","先不要剪，给个建议","等我回来再剪","如果我说‘剪个短片’是什么意思？",
                "请解释新建草稿","剪个短片，加新背景音乐","剪个短片，直接导出","剪个短片，剪掉整个原文件",
                "用另一个项目的素材剪个短片","剪个短片，先用所选视频","剪个含有4个镜头的短片",
                "剪个短片，必须用到所有素材","剪个短片，成片时长4秒，成片时长7秒"})
                qualify(s,raw,false);
            auto token=tokenOf(s);
            require(s.qualifyOrdinaryWholeDraft("wrong-token","剪个短片").value("state").toString()=="stale","invalid token consumed");
            require(s.qualifyOrdinaryWholeDraft(token,"剪个短片").value("state").toString()=="stale","wrong token cannot retry");
            // The admission and invalid-token denials preceding the switch
            // must not write even openedAt.
            requireSnapshot(db,pid,initial,"pre-ABA ordinary admission and denials exact");
            requireSnapshot(db,peer,peerInitial,"pre-ABA unrelated peer exact");
            token=tokenOf(s);
            const auto peerOpened=explicitOpen(s,db,peer,peerInitial);
            requireSnapshot(db,pid,initial,"opening peer must leave ordinary project exact");
            const auto reopened=explicitOpen(s,db,pid,initial);
            requireSnapshot(db,peer,peerOpened,"returning must leave peer exact");
            require(s.qualifyOrdinaryWholeDraft(token,"剪个短片").value("state").toString()=="stale","project ABA denied");
            requireSnapshot(db,pid,reopened,"ABA denial cannot change post-open ordinary document/head");
            requireSnapshot(db,peer,peerOpened,"ABA denial cannot change post-open peer document/head");
            token=tokenOf(s);
            require(s.chooseChatModel("ordinary-unreachable","other-edit-model"),s.error());
            require(s.chooseChatModel("ordinary-unreachable","edit-model"),s.error());
            require(s.qualifyOrdinaryWholeDraft(token,"剪个短片").value("state").toString()=="stale","model ABA denied");
            token=tokenOf(s);
            require(s.saveConnection({{"id","ordinary-unreachable"},{"apiKey","synthetic-B"}}),s.error());
            require(s.saveConnection({{"id","ordinary-unreachable"},{"apiKey","synthetic-A"}}),s.error());
            require(s.qualifyOrdinaryWholeDraft(token,"剪个短片").value("state").toString()=="stale","credential ABA denied");
            requireSnapshot(db,pid,reopened,"all qualification denials preserve exact post-open ordinary document/head");
            requireSnapshot(db,peer,peerOpened,"all qualification denials preserve exact post-open peer document/head");
            require(jobIds(db)==jobs&&db.list("chat/"+pid)==messages&&db.history(pid)==history&&
                db.list("chat/"+peer)==peerMessages&&db.history(peer)==peerHistory&&ep.models.isEmpty(),
                "all qualification paths are no-write, no durable receipt or job");
            token=tokenOf(s);
            s.dropTimelineAsset(before.value("assets").toArray().first().toObject().value("id").toString(),0);
            wait([&]{return db.get("documents",pid).value("clips").toArray().size()==1&&!s.busy();},"actual old draft");
            const auto oldDraft=readOpenSnapshot(db,pid);
            const auto oldDraftHistory=db.history(pid);
            require(s.qualifyOrdinaryWholeDraft(token,"剪个短片").value("state").toString()=="stale","native edit revokes scope");
            require(s.prepareOrdinaryWholeDraft().value("state").toString()=="unavailable","old draft excluded");
            requireSnapshot(db,pid,oldDraft,"old-draft denial preserves exact changed document/head");
            requireSnapshot(db,peer,peerOpened,"old-draft denial preserves unrelated peer");
            require(jobIds(db)==jobs&&db.list("chat/"+pid)==messages&&db.history(pid)==oldDraftHistory&&
                db.list("chat/"+peer)==peerMessages&&db.history(peer)==peerHistory&&ep.models.isEmpty(),
                "old-draft denial has no new edit receipt, job or provider POST");
            s.undo();
            wait([&]{return db.get("documents",pid).value("clips").toArray().isEmpty()&&!s.busy();},"actual undo");
            s.setSelectedClipId(QString{});
            staleToken=tokenOf(s);finalOpen=readOpenSnapshot(db,pid);
            finalJobs=jobIds(db);finalMessages=db.list("chat/"+pid);finalHistory=db.history(pid);
            finalPeer=readOpenSnapshot(db,peer);requireSnapshot(db,peer,peerOpened,"peer unchanged until cold boundary");
            finalPeerMessages=db.list("chat/"+peer);finalPeerHistory=db.history(peer);
            require(finalPeerMessages==peerMessages&&finalPeerHistory==peerHistory,"peer archive exact before cold boundary");
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            requireSnapshot(db,pid,finalOpen,"cold construction preserves exact pre-open document/head");
            requireSnapshot(db,peer,finalPeer,"cold construction preserves unrelated peer");
            const auto coldOpen=explicitOpen(s,db,pid,finalOpen);
            requireSnapshot(db,peer,finalPeer,"cold open preserves unrelated peer");
            require(s.qualifyOrdinaryWholeDraft(staleToken,"剪个短片").value("state").toString()=="stale","native cold token cannot revive");
            requireSnapshot(db,pid,coldOpen,"cold token denial preserves exact post-open document/head");
            requireSnapshot(db,peer,finalPeer,"cold token denial preserves unrelated peer");
            require(jobIds(db)==finalJobs&&db.list("chat/"+pid)==finalMessages&&db.history(pid)==finalHistory&&
                db.list("chat/"+peer)==finalPeerMessages&&db.history(peer)==finalPeerHistory&&ep.models.isEmpty(),
                "cold token denial has no durable receipt, job or provider POST");
            s.setActiveConnectionId("ordinary-unreachable");
            s.setSelectedClipId(QString{});
            const auto sourceToken=tokenOf(s);
            // Modify a synthetic source and restore exact bytes and mtime.
            // Strong native change/object stamp must still deny stale scope.
            QFile f(a);const auto mtime=QFileInfo(a).lastModified();
            require(f.open(QIODevice::ReadWrite),"synthetic source open");
            const auto size=f.size();
            require(f.seek(size)&&f.write("x",1)==1&&f.flush()&&f.resize(size)&&
                f.setFileTime(mtime,QFileDevice::FileModificationTime),"synthetic bytes and mtime restore");
            f.close();
            require(s.qualifyOrdinaryWholeDraft(sourceToken,"剪个短片").value("state").toString()=="stale",
                "source stamp invalidates byte ABA");
            requireSnapshot(db,pid,coldOpen,"source drift denial preserves exact post-open document/head");
            requireSnapshot(db,peer,finalPeer,"source drift denial preserves unrelated peer");
            require(jobIds(db)==finalJobs&&db.list("chat/"+pid)==finalMessages&&db.history(pid)==finalHistory&&
                db.list("chat/"+peer)==finalPeerMessages&&db.history(peer)==finalPeerHistory&&ep.models.isEmpty(),
                "no provider/timeline write after source drift");
        }
        require(QStringList{sha(a),sha(b),sha(c)}==hashes,"original source bytes restored exactly");
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
