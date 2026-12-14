// Self-authored, independent fixture. Never reads existing user or replay data.
#include "clausecertificate.h"
#include "core/analysisinput.h"
#include "core/edits.h"
#include "core/store.h"
#include "media/mediaengine.h"
#include "scopeevidence.h"
#include "studio.h"
#include "typedintent.h"
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QCryptographicHash>
#include <QDebug>
#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QJsonDocument>
#include <QRegularExpression>
#include <functional>
#include <memory>
#include <stdexcept>

namespace {
void check(bool ok,const QString&why){if(!ok)throw std::runtime_error(why.toStdString());}
void fixtureFile(const QString &path,const QStringList& args){
    const auto ffmpeg=QStandardPaths::findExecutable("ffmpeg");
    check(!ffmpeg.isEmpty(),"ffmpeg is required for self-generated media");
    QProcess proc;proc.setProgram(ffmpeg);proc.setArguments(QStringList{"-hide_banner","-loglevel","error","-nostdin","-threads","1"}+args+QStringList{path});
    proc.start();check(proc.waitForFinished(40000)&&proc.exitStatus()==QProcess::NormalExit&&proc.exitCode()==0,
        "fixture generation failed: "+QString::fromUtf8(proc.readAllStandardError()));
}
QByteArray bytesHash(const QString&p){QFile f(p);check(f.open(QIODevice::ReadOnly),p);QCryptographicHash h(QCryptographicHash::Sha256);check(h.addData(&f),"hash");return h.result();}
QJsonObject source(const QString&path,const QString&id,const QString&name){
    auto a=MediaEngine::probe(path);
    check(a["durationMs"].toInteger()>0,"actual media probe failed");
    a["id"]=id;a["path"]=path;a["name"]=name;a["contentSignature"]=analysisFileSignature(path);a["imported"]=true;return a;
}
QJsonObject row(const QString&id,const QString&asset,const QString&track,int start,int len,int in=0,double gain=1){
    return {{"id",id},{"assetId",asset},{"track",track},{"startMs",start},{"durationMs",len},{"inMs",in},{"volume",gain}};
}
QJsonObject findRow(const QJsonObject &doc,const QString&id){return ScopeEvidence::referenceRow(doc,id);}
QJsonObject awaitJob(Store &db,const QString&prompt){
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<30000){
        QCoreApplication::processEvents(QEventLoop::AllEvents,30);
        for(auto v:db.list("jobs")){
            const auto job=v.toObject();
            if(job["prompt"]!=prompt)continue;
            if(QStringList{"completed","failed","cancelled"}.contains(job["status"].toString()))return job;
        }
        QThread::msleep(15);
    }
    return {};
}
QJsonObject submit(Studio &studio,Store &db,const QString &prompt){
    check(studio.send(prompt),"send failed: "+prompt);
    const auto job=awaitJob(db,prompt);
    check(!job.isEmpty(),"job did not reach terminal state: "+prompt);
    qInfo().noquote()<<prompt<<job["status"].toString()<<job["reply"].toString();
    return job;
}
// Actual helper/provider round trip, entirely on loopback. The response is
// a deliberately supplied candidate; no source/project outside this fixture.
struct LoopbackProvider {
    QTcpServer server;
    QString clipId,span;
    double gain=0;
    int requests=0,validRequests=0;
    LoopbackProvider(){
        check(server.listen(QHostAddress::LocalHost,0),"fixture loopback bind");
        QObject::connect(&server,&QTcpServer::newConnection,&server,[this]{
            while(auto socket=server.nextPendingConnection()){
                auto data=std::make_shared<QByteArray>();
                QObject::connect(socket,&QTcpSocket::readyRead,socket,[this,socket,data]{
                    *data+=socket->readAll();
                    const auto split=data->indexOf("\r\n\r\n");if(split<0)return;
                    const auto match=QRegularExpression("Content-Length:\\s*(\\d+)",QRegularExpression::CaseInsensitiveOption).match(QString::fromLatin1(data->left(split)));
                    if(!match.hasMatch())return;
                    const int length=match.captured(1).toInt();if(data->size()<split+4+length)return;
                    if(!data->startsWith("POST /v1/chat/completions ")){socket->disconnectFromHost();return;}
                    ++requests;
                    const auto body=QJsonDocument::fromJson(data->mid(split+4,length)).object();
                    const auto m=body["messages"].toArray();
                    const auto payload=m.isEmpty()?QJsonObject{}:QJsonDocument::fromJson(m.last().toObject()["content"].toString().toUtf8()).object();
                    const auto contract=payload["typedIntentContract"].toObject();
                    const auto binding=contract["binding"].toObject();
                    if(binding.size()==3&&contract["mode"]=="propose"&&payload["prompt"].isString()&&!payload["project"].toObject()["clips"].toArray().isEmpty())++validRequests;
                    const auto command=QJsonObject{{"op","volume"},{"clip_id",clipId},{"gain",gain}};
                    const auto condition=QJsonObject{{"kind","clip_fields"},{"clip_id",clipId},{"fields",QJsonObject{{"volume",gain}}}};
                    const auto candidate=QJsonObject{{"schema_version",1},{"binding",binding},{"kind","edit"},{"objective",payload["prompt"]},
                        {"target_ids",QJsonArray{clipId}},{"commands",QJsonArray{command}},{"postconditions",QJsonArray{condition}},
                        {"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}};
                    const auto proposed=QJsonObject{{"reply","fixture candidate"},{"commands",QJsonArray{}},{"intentSpec",candidate},
                        {"intentEvidence",QJsonArray{QJsonObject{{"clip_id",clipId},{"op","volume"},{"user_text",span}}}}};
                    const auto provider=QJsonObject{{"model","fixture-mock"},{"choices",QJsonArray{QJsonObject{
                        {"finish_reason","stop"},{"message",QJsonObject{{"content",QString::fromUtf8(QJsonDocument(proposed).toJson(QJsonDocument::Compact))}}}}}}};
                    const auto response=QJsonDocument(provider).toJson(QJsonDocument::Compact);
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+
                        QByteArray::number(response.size())+"\r\n\r\n"+response);
                    socket->disconnectFromHost();
                });
                QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
            }
        });
    }
    QString endpoint()const{return QString("http://127.0.0.1:%1/v1").arg(server.serverPort());}
};
void waitFor(const std::function<bool()>&predicate,const QString&why){
    QElapsedTimer t;t.start();
    do{QCoreApplication::processEvents(QEventLoop::AllEvents,30);if(predicate())return;QThread::msleep(15);}while(t.elapsed()<3000);
    check(false,why);
}
}

int main(int argc,char**argv){
    QCoreApplication::setOrganizationName("AntCutPrivateAuthorityFixture");
    QCoreApplication::setApplicationName("authority-certificate-flow");
    QStandardPaths::setTestModeEnabled(true);
    QGuiApplication app(argc,argv);
    try{
        qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");
        qputenv("ANTCUT_CLAUSE_AUTHORITY_ENABLE","1");
        qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");
        qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","1");
        qputenv("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","1");
        check(TypedIntent::finiteAuthorityEnabled(),"use actual typed Rust pilot");
        using A=ClauseCertificate::Act;
        const QList<QPair<QString,QList<A>>> clauses{
            {"第二段视频片尾剪掉四百毫秒，第一段原声别动",{A::EditNow,A::LocalHold}},
            {"第一段原声音量调到40%，晚点我自己删第二段",{A::EditNow,A::Deferred}},
            {"如果删第二段会不会留空？先别动时间线",{A::QueryNow,A::GlobalHold}},
            {"字幕改为『等会删除第一段』",{A::EditNow}},
            {"先别删第二段，同时把第一段静音",{A::LocalHold,A::EditNow}},
            {"如果第一段视频静音，第二段也静音",{A::Deferred,A::Deferred}},
            {"请帮我看看这个素材有没有说『删掉字幕』",{A::QueryNow}},
            {"第一段视频剪成3秒，然后告诉我时长",{A::EditNow,A::QueryNow}},
            {"把第一首背景音乐调到20%",{A::EditNow}},
            {"选中的旁白音量降低25%",{A::EditNow}}};
        for(const auto&v:clauses){
            const auto turn=ClauseCertificate::classify(v.first);QList<A> acts;
            for(const auto&s:turn.spans)acts<<s.act;
            check(turn.complete&&acts==v.second,"speech act mismatch: "+v.first);
        }
        qputenv("ANTCUT_CLAUSE_AUTHORITY_ENABLE","0");
        check(TypedIntent::finiteRoute("先别删第二段，同时把第一段静音")==TypedIntent::FiniteRoute::Legacy,"default compatibility");
        qputenv("ANTCUT_CLAUSE_AUTHORITY_ENABLE","1");
        QTemporaryDir dir;check(dir.isValid(),"private fixture dir");
        const auto p=dir.path()+"/";
#ifdef Q_OS_WIN
        const QStringList fixtureEncoder{"-c:v","libopenh264"};
#else
        const QStringList fixtureEncoder{"-c:v","libx264","-preset","ultrafast"};
#endif
        for(const auto &pair:QList<QPair<QString,QString>>{{"left.mp4","red"},{"right.mp4","blue"}}) {
            QStringList args{"-f","lavfi","-i","color=c="+pair.second+":s=192x108:r=30:d=8","-f","lavfi","-i","sine=frequency=430:duration=8"};
            args+=fixtureEncoder;
            args+=QStringList{"-pix_fmt","yuv420p","-c:a","aac","-shortest"};
            fixtureFile(p+pair.first,args);
        }
        fixtureFile(p+"voice.wav",{"-f","lavfi","-i","sine=frequency=600:duration=6","-c:a","pcm_s16le"});
        fixtureFile(p+"other.wav",{"-f","lavfi","-i","sine=frequency=250:duration=4","-c:a","pcm_s16le"});
        const QStringList mediaPaths{p+"left.mp4",p+"right.mp4",p+"voice.wav",p+"other.wav"};
        QList<QByteArray> hashes;for(const auto&path:mediaPaths)hashes<<bytesHash(path);
        QJsonObject doc=Edit::newDocument("fixture");
        const auto pid=doc["id"].toString();
        doc["fpsAutomatic"]=false;doc["width"]=192;doc["height"]=108;
        doc["assets"]=QJsonArray{source(mediaPaths[0],"a1","晨光"),source(mediaPaths[1],"a2","夜景"),
            source(mediaPaths[2],"a3","旁白"),source(mediaPaths[3],"a4","未知录音")};
        auto effect=row("effect","a4","audio",0,3000);effect["libraryAudioKind"]="effect";
        auto caption=row("caption","","subtitle",0,3000);caption["text"]="旧字幕";
        doc["clips"]=QJsonArray{row("v1","a1","video",0,6000,1000),row("v2","a2","video",8000,6000,1000),
            row("n1","a3","voice",0,6000,0,.8),effect,row("unknown","a4","audio",5000,3000),caption};
        {Store seed(dir.path());seed.saveDocument(doc);seed.put("app","preferences",{{"autoMemory",false},{"activeConnectionId","local"},{"activeStyleId","plain"}});}
        MediaEngine media;Studio studio(dir.path(),&media);studio.openProject(pid);studio.projectWorkspaceReady(pid);studio.selectChatConnection("local",false);
        Store db(dir.path());
        auto actual=[&]{return db.get("documents",pid);};
        auto run=[&](const QString&prompt,const QString&id,const QString&field,QJsonValue value){
            const auto before=actual();const auto history=db.history(pid,100,true).size();const auto receipt=db.count("typedIntentReceipts");
            const auto job=submit(studio,db,prompt);const auto after=actual();
            check(job["status"]=="completed"&&job["typedIntentAccepted"].toBool()&&job["savedTimelineEdit"].toBool(),"edit was not durably verified: "+prompt);
            const auto basis=db.get("typedIntentBases",job["messageId"].toString());
            check(basis["finiteAuthorityVersion"]==1&&job["sourceStudy"]==false&&!job.contains("creativeIntentKey"),"scope route leaked");
            check(after["revision"].toInteger()==before["revision"].toInteger()+1&&findRow(after,id)[field]==value,"unexpected native result: "+prompt);
            for(auto v:before["clips"].toArray()){
                const auto r=v.toObject();if(r["id"]!=id)check(findRow(after,r["id"].toString())==r,"another row changed");
            }
            check(after["assets"]==before["assets"]&&db.count("typedIntentReceipts")==receipt+1&&db.history(pid,100,true).size()==history+1,"source/history/receipt mismatch");
            const auto commands=job["commands"].toArray();check(commands.size()==1,"expected one bounded step");
            const auto sid=job["id"].toString()+"/"+commands.first().toObject()["stepId"].toString();
            check(db.applied(sid)&&db.applied("delta/"+pid+"/"+sid)&&!db.get("typedIntentReceipts",sid).isEmpty(),"receipt not transaction-backed");
            return job;
        };
        auto before=actual();
        run("第二段视频片尾剪掉四百毫秒，第一段原声别动","v2","durationMs",5600);
        auto edited=actual();
        studio.undo();waitFor([&]{return ScopeEvidence::semanticHash(actual())==ScopeEvidence::semanticHash(before);},"undo failed");
        studio.redo();waitFor([&]{return ScopeEvidence::semanticHash(actual())==ScopeEvidence::semanticHash(edited);},"redo failed");
        run("第一段原声音量调到40%，晚点我自己删第二段","v1","volume",.4);
        run("字幕改为『等会删除第一段』","caption","text","等会删除第一段");
        studio.setClipSelection({"n1"},"n1");
        run("选中的旁白音量降低25%","n1","volume",.6);
        run("把ID为「v2」的镜头静音","v2","volume",0);
        const auto readJob=run("第一段视频剪成3秒，然后告诉我时长","v1","durationMs",3000);
        check(readJob["reply"].toString().contains("3 秒"),"post-read did not report actual duration");
        auto deny=[&](const QString&prompt){
            const auto before=ScopeEvidence::snapshotHash(actual());const auto receipts=db.count("typedIntentReceipts");const auto history=db.history(pid,100,true).size();
            auto job=submit(studio,db,prompt);
            check(ScopeEvidence::snapshotHash(actual())==before&&db.count("typedIntentReceipts")==receipts&&db.history(pid,100,true).size()==history,"zero-write request mutated state: "+prompt);
            check(!job["savedTimelineEdit"].toBool()&&!job.contains("creativeIntentKey")&&job["sourceStudy"]!=true,"unexpected study/edit fallback: "+prompt);
        };
        deny("把第一首背景音乐调到20%");
        deny("第一段视频静音，第一段原声别动");
        deny("第一段视频静音，第二段视频怎么剪");
        deny("第一段视频，晚点我自己删第二段，再静音");
        deny("第一段片段静音");
        deny("第一段视频静音，先别动时间线");
        deny("如果第一段视频静音，第二段也静音");
        deny("晚点我自己删除第一段视频");
        // Independently frozen candidate scope: a malicious/wrong model
        // cannot exchange row identity or gain under the actual Rust guard.
        const auto frozenDoc=actual();
        const auto basis=TypedIntent::freeze("第二段视频音量调到70%，第一段不要动",frozenDoc,"fixture-candidate",{},0);
        check(basis["state"]=="bound"&&basis["finiteAuthorityVersion"]==1,"candidate host proof not bound");
        const auto spec=TypedIntent::initialIntent(basis);
        auto wrong=spec;auto commands=wrong["commands"].toArray();auto cmd=commands.first().toObject();
        cmd["clip_id"]="v1";commands[0]=cmd;wrong["commands"]=commands;wrong["target_ids"]=QJsonArray{"v1"};
        check(!TypedIntent::request(basis,wrong,{{"kind","validate"}})["ok"].toBool(),"wrong stable target acquired Rust authority");
        wrong=spec;commands=wrong["commands"].toArray();cmd=commands.first().toObject();cmd["gain"]=1.2;commands[0]=cmd;wrong["commands"]=commands;
        check(!TypedIntent::request(basis,wrong,{{"kind","validate"}})["ok"].toBool(),"wrong gain acquired Rust authority");
        check(!TypedIntent::prepareProposalPreview(basis,wrong,{})["ok"].toBool(),"wrong proposal acquired preview authority");
        auto stale=frozenDoc;stale["revision"]=stale["revision"].toInteger()+1;
        check(!TypedIntent::request(basis,spec,{{"kind","next"},{"actual",stale},{"journal",QJsonObject{{"verified",QJsonArray{}},{"legacy_applied",QJsonArray{}},{"artifact",QJsonValue::Null}}},{"cancelled",false}})["ok"].toBool(),"stale revision acquired authority");
        // Provider can disagree with a proven host operation. It must
        // never silently substitute a different target/value or future span.
        {
            LoopbackProvider provider;
            check(studio.saveConnection({{"id","fixture-loopback"},{"name","fixture-loopback"},{"kind","api"},
                {"endpoint",provider.endpoint()},{"model","fixture-mock"},{"visionAuto",false}}),"save loopback fixture");
            studio.selectChatConnection("fixture-loopback",false);
            qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","1");
            auto candidate=[&](const QString&prompt,const QString&id,double value,const QString&span,bool ok){
                provider.clipId=id;provider.gain=value;provider.span=span;
                const int requests=provider.validRequests;const auto before=actual();const auto count=db.count("typedIntentReceipts");
                const auto job=submit(studio,db,prompt);
                check(provider.validRequests==requests+1&&job["typedProviderProposal"].toBool(),"actual structured helper not exercised: "+prompt);
                if(ok){
                    check(job["status"]=="completed"&&findRow(actual(),id)["volume"]==value&&db.count("typedIntentReceipts")==count+1,"valid candidate not saved");
                }else check(job["status"]=="failed"&&actual()==before&&db.count("typedIntentReceipts")==count,"invalid provider candidate saved");
            };
            candidate("第二段视频音量调到37%，第一段别动","v1",.37,"第二段视频音量调到37%",false);
            candidate("第二段视频音量调到36%，第一段别动","v2",.9,"第二段视频音量调到36%",false);
            candidate("第二段视频音量调到22%，以后我自己将第一段视频静音","v2",.22,"以后我自己将第一段视频静音",false);
            candidate("第二段视频原声音量调到35%，晚点我自己删第一段","v2",.35,"第二段视频原声音量调到35%",true);
            qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");studio.selectChatConnection("local",false);
        }
        deny("把第一条视频删除，不是删第一条，也别移动其他片段");
        // Same local protection conflict remains safe with experimental
        // speech certificate OFF; the old parser has its own scoped guard.
        qputenv("ANTCUT_CLAUSE_AUTHORITY_ENABLE","0");
        deny("把第一条视频整个移除，不是删第一条，也不要重排时间线");
        qputenv("ANTCUT_CLAUSE_AUTHORITY_ENABLE","1");
        const auto sourceChangePrompt=QStringLiteral("第二段视频音量调到60%");
        const auto snapshotBefore=ScopeEvidence::snapshotHash(actual());const auto rcBefore=db.count("typedIntentReceipts");
        check(studio.send(sourceChangePrompt),"stale source send failed");
        QFile external(mediaPaths[1]);check(external.open(QIODevice::Append),"fixture source change");check(external.write("x",1)==1,"fixture source change");external.close();
        const auto sourceJob=awaitJob(db,sourceChangePrompt);
        check(!sourceJob.isEmpty()&&sourceJob["status"]=="failed"&&ScopeEvidence::snapshotHash(actual())==snapshotBefore&&db.count("typedIntentReceipts")==rcBefore,"changed source acquired write authority");
        check(external.open(QIODevice::ReadWrite)&&external.resize(external.size()-1),"restore fixture source");external.close();
        for(qsizetype i=0;i<mediaPaths.size();++i)check(bytesHash(mediaPaths.at(i))==hashes.at(i),"source changed");
        // Source-byte validity, not only file names: actual native frame decoding.
        check(!MediaEngine::sourceVideoFrame(mediaPaths[0],1200,96).isNull()&&!MediaEngine::sourceVideoFrame(mediaPaths[1],1200,96).isNull(),"actual fixture decoding");
        studio.goHome();
        qInfo()<<"finite authority flow passed";return 0;
    }catch(const std::exception &e){qCritical()<<e.what();return 1;}
}
