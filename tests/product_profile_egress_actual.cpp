// New independent process modes, no qputenv/qunsetenv and no original
// test changes. Original generic actual fixture provides full native/media,
// adversarial candidate, receipt, peer, undo/redo and cold-reopen checks.
#define ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "provider_opaque_finite_actual.cpp"
#undef ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include <QProcessEnvironment>
#include "productprofile.h"
#include "providerfinalegressguard.h"

namespace {
QString sourceDigest(const QString&path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"original source open");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(hash.addData(&f),"actual source SHA");
    return QString::fromLatin1(hash.result().toHex());
}
void baselineOrRawRefusal(bool baseline) {
    QTemporaryDir tmp;require(tmp.isValid(),"isolated profile fixture");
    const auto a=source(tmp,"profile-a.mp4","blue",630),b=source(tmp,"profile-b.mp4","red",880),
        p=source(tmp,"profile-peer.mp4","green",1130);
    const auto ha=sourceDigest(a),hb=sourceDigest(b),hp=sourceDigest(p);
    MediaEngine media;Studio studio(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));Endpoint endpoint;
    require(studio.saveConnection({{"id","profile-loopback"},{"name","synthetic fixture"},{"kind","api"},{"model","model-alpha"},
        {"vision",false},{"endpoint",endpoint.url().section('?',0,0)}}),studio.error());
    studio.newProject("protected profile peer");const auto peer=studio.projectId();
    studio.setActiveConnectionId("local");studio.importUrls({QUrl::fromLocalFile(p)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();});
    const auto peerBefore=db.get("documents",peer);
    studio.newProject("current profile fixture");const auto pid=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b),QUrl::fromLocalFile(p)});
    waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();});
    studio.setActiveConnectionId("profile-loopback");
    const auto before=db.get("documents",pid);const auto rows=before.value("clips").toArray();
    require(rows.size()==3,"actual imported topology");
    // A foreign synthetic UUID in otherwise actionable owner text: unlike
    // native markers known to Codec::freeze, it exercises the final guard's
    // independent stable-identity scanner. No production injection hook.
    const QString marker="4a241674-0b7e-496e-88e8-5fd97d189d61";
    require(!QJsonDocument(before).toJson(QJsonDocument::Compact).contains(marker.toUtf8()),"foreign synthetic marker");
    const QString owner=baseline?QStringLiteral("把第一段视频静音，把第二段视频静音。"):
        QStringLiteral("把第一段视频静音（备注%1），把第二段视频静音。").arg(marker);
    require(ScopeEvidence::legacyAllowances(before,owner).size()==2,"fixture must be same independent two-action authority");
    const auto speech=TurnExecutionContract::inspect(owner);
    require(speech.kind==TurnExecutionContract::Kind::Edit&&speech.geometry,"fixture must be current no-media edit");
    QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject().value("id").toString());
    require(studio.send(owner),studio.error());QString jid;
    waitFor([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("prompt")==owner&&!old.contains(j.value("id").toString()))
        jid=j.value("id").toString();}return !jid.isEmpty();});
    waitFor([&]{return endpoint.pending||done(db.get("jobs",jid));});
    if(baseline){
        require(endpoint.pending&&endpoint.models.size()==1&&endpoint.imageCount==0,"no-env Standard existing remote route");
        require(endpoint.lastRaw.contains(pid.toUtf8())||endpoint.lastRaw.contains(rows[0].toObject().value("id").toString().toUtf8()),
            "actual no-env legacy stable-identity debt capture; no production qualification implied");
        studio.cancelJob(jid);
        if(endpoint.pending)endpoint.answer(1,0,R"({"reply":"cancelled fixture","commands":[]})");
        waitFor([&]{return done(db.get("jobs",jid));});
    }else{
        const auto j=db.get("jobs",jid);
        require(!endpoint.pending&&endpoint.models.isEmpty()&&endpoint.imageCount==0&&j.value("status")=="awaiting_input"&&
            j.value("providerFinalEgressRefused").toInteger()==int(ProviderFinalEgressGuard::Failure::StableIdentity),
            "actual mandatory host stable-identity hold, not a helper rejection or missing owner admission");
    }
    require(db.get("documents",pid)==before&&!db.hasRoundEdits(pid,jid)&&db.get("documents",peer)==peerBefore,
        "zero native writes or receipts; protected other project");
    require(sourceDigest(a)==ha&&sourceDigest(b)==hb&&sourceDigest(p)==hp,"original synthetic bytes unchanged");
    qInfo()<<(baseline?"PROFILE_V1_NO_ENV_COMPATIBILITY_DEBT":"PROFILE_V1_MANDATORY_FINAL_HOST_ZERO_POST");
}
}
int main(int argc,char**argv) {
    QGuiApplication app(argc,argv);
    try {
        const auto args=app.arguments();require(args.size()==2,"baseline or audit-unset/audit-0/audit-1");
        const auto mode=args[1];const bool baseline=mode=="baseline";
        const auto env=QProcessEnvironment::systemEnvironment();
        // Test process must be fresh. Inherited product/diagnostic flags
        // could change the route even if the desired flag is unset.
        for(const auto&key:env.keys())if(key.startsWith("ANTCUT_"))
            require(!baseline&&(key=="ANTCUT_PROVIDER_GENERIC_ALIAS_ENABLE"||key=="ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE"),
                "unexpected inherited AntCut control flag: "+key);
        if(!baseline){
            require(env.value("ANTCUT_PROVIDER_GENERIC_ALIAS_ENABLE")=="1","explicit current alias candidate");
            require((mode=="audit-unset"&&!env.contains("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE"))||
                    (mode=="audit-0"&&env.value("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE")=="0")||
                    (mode=="audit-1"&&env.value("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE")=="1"),"audit mode must be inherited exactly");
        }
        require(ProductProfile::installedTier==ProductProfile::Tier::Standard&&!ProductProfile::productionPurposeEgressQualified,
            "v1 installed compatibility/hold contract");
        baselineOrRawRefusal(baseline);
        if(!baseline){
            // Reuse the exact independently linked, unchanged original
            // executable instead of redefining its nested main macro.
            QProcess fixture;fixture.setProcessChannelMode(QProcess::ForwardedChannels);
#ifdef Q_OS_WIN
            const auto executable=QCoreApplication::applicationDirPath()+"/provider_generic_alias_actual.exe";
#else
            const auto executable=QCoreApplication::applicationDirPath()+"/provider_generic_alias_actual";
#endif
            fixture.start(executable,QStringList{});
            require(fixture.waitForStarted()&&fixture.waitForFinished(300000)&&
                fixture.exitStatus()==QProcess::NormalExit&&fixture.exitCode()==0,"unchanged generic native actual fixture");
        }
        return 0;
    }catch(const std::exception&e){qCritical()<<e.what();return 1;}
}
