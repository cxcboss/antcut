// Installed Standard, actual synthetic API destination; no feature flags set
// here. Reuse existing independent source/AV/receipt fixture helpers only.
#define main finite_source_stale_fixture_main
#include "finite_source_fresh_baseline.cpp"
#undef main
#include "typedproposalproof.h"
#include "finitesourcefresh.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QProcessEnvironment>
#include <cstring>
#include <cmath>

namespace {
void settle(int ms=200){QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(2);}}
QJsonObject setup(Studio&s,Store&db,const QString&a,const QString&b,const QString&name){
    s.newProject(name);const auto pid=s.projectId();s.selectChatConnection("local",false);s.setActiveStyleId("none");
    s.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});
    until([&]{return db.get("documents",pid).value("clips").toArray().size()==2&&!s.busy();},"actual source import");
    const auto d=db.get("documents",pid);require(d.value("assets").toArray().size()==2,"actual two imported original assets");return d;
}
QJsonObject sourceFor(const QJsonObject&doc,const QString&rid){
    const auto r=ScopeEvidence::referenceRow(doc,rid);QJsonObject a;
    for(auto v:doc.value("assets").toArray())if(v.toObject().value("id")==r.value("assetId")){require(a.isEmpty(),"unique actual asset");a=v.toObject();}
    require(!a.isEmpty(),"target asset exists");return a;
}
QJsonObject clean(QJsonObject d){for(auto k:{"revision","openedAt","updatedAt"})d.remove(k);return d;}
QString stepKey(const QJsonObject&j){const auto cmd=j.value("commands").toArray();return cmd.size()==1?j.value("id").toString()+"/"+cmd.first().toObject().value("stepId").toString():QString{};}
QJsonArray phases(const QDir&logs,const QString&jid){
    QJsonArray phases;for(auto n:logs.entryList({"*.log"},QDir::Files)){
        QFile f(logs.filePath(n));require(f.open(QIODevice::ReadOnly),"actual diagnostic");
        while(!f.atEnd()){const auto r=QJsonDocument::fromJson(f.readLine()).object(),data=r.value("data").toObject();
            if(r.value("event")=="source.finite_fresh"&&data.value("jobId")==Diagnostics::id(jid))phases.append(data);}
    }return phases;
}
bool verifiedPhase(const QJsonArray&rows,qint64 bytes){
    for(auto v:rows){const auto r=v.toObject();if(r.value("state")=="verified"&&r.value("sourceCount")==1&&r.value("expectedBytes")==bytes&&r.value("bytesRead")==bytes)return true;}
    return false;
}
QJsonObject native(const Store&db,const QJsonObject&j,const QJsonObject&before,const QJsonObject&after,const QJsonObject&c,bool pilot){
    const auto pid=before.value("id").toString(),step=stepKey(j),jid=j.value("id").toString();const auto cmd=j.value("commands").toArray().first().toObject();
    auto untagged=cmd;untagged.remove("stepId");require(untagged==c&&j.value("status")=="completed"&&j.value("outcomeVerified")==true&&
        after.value("revision").toInteger()==before.value("revision").toInteger()+1,"actual one exact finite result");
    auto expected=before;const auto label=Edit::applyTimelineAction(expected,c.value("type").toString(),c);
    if(label.isEmpty())Edit::apply(expected,c.value("type").toString(),c);else Edit::updateFrameRate(expected);
    require(clean(expected)==clean(after),"all actual native peer fields/ordered rows equal exact old native semantic");
    const auto r=db.get("scopedWriteReceipts",step);const auto hist=db.history(pid,1,false),entries=db.undoEntries(pid,false,false);
    require(r.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&r.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
        r.value("exactResultHash")==LegacyScoped::resultHash(before,after,c)&&db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&
        db.hasSingleActiveAIRoundEdit(pid,jid)&&hist.size()==1&&entries.size()==1&&hist.first().toObject().value("seq")==entries.first().toObject().value("seq")&&
        entries.first().toObject().value("patch")==Edit::diff(before,after),"native transaction actual round and full uncropped patch");
    if(pilot){const auto proof=r.value("finiteSourceProof").toObject(),asset=sourceFor(before,c.value("clipId").toString());
        require(FiniteSourceFresh::receiptMatches(db,j,cmd,r)&&proof.value("sha256")==asset.value("contentId")&&proof.value("bytes")==asset.value("size")&&
            proof.value("assetId")==asset.value("id")&&proof.value("rowId")==c.value("clipId")&&!proof.contains("source")&&!proof.contains("path")&&!proof.contains("objectStamp"),"finite atomic actual source proof");
    }else require(!j.contains("finiteSourceFreshAtSend")&&!r.contains("finiteSourceProof"),"default OFF old receipt unchanged");
    require(j.value("analysis").toArray().isEmpty()&&j.value("analysisRanges").toObject().isEmpty()&&!j.value("wantsExport").toBool(),"no unrelated source analysis or derived export");
    return r;
}
class LoopFixture {
public:
    QTcpServer server;QTcpSocket*pending=nullptr;QByteArray raw;QJsonObject context;QString error;int posts=0;
    LoopFixture(){require(server.listen(QHostAddress::LocalHost),server.errorString());
        QObject::connect(&server,&QTcpServer::newConnection,&server,[&]{auto sock=server.nextPendingConnection();
            QObject::connect(sock,&QTcpSocket::readyRead,sock,[this,sock,buffer=QByteArray()]()mutable{
                buffer+=sock->readAll();const auto end=buffer.indexOf("\r\n\r\n");if(end<0)return;
                const auto headers=buffer.left(end).split('\n');int length=0;for(auto h:headers)if(h.toLower().startsWith("content-length:"))length=h.mid(15).trimmed().toInt();
                if(buffer.size()<end+4+length)return;
                if(headers.first().startsWith("GET ")){respond(sock,{{"data",QJsonArray{QJsonObject{{"id","finite-local-fixture"}}}}});return;}
                ++posts;raw=buffer.mid(end+4,length);const auto payload=QJsonDocument::fromJson(raw).object();
                for(auto v:payload.value("messages").toArray()){
                    const auto m=v.toObject();if(m.value("role")!="user")continue;const auto content=m.value("content");
                    if(content.isString())context=QJsonDocument::fromJson(content.toString().toUtf8()).object();
                    else for(auto x:content.toArray())if(x.toObject().value("type")=="text")context=QJsonDocument::fromJson(x.toObject().value("text").toString().toUtf8()).object();
                }
                if(pending)error="duplicate actual planner request";pending=sock;
            });
        });
    }
    QString url()const{return QString("http://127.0.0.1:%1/v1/chat/completions").arg(server.serverPort());}
    static void respond(QTcpSocket*s,const QJsonObject&o){const auto b=QJsonDocument(o).toJson(QJsonDocument::Compact);
        s->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+QByteArray::number(b.size())+"\r\n\r\n"+b);s->disconnectFromHost();}
    void answer(const QJsonObject&c){require(pending,"actual loopback pending");
        const auto text=QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","candidate"},{"commands",QJsonArray{c}}}).toJson(QJsonDocument::Compact));
        respond(pending,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content",text}}}}}},{"usage",QJsonObject{{"prompt_tokens",4},{"completion_tokens",3}}}});pending=nullptr;
    }
};
QString output(Studio&s,MediaEngine&m,const QString&p){s.exportTo(QUrl::fromLocalFile(p));until([&]{return QFileInfo(p).size()>1000&&!m.exporting();},"actual export",45000);return p;}
QByteArray decode(const QString&p,const QStringList&args){QProcess f;QStringList c{"-nostdin","-v","error","-i",p};c.append(args);f.start("ffmpeg",c);
    require(f.waitForFinished(30000)&&f.exitCode()==0,"actual independent decode "+QString::fromUtf8(f.readAllStandardError()));return f.readAllStandardOutput();}
double rms(const QByteArray&pcm,int startMs,int endMs){constexpr int rate=16000;const auto a=startMs*rate/1000,b=endMs*rate/1000;require(pcm.size()/2>=b&&a<b,"audio range");
    double sum=0;for(int i=a;i<b;++i){qint16 v;memcpy(&v,pcm.constData()+2*i,2);const auto d=v/32768.;sum+=d*d;}return std::sqrt(sum/(b-a));}
QJsonObject avProof(const QString&a,const QString&b,double gain){
    const auto pcmA=decode(a,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"}),pcmB=decode(b,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
    require(pcmA.size()==pcmB.size()&&pcmA.size()>=192000,"exact actual 6s audio sample count");
    const auto ratioA=rms(pcmB,400,2400)/rms(pcmA,400,2400),ratioB=rms(pcmB,3400,5400)/rms(pcmA,3400,5400);
    require(std::abs(ratioA-1.)<.04&&std::abs(ratioB-gain)<.04,"real target audio changed and peer preserved");
    const auto x=decode(a,{"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"}),y=decode(b,{"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"});
    require(x.size()==y.size()&&x.size()==150*320*180*3,"actual exact picture duration");
    double mae=0;for(qsizetype i=0;i<x.size();++i)mae+=std::abs(int(uchar(x.at(i)))-int(uchar(y.at(i))));mae/=x.size();
    require(mae<.5,"picture protected");return{{"pcmBytes",pcmA.size()},{"peerRMSRatio",ratioA},{"targetRMSRatio",ratioB},{"pictureMAE",mae},{"frames",150}};
}

void api(Studio&s,LoopFixture&loop){
    require(s.saveConnection({{"id","standard-single-loop"},{"name","isolated synthetic loop"},{"kind","api"},
        {"model","finite-local-fixture"},{"vision",false},{"visionAuto",false},{"endpoint",loop.url()}}),s.error());
    s.setActiveConnectionId("standard-single-loop");
}
void profile(){
    for(const auto& k:QProcessEnvironment::systemEnvironment().keys())
        require(!k.startsWith("ANTCUT_"),"unexpected feature environment "+k);
    require(FiniteSourceFresh::standardAvailable()&&!FiniteSourceFresh::enabled(),"installed default");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        // Wrapper must explicitly scrub flags. Do not mutate env inside test.
        profile();
        require(app.arguments().size()==2,"new private evidence directory");
        const auto root=app.arguments().at(1);
        require(QDir::isAbsolutePath(root)&&!QFileInfo::exists(root)&&QDir().mkpath(root),"new synthetic root");
        const QDir logs(root+"/logs");Diagnostics::Session diagnostic(logs.path());
        const auto a=fixture(root,"standard-amber.mp4","orange",520),b=fixture(root,"standard-violet.mp4","purple",910,40);
        const auto ha=sha(a),hb=sha(b);
        for(auto mode:QStringList{"gain","trim","ambiguous","cancel","source-drift","wrong-purpose","explicit-null-authority","hold","no-op","cancel-after-commit"}){
            const auto target=root+"/target-"+mode+".mp4";require(QFile::copy(b,target),"private copy");
            const auto lib=root+"/library-"+mode;QString pid,jid;QJsonObject before,after,job,receipt;
            const bool positive=mode=="gain"||mode=="trim",cancelSaved=mode=="cancel-after-commit";
            const auto owner=mode=="trim"?QStringLiteral("只把第二段视频保留尾部两秒，其他内容不动。"):
                mode=="ambiguous"?QStringLiteral("只把第九段视频的音量调到31%，其余片段不动。"):
                mode=="hold"?QStringLiteral("讨论一下剪辑方案，把第二段视频静音，不要动草稿"):
                mode=="no-op"?QStringLiteral("只把第二段视频的音量调到100%，其余片段不动。"):
                QStringLiteral("只把第二段视频的音量调到31%，其余片段不动。");
            LoopFixture loop;
            {
                MediaEngine m;Studio s(lib,&m);Store db(lib);
                before=setup(s,db,a,target,"standard "+mode);pid=s.projectId();api(s,loop);
                QString pre;if(positive||cancelSaved)pre=output(s,m,root+"/before-"+mode+".mp4");
                before=db.get("documents",pid);
                const auto command=LegacyScoped::compile(before,owner).value("command").toObject();
                const auto history=db.history(pid,100,true),receipts=db.list("scopedWriteReceipts");
                bool sawProof=false,acted=false;QString error;
                QJsonObject committedBeforeCancel,receiptBeforeCancel;
                QObject::connect(&s,&Studio::jobsChanged,&s,[&]{
                    try{
                        const auto j=jobFor(db,pid,owner);
                        if(j.value("status")!="running"||j.value("stage")!="finite_source_fresh_proof"||acted)return;
                        sawProof=true;
                        if(mode=="cancel"){acted=true;s.cancelJob(j.value("id").toString());}
                        if(mode=="source-drift"){
                            acted=true;const auto old=ProposalSourceProof::nativeFileStamp(target);
                            require(QFile::rename(target,target+".retired")&&QFile::copy(target+".retired",target),"replace actual source");
                            require(sha(target)==hb&&ProposalSourceProof::nativeFileStamp(target)!=old,"actual replaced object");
                        }
                    }catch(const std::exception&e){error=QString::fromUtf8(e.what());}
                });
                QObject::connect(&s,&Studio::projectChanged,&s,[&]{
                    if(!cancelSaved||acted||!sawProof||!error.isEmpty())return;
                    const auto live=jobFor(db,pid,owner);const auto id=live.value("id").toString();
                    if(live.value("status")!="running"||!db.hasRoundEdits(pid,id))return;
                    try{
                        const auto c=live.value("commands").toArray();const auto key=stepKey(live);
                        committedBeforeCancel=db.get("documents",pid);receiptBeforeCancel=db.get("scopedWriteReceipts",key);
                        record(root+"/cancel-after-commit-boundary.json",{{"job",live},{"document",committedBeforeCancel},
                            {"receipt",receiptBeforeCancel},{"history",db.history(pid,100,true)},{"posts",loop.posts}});
                        require(c.size()==1&&!key.isEmpty()&&db.applied(key)&&db.applied("delta/"+pid+"/"+key)&&
                            FiniteSourceFresh::receiptMatches(db,live,c.first().toObject(),receiptBeforeCancel)&&
                            receiptBeforeCancel.value("afterHash")==ScopeEvidence::snapshotHash(committedBeforeCancel),
                            "actual committed native round and proof receipt before cancel");
                        acted=true;s.cancelJob(id);
                    }catch(const std::exception&e){error=QString::fromUtf8(e.what());s.cancelJob(id);}
                });
                require(s.send(owner),s.error());
                if(mode=="wrong-purpose"||mode=="explicit-null-authority"){
                    // Synchronous owner acceptance survives independent job
                    // construction; corrupt the persisted purpose, not text.
                    for(const auto& v:db.list("chat/"+pid)){
                        auto o=v.toObject();
                        if(o.value("role")!="user"||o.value("text")!=owner)continue;
                        auto claim=o.value(FiniteSourceFresh::standardKey).toObject();
                        require(!claim.isEmpty(),"actual persisted purpose before dispatch");
                        if(mode=="wrong-purpose"){
                            claim["purpose"]="invalid";o[FiniteSourceFresh::standardKey]=claim;
                        }else{
                            require(!o.contains("retryBinding"),"ordinary owner does not carry retry authority");
                            o.insert("retryBinding", QJsonValue(QJsonValue::Null));
                            require(o.contains("retryBinding")&&o.value("retryBinding").isNull(),"explicit persisted null is distinct from absence");
                        }
                        db.put("chat/"+pid,o.value("id").toString(),o);acted=true;
                    }
                }
                until([&]{return terminal(jobFor(db,pid,owner))||loop.pending;},"actual Standard terminal "+mode);
                job=jobFor(db,pid,owner);jid=job.value("id").toString();after=db.get("documents",pid);
                const auto trace=phases(logs,jid);
                record(root+"/"+mode+"-preassert.json",{{"before",before},{"after",after},{"job",job},
                    {"posts",loop.posts},{"wire",QString::fromUtf8(loop.raw)},{"proof",trace},{"error",error},
                    {"sawProof",sawProof},{"acted",acted},{"receipt",db.get("scopedWriteReceipts",stepKey(job))}});
                require(error.isEmpty()&&loop.posts==0&&loop.raw.isEmpty(),"zero remote POST or raw egress "+mode);
                if(positive){
                    require(!command.isEmpty()&&sawProof&&job.value(FiniteSourceFresh::standardKey).isObject()&&
                        verifiedPhase(trace,QFileInfo(target).size()),"actual Standard proof worker read all bytes");
                    receipt=native(db,job,before,after,command,true);
                    const auto post=output(s,m,root+"/after-"+mode+".mp4");
                    QJsonObject media;
                    if(mode=="gain")media=avProof(pre,post,.31);
                    else{
                        const auto row=ScopeEvidence::referenceRow(after,command.value("clipId").toString());
                        const auto x=decode(pre,{"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"}),
                            y=decode(post,{"-map","0:v:0","-pix_fmt","rgb24","-f","rawvideo","-"});
                        const auto pcmA=decode(pre,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"}),
                            pcmB=decode(post,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
                        constexpr auto frame=320*180*3;
                        require(row.value("inMs")==1000&&row.value("durationMs")==2000&&x.size()==150*frame&&y.size()==125*frame,
                            "actual fixed tail trim two seconds, 125 frames");
                        double mae=0;for(qsizetype i=0;i<75*frame;++i)mae+=std::abs(int(uchar(x.at(i)))-int(uchar(y.at(i))));mae/=75*frame;
                        double targetMAE=0;for(qsizetype i=0;i<50*frame;++i)
                            targetMAE+=std::abs(int(uchar(x.at(100*frame+i)))-int(uchar(y.at(75*frame+i))));
                        targetMAE/=50*frame;
                        const auto peerRatio=rms(pcmB,400,2400)/rms(pcmA,400,2400),targetRatio=rms(pcmB,3300,4600)/rms(pcmA,4300,5600);
                        require(mae<.5&&targetMAE<.5&&std::abs(peerRatio-1.)<.04&&std::abs(targetRatio-1.)<.04,
                            "actual protected peer picture/audio");
                        media={{"beforeFrames",150},{"afterFrames",125},{"pcmBytes",pcmB.size()},{"peerPictureMAE",mae},{"targetPictureMAE",targetMAE},{"peerRMSRatio",peerRatio},{"targetRMSRatio",targetRatio}};
                    }
                    record(root+"/"+mode+"-media.json",media);
                    s.undoRound();require(clean(db.get("documents",pid))==clean(before),"actual round undo");
                    s.redo();require(clean(db.get("documents",pid))==clean(after),"actual round redo");
                }else if(cancelSaved){
                    const auto key=stepKey(job);const auto cmds=job.value("commands").toArray();
                    require(acted&&sawProof&&verifiedPhase(trace,QFileInfo(target).size())&&
                        job.value("status")=="cancelled"&&job.value("outcomePartial")==true&&
                        job.value("outcomeNotVerified")==true&&!job.value("outcomeVerified").toBool()&&
                        !job.value("wantsExport").toBool()&&job.value("outputPath").toString().isEmpty()&&
                        job.value("stageFile").toString().isEmpty()&&job.value("phase")=="已取消，草稿已保存",
                        "truthful actual postcommit cancellation, no export");
                    require(cmds.size()==1&&after==committedBeforeCancel&&
                        after.value("revision").toInteger()==before.value("revision").toInteger()+1&&
                        db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(key)&&db.applied("delta/"+pid+"/"+key),
                        "exactly one already saved native round retained");
                    auto expected=before;const auto label=Edit::applyTimelineAction(expected,command.value("type").toString(),command);
                    if(label.isEmpty())Edit::apply(expected,command.value("type").toString(),command);else Edit::updateFrameRate(expected);
                    require(clean(expected)==clean(after),"exact target and every peer field retained");
                    receipt=db.get("scopedWriteReceipts",key);
                    const auto proof=receipt.value("finiteSourceProof").toObject(),nativeCmd=cmds.first().toObject();
                    require(receipt==receiptBeforeCancel&&FiniteSourceFresh::receiptMatches(db,job,nativeCmd,receipt)&&
                        proof.value("sha256")==hb&&proof.value("bytes").toInteger()==QFileInfo(target).size()&&
                        receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after),
                        "exact original bytes and native proof receipt retained");
                    for(auto row:db.jobsForMessages({job.value("messageId").toString()})){
                        const auto sameOwnerJob=row.toObject();
                        require(sameOwnerJob.value("id")==jid,"cancelled owner has no derivative export job");
                    }
                    const auto savedHistory=db.history(pid,100,true),savedReceipts=db.list("scopedWriteReceipts");
                    s.retryJob(jid);settle();
                    record(root+"/cancel-after-commit-retry.json",{{"job",db.get("jobs",jid)},{"document",db.get("documents",pid)},
                        {"history",db.history(pid,100,true)},{"receipts",db.list("scopedWriteReceipts")},{"posts",loop.posts}});
                    require(db.get("jobs",jid).value("status")=="cancelled"&&db.get("documents",pid)==after&&
                        db.history(pid,100,true)==savedHistory&&db.list("scopedWriteReceipts")==savedReceipts&&loop.posts==0,
                        "consumed authorization cannot retry or replay");
                    // Separate manual test export only after proving the
                    // cancelled AI task neither requested nor made an export.
                    const auto post=output(s,m,root+"/after-cancel-saved.mp4");
                    record(root+"/cancel-after-commit-media.json",avProof(pre,post,.31));
                }else{
                    require((mode=="hold"?job.value("commands").toArray().isEmpty():
                        job.value("status")!="completed"&&!job.value("outcomeVerified").toBool())&&after==before&&
                        db.history(pid,100,true)==history&&db.list("scopedWriteReceipts")==receipts&&!db.hasRoundEdits(pid,jid),
                        "no stale/malformed/ambiguous commit "+mode);
                    if(!QStringList{"ambiguous","hold","no-op"}.contains(mode))require(acted,"actual intervention happened");
                    if(mode=="explicit-null-authority")require(!sawProof&&trace.isEmpty()&&
                        db.get("chat/"+pid,job.value("messageId").toString()).contains("retryBinding")&&
                        db.get("chat/"+pid,job.value("messageId").toString()).value("retryBinding").isNull(),
                        "tampered null fails before byte worker without normalizing persisted authority");
                }
                require(sha(a)==ha&&sha(b)==hb&&sha(target)==hb,"original synthetic media intact");
            }
            if(positive||cancelSaved){
                MediaEngine m;Studio s(lib,&m);Store db(lib);s.openProject(pid);s.resumeAfterOpen();settle();
                record(root+"/"+mode+"-cold.json",{{"after",db.get("documents",pid)},{"receipt",db.get("scopedWriteReceipts",stepKey(job))},{"posts",loop.posts},{"wire",QString::fromUtf8(loop.raw)}});
                require(clean(db.get("documents",pid))==clean(after)&&db.get("scopedWriteReceipts",stepKey(job))==receipt&&loop.posts==0,
                    "actual durable cold reopened document and receipt");
                if(cancelSaved){
                    const auto coldJob=db.get("jobs",jid);int started=0;
                    for(auto row:phases(logs,jid))if(row.toObject().value("state")=="started")++started;
                    require(coldJob.value("status")=="cancelled"&&coldJob.value("outcomePartial")==true&&
                        coldJob.value("outcomeNotVerified")==true&&!coldJob.value("outcomeVerified").toBool()&&started==1&&
                        db.hasSingleActiveAIRoundEdit(pid,jid),"cold cancelled original receipt, no rehash or replay");
                }
            }
        }
        return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"Standard single edit actual: %s\n",e.what());return 1;}
}
