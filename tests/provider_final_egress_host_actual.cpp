// Actual native synthetic current project, same preexisting independent
// multi-operation owner fixture with generic alias OFF/ON. No blind card,
// real credentials, external data, or hidden oracle.
#define ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "provider_opaque_finite_actual.cpp"
#undef ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "providerfinalegressguard.h"

namespace {
void egressActual(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated egress fixture");
    const auto a=source(tmp,"private-egress-a.mp4","blue",630),b=source(tmp,"private-egress-b.mp4","red",880),
        p=source(tmp,"private-egress-peer.mp4","green",1130);
    MediaEngine media;Studio studio(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));Endpoint ep;
    require(studio.saveConnection({{"id","egress-api"},{"name","synthetic local only"},{"kind","api"},{"model","model-alpha"},
        {"vision",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
    studio.newProject("protected independent peer");const auto peer=studio.projectId();
    studio.setActiveConnectionId("local");studio.importUrls({QUrl::fromLocalFile(p)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();});
    const auto peerBefore=db.get("documents",peer);
    studio.newProject("current egress fixture");const auto pid=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b),QUrl::fromLocalFile(p)});
    waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();});
    studio.setActiveConnectionId("egress-api");
    const auto before=db.get("documents",pid);const auto clips=before.value("clips").toArray();
    QStringList ids;for(const auto row:clips)ids<<row.toObject().value("id").toString();
    require(ids.size()==3&&QSet<QString>(ids.begin(),ids.end()).size()==3,"actual three identities");
    const QString owner="把第一段视频静音，把第二段视频静音。";
    auto send=[&](){
        QSet<QString> old;for(const auto v:db.list("jobs"))old.insert(v.toObject().value("id").toString());
        require(studio.send(owner),studio.error());QString jid;
        waitFor([&]{for(const auto v:db.list("jobs")){const auto j=v.toObject();const auto id=j.value("id").toString();
            if(j.value("prompt")==owner&&!old.contains(id))jid=id;}return !jid.isEmpty();});
        waitFor([&]{return ep.pending||done(db.get("jobs",jid));});return jid;
    };
    auto quiet=[](){QElapsedTimer t;t.start();while(t.elapsed()<350){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(5);}};
    // Freeze the actual old wire defect rather than inferring it from a
    // classifier. No external service. Cancel before accepting any model reply.
    qputenv("ANTCUT_PROVIDER_GENERIC_ALIAS_ENABLE","0");
    qputenv("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","0");
    const auto old=send();
    require(ep.pending&&ep.models.size()==1&&ep.imageCount==0,"must observe actual old unaliased request, no media");
    const auto oldWire=ep.lastRaw;
    require(oldWire.contains(pid.toUtf8())||oldWire.contains(ids[0].toUtf8())||oldWire.contains(ids[1].toUtf8()),
        "legacy baseline did not actually carry native identity; do not infer");
    studio.cancelJob(old);
    if(ep.pending)ep.answer(3,0,R"({"reply":"cancelled control","commands":[]})");
    waitFor([&]{return done(db.get("jobs",old));});quiet();
    require(db.get("documents",pid)==before&&!db.hasRoundEdits(pid,old),"cancelled old capture altered draft");
    // Independent final host assertion must stop the same real nonopaque
    // branch before a model-visible request. This hold is not feature success.
    const auto posts=ep.models.size();qputenv("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","1");
    const auto held=send();const auto h=db.get("jobs",held);
    require(!ep.pending&&ep.models.size()==posts&&h.value("status")=="awaiting_input"&&
        h.value("providerFinalEgressRefused").toInteger()>0&&!db.hasRoundEdits(pid,held)&&db.get("documents",pid)==before,
        "final egress assertion did not stop real legacy raw request without write");
    // Same actual owner/action remains useful on an independently existing
    // opaque candidate route, with strict current aliases and native receipt.
    qputenv("ANTCUT_PROVIDER_GENERIC_ALIAS_ENABLE","1");
    const auto good=send();require(ep.pending&&ep.models.size()==posts+1&&ep.imageCount==0,"valid opaque route unexpectedly held");
    const auto payload=ep.lastPlan;const auto dispatch=payload.value("dispatch").toString();
    const auto rows=payload.value("project").toObject().value("clips").toArray();
    require(QRegularExpression("^d[0-9a-f]{32}$").match(dispatch).hasMatch()&&rows.size()==3&&!ep.lastRaw.contains(pid.toUtf8()),
        "actual fresh opaque topology");
    for(const auto&id:ids)require(!ep.lastRaw.contains(id.toUtf8()),"raw clip identity in valid route");
    QJsonArray commands;
    for(auto i:{0,1}){
        const auto alias=rows.at(i).toObject().value("id").toString();require(alias.startsWith(dispatch+"_C"),"exact alias");
        commands.append(QJsonObject{{"type","volume"},{"clipId",alias},{"volume",0}});
    }
    const auto candidate=QJsonObject{{"version",1},{"dispatch",dispatch},{"reply","candidate"},{"commands",commands}};
    ep.answer(3,0,QString::fromUtf8(QJsonDocument(candidate).toJson(QJsonDocument::Compact)));
    waitFor([&]{return done(db.get("jobs",good));});const auto g=db.get("jobs",good),after=db.get("documents",pid);
    require(g.value("status")=="completed"&&g.value("outcomeVerified").toBool()&&db.hasRoundEdits(pid,good)&&
        g.value("scopeBoundSteps").toArray().size()==2&&ScopeEvidence::referenceRow(after,ids[0]).value("volume")==0&&
        ScopeEvidence::referenceRow(after,ids[1]).value("volume")==0&&
        ScopeEvidence::referenceRow(after,ids[2])==ScopeEvidence::referenceRow(before,ids[2])&&
        after.value("assets")==before.value("assets")&&db.get("documents",peer)==peerBefore,"valid actual native edit/peer protection");
    qInfo()<<"FINAL_EGRESS_NATIVE_ACTUAL old raw captured -> new final local hold/zero POST -> valid independent opaque native two-step receipt; no external data";
}
}
int main(int argc,char**argv){
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE",
        "ANTCUT_TYPED_SESSION_ENABLE","ANTCUT_FINITE_SOURCE_FRESH_ENABLE"})qputenv(k,"0");
    QGuiApplication app(argc,argv);
    try{egressActual();return 0;}catch(const std::exception&e){qCritical()<<e.what();return 1;}
}
