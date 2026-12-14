// Actual Studio::send -> accepted plan -> native writes/receipts. Explicit
// synthetic media, no provider or real user project. Compare cache-only OFF/ON
// on the same build; do not treat fixed job scheduler delays as a Rust speedup.
#define main previous_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "typedintent.h"
#include "typedintentsession.h"
#include "core/store.h"
#include "core/edits.h"
#include "core/analysisinput.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QTimer>
#include <QThread>
#include <iostream>
#include <cmath>
#include <algorithm>
#include <random>

namespace {
QJsonObject rowAt(const QJsonObject&doc,int i){return doc["clips"].toArray().at(i).toObject();}
QSet<QString> jobsBefore(Store &db){QSet<QString>s;for(auto v:db.list("jobs"))s.insert(v.toObject()["id"].toString());return s;}
QString findJob(Store &db,const QString&pid,const QSet<QString>&s){
    for(auto v:db.list("jobs")){auto o=v.toObject();auto id=o["id"].toString();if(o["projectId"]==pid&&!s.contains(id))return id;}return {};
}
QString fileDigest(const QString &p){QFile f(p);require(f.open(QIODevice::ReadOnly),"fixture missing");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"fixture hash");return QString::fromLatin1(h.result().toHex());}
double elapsed(QElapsedTimer &t){return t.nsecsElapsed()/1e6;}
QJsonObject deltaStats(QJsonObject a,QJsonObject b){QJsonObject d;for(auto it=b.begin();it!=b.end();++it)d[it.key()]=it.value().toInteger()-a[it.key()].toInteger();return d;}
void exactCacheIdentity(const QJsonObject&doc){
    qputenv("ANTCUT_TYPED_SESSION_ENABLE","1");
    const QString turn="identity-synthetic-turn",prompt=QStringLiteral("不要去掉视频的画面，只让第2段无声");
    auto basis=TypedIntent::freeze(prompt,doc,turn,{},0);require(basis["state"]=="bound","exact host fixture");
    const auto intent=basis["intent"].toObject();basis["acceptedIntent"]=intent;
    const QJsonObject job{{"id","auth-job"},{"scope",doc["id"]},{"projectId",doc["id"]},{"messageId",turn},
                         {"typedIntentKey",turn},{"typedIntentAccepted",true},{"prompt",prompt}};
    auto compiled=TypedIntentSession::Compiled::create(job,basis,intent);
    require(compiled&&compiled->matches(job,basis,intent),"cache authority mismatch");
    auto old=TypedIntent::request(basis,intent,{{"kind","validate"}});auto cached=compiled->request({{"kind","validate"}});
    auto oldResult=old["result"].toObject();oldResult.remove("planned_document");
    require(cached["ok"].toBool()&&cached["result"]==oldResult,"description differs from v1");
    auto sameRev=doc;sameRev["unrelatedManualFact"]="changed";
    auto changedBasis=basis;changedBasis["document"]=sameRev;
    require(!compiled->matches(job,changedBasis,intent),"cache reused same revision different full base");
    changedBasis=basis;auto guard=basis["guard"].toObject();guard["allow_proven_noop"]=!guard["allow_proven_noop"].toBool();changedBasis["guard"]=guard;
    require(!compiled->matches(job,changedBasis,intent),"cache reused changed guard");
    changedBasis=basis;changedBasis["sourceSignatures"]=QJsonObject{{"other","changed"}};
    require(!compiled->matches(job,changedBasis,intent),"cache reused different source proof");
    changedBasis=basis;changedBasis.remove("sourceSignatures");
    require(!compiled->matches(job,changedBasis,intent),"cache reused missing source signature evidence");
    changedBasis=basis;auto modifiedIntent=intent;modifiedIntent["objective"]="changed independent request";changedBasis["acceptedIntent"]=modifiedIntent;
    require(!compiled->matches(job,changedBasis,modifiedIntent),"cache reused changed accepted intent");
    auto changedJob=job;changedJob["id"]="other-job";
    require(!compiled->matches(changedJob,basis,intent),"cross-job cache hit");
    changedJob=job;changedJob["projectId"]="other-project";require(!compiled->matches(changedJob,basis,intent),"cross-project cache hit");
    changedJob=job;changedJob["typedIntentAccepted"]=false;require(!compiled->matches(changedJob,basis,intent),"unaccepted job cache hit");
    changedJob=job;changedJob["messageId"]="different-turn";changedJob["typedIntentKey"]="different-turn";
    require(!compiled->matches(changedJob,basis,intent),"cross-turn cache hit");
    changedBasis=basis;changedBasis["state"]="proposal_unbound";
    require(!compiled->matches(job,changedBasis,intent),"unbound candidate cache hit");
    QJsonObject journal{{"verified",QJsonArray{}},{"legacy_applied",QJsonArray{}},{"artifact",QJsonValue::Null}};
    QJsonObject action{{"kind","next"},{"actual",sameRev},{"journal",journal},{"cancelled",false}};
    require(compiled->request(action)==TypedIntent::request(basis,intent,action)&&compiled->request(action)["failure"]=="stale",
            "cached actual state not independently verified");
    auto unsupported=doc;auto clips=unsupported["clips"].toArray();for(int i=clips.size();i<=512;++i){auto c=clips[0].toObject();c["id"]=QString("extra-%1").arg(i);c["startMs"]=i*2000;clips.append(c);}unsupported["clips"]=clips;
    changedBasis=basis;changedBasis["document"]=unsupported;
    require(!TypedIntentSession::Compiled::create(job,changedBasis,intent),"larger than existing cap cached");
    auto overflow=doc;overflow["opaquePadding"]=QString(2*1024*1024,QChar('x'));changedBasis=basis;changedBasis["document"]=overflow;
    require(!TypedIntentSession::Compiled::create(job,changedBasis,intent),"larger than existing byte cap cached");
    qputenv("ANTCUT_TYPED_SESSION_ENABLE","0");require(!compiled->matches(job,basis,intent)&&compiled->request(action).isEmpty(),"flag OFF uses compiled cache");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");
    qputenv("ANTCUT_TYPED_SESSION_BENCH_TIMING","1");
    try{
        int samples=qBound(1,qEnvironmentVariableIntValue("ANTCUT_SESSION_BENCH_REPS"),20);
        QTemporaryDir scratch;require(scratch.isValid(),"scratch unavailable");QDir src(scratch.filePath("media"));QDir().mkpath(src.path());
        QStringList paths,hashes;
#ifdef Q_OS_WIN
        constexpr const char*enc="libopenh264";
#else
        constexpr const char*enc="libx264";
#endif
        for(int i=0;i<4;i++){
            const auto path=src.filePath(QString("fixture-%1.mp4").arg(i));const auto color=QStringList{"red","blue","green","yellow"}[i];
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=320x180:r=30:d=2").arg(color),
                "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=2").arg(300+i*100),
                "-c:v",enc,"-pix_fmt","yuv420p","-c:a","aac","-t","2",path})==0,"synthetic generation");
            paths.append(path);hashes.append(fileDigest(path));
        }
        const auto root=scratch.filePath("store");QDir().mkpath(root);
        MediaEngine media;Studio studio(root,&media);Store db(root);
        studio.newProject("session synthetic fixture");QVariantList urls;for(auto p:paths)urls.append(QUrl::fromLocalFile(p));
        studio.importUrls(urls);awaitCondition(studio,[&]{return studio.timelineClips().size()==4;});
        auto fixture=db.get("documents",studio.project()["id"].toString());fixture["width"]=320;fixture["height"]=180;fixture["fps"]=30;fixture["fpsAutomatic"]=false;fixture["formatManual"]=true;
        auto normalized=fixture["clips"].toArray();for(int i=0;i<4;++i){auto c=normalized[i].toObject();c["startMs"]=i*2000;c["durationMs"]=2000;c["inMs"]=0;normalized[i]=c;}fixture["clips"]=normalized;
        exactCacheIdentity(fixture);
        require(TypedIntentSession::statistics()["live"]==0,"direct cache lifecycle");
        QJsonArray results;std::mt19937 rng(20261209);
        QList<int> sizes{4,128,512};
        if(const int only=qEnvironmentVariableIntValue("ANTCUT_SESSION_BENCH_SIZE");sizes.contains(only))sizes={only};
        QFile progress(qEnvironmentVariable("ANTCUT_SESSION_BENCH_PROGRESS"));
        const bool doProgress=!progress.fileName().isEmpty();
        if(doProgress)require(progress.open(QIODevice::WriteOnly|QIODevice::NewOnly),"incremental benchmark evidence");
        for(int n:sizes)for(int rep=0;rep<samples;++rep){
            QList<bool> pair{false,true};if(rng()&1)std::reverse(pair.begin(),pair.end());
            QJsonArray pairedExactClips;
            for(bool on:pair){
                qputenv("ANTCUT_TYPED_SESSION_ENABLE",on?"1":"0");
                auto d=fixture;d["id"]=newId();d["revision"]=0;d["name"]=QString("session bench %1/%2/%3").arg(n).arg(rep).arg(on);
                QJsonArray rows;for(int i=0;i<n;++i){auto c=rowAt(fixture,i%4);c["id"]=QString("clip-%1").arg(i);c["startMs"]=i*2000;rows.append(c);}d["clips"]=rows;
                db.saveDocument(d);studio.openProject(d["id"].toString());studio.setActiveConnectionId("local");
                awaitCondition(studio,[&]{return studio.project()["id"].toString()==d["id"].toString()&&studio.timelineClips().size()==n&&!media.preparingTimeline();});
                const auto pid=d["id"].toString();const auto before=db.get("documents",pid);const auto prior=jobsBefore(db);
                auto counterBefore=TypedIntentSession::statistics();
                QTimer beat;beat.setTimerType(Qt::PreciseTimer);QElapsedTimer last,t;QList<double> gaps;
                QObject::connect(&beat,&QTimer::timeout,[&]{gaps.append(elapsed(last));last.restart();});
                last.start();beat.start(10);t.start();
                require(studio.send("第2段静音，第3段裁成1.2秒，其他不动"),studio.error());
                const double send=elapsed(t);
                QString jobId;double accepted=-1;QJsonObject j;
                awaitCondition(studio,[&]{
                    if(jobId.isEmpty())jobId=findJob(db,pid,prior);
                    if(jobId.isEmpty())return false;
                    j=db.get("jobs",jobId);if(accepted<0&&j["typedIntentAccepted"].toBool())accepted=elapsed(t);
                    return QStringList{"completed","failed","paused","cancelled"}.contains(j["status"].toString());});
                const double terminal=elapsed(t);beat.stop();
                require(j["status"]=="completed"&&accepted>=0&&j["commands"].toArray().size()==2,"actual local multi-step typed job not complete");
                const auto final=db.get("documents",pid);const auto expected1=rowAt(final,1),expected2=rowAt(final,2);
                require(final["revision"].toInteger()==before["revision"].toInteger()+2&&expected1["volume"]==0&&expected2["durationMs"]==1200,
                    "actual native effects wrong");
                for(int i=0;i<n;++i)if(i!=1&&i!=2)require(rowAt(final,i)==rowAt(before,i),"cache changed untouched clip");
                require(final["assets"]==before["assets"],"cache changed assets");
                if(pairedExactClips.isEmpty())pairedExactClips=final["clips"].toArray();
                else require(final["clips"]==pairedExactClips,"OFF/ON exact native row parity differs");
                const auto steps=j["commands"].toArray();QString lastHash;
                for(auto v:steps){auto sid=v.toObject()["stepId"].toString();auto key=jobId+"/"+sid;auto receipt=db.get("typedIntentReceipts",key);
                    require(receipt["project_id"]==pid&&receipt["turn_id"]==j["messageId"]&&receipt["step_id"]==sid&&
                        db.applied(key)&&db.applied("delta/"+pid+"/"+key)&&receipt["before_hash"].toString().size()==64&&receipt["after_hash"].toString().size()==64,
                        "real per-step receipt missing");
                    if(!lastHash.isEmpty())require(receipt["before_hash"]==lastHash,"receipt chain mismatch");lastHash=receipt["after_hash"].toString();}
                require(TypedIntent::fingerprint(final)==lastHash,"native actual full final fingerprint");
                auto stats=deltaStats(counterBefore,TypedIntentSession::statistics());
                if(on)require(stats["prepared"]==1&&stats["reused"].toInteger()>=5&&stats["unavailable"]==0&&stats["live"]==0
                    &&stats["timedCachedCalls"]==7&&stats["timedLegacyCalls"]==0,"actual cache not reused/released");
                else require(stats["prepared"]==0&&stats["requested"]==0&&stats["timedLegacyCalls"]==7&&stats["timedCachedCalls"]==0,"OFF used cache");
                std::sort(gaps.begin(),gaps.end());
                auto result=QJsonObject{{"clips",n},{"rep",rep},{"cache",on},{"sendMs",send},{"acceptedMs",accepted},
                    {"terminalMs",terminal},{"afterAcceptMs",terminal-accepted},{"heartbeatSamples",gaps.size()},
                    {"maxHeartbeatMs",gaps.isEmpty()?0:gaps.last()},{"p95HeartbeatMs",gaps.isEmpty()?0:gaps.at(qMax<qsizetype>(0,qsizetype(std::ceil(gaps.size()*.95))-1))},
                    {"cacheStats",stats},{"acceptedVerifierMs",(stats["timedLegacyNs"].toInteger()+stats["timedCachedNs"].toInteger())/1e6},{"exactNativeEffects",true},{"verifiedReceipts",2}};
                results.append(result);
                if(doProgress){auto line=QJsonDocument(result).toJson(QJsonDocument::Compact)+'\n';
                    require(progress.write(line)==line.size()&&progress.flush(),"incremental result");}
            }
        }
        for(int i=0;i<paths.size();++i)require(fileDigest(paths[i])==hashes[i],"original source changed");
        std::cout<<QJsonDocument(QJsonObject{{"runs",results},{"identityNegativeControls",true},{"sourceHashesUnchanged",true}}).toJson(QJsonDocument::Compact).constData()<<std::endl;return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<std::endl;return 1;}
}
