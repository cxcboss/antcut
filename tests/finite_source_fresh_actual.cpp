// Independent W19 finite existing-source actual Studio gate. Reuse only
// the novel synthetic fixture helpers; no prior blind or user data.
#define main finite_source_stale_fixture_main
#include "finite_source_fresh_baseline.cpp"
#undef main
#include "core/diagnostics.h"
#include "typedproposalproof.h"
#include "finitesourcefresh.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QImage>
#include <cstring>
#include <cmath>

namespace {
constexpr auto gate="ANTCUT_FINITE_SOURCE_FRESH_ENABLE";
QJsonObject readRecord(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"read capture");return QJsonDocument::fromJson(f.readAll()).object();}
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
bool mutate(const QString&p){const auto n=QFileInfo(p).size();const auto mtime=QFileInfo(p).lastModified();QFile f(p);
    return f.open(QIODevice::ReadWrite)&&f.seek(n-8)&&f.write("Z",1)==1&&f.flush()&&f.setFileTime(mtime,QFileDevice::FileModificationTime);}
const QString coldOwner="只把第二段视频的音量设为43%，其他内容不动。";
void runChild(const QStringList&args){QProcess p;p.setProcessChannelMode(QProcess::MergedChannels);p.start(QCoreApplication::applicationFilePath(),args);
    require(p.waitForStarted(5000)&&p.waitForFinished(40000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"actual subprocess "+args.join(" ")+" "+QString::fromUtf8(p.readAll()));}
void coldSeed(const QString&root,const QString&a,const QString&b,bool beforePlan){
    require(QDir().mkpath(root),"actual cold store");qputenv(gate,"1");
    MediaEngine m;Studio s(root+"/library",&m);Store db(root+"/library");const auto before=setup(s,db,a,b,"cold finite source");const auto pid=s.projectId();
    const auto history=db.history(pid,100,true),receipts=db.list("scopedWriteReceipts");
    QObject::connect(&s,&Studio::jobsChanged,&s,[&]{const auto j=jobFor(db,pid,coldOwner);
        if(beforePlan||j.value("stage")!="finite_source_fresh_proof"||j.value("status")!="running")return;
        require(j.value("finiteSourceFreshAtSend").toObject().value("state")=="bound"&&j.value("commands").toArray().size()==1&&
            db.get("documents",pid)==before&&db.history(pid,100,true)==history&&db.list("scopedWriteReceipts")==receipts,"cold process actual proof-stage zero write");
        record(root+"/seed.json",{{"before",before},{"job",j},{"history",history},{"receipts",receipts},{"a",sha(a)},{"b",sha(b)}});std::_Exit(0);
    });
    require(s.send(coldOwner),"actual cold owner send");
    if(beforePlan){QJsonObject owner;for(auto v:db.list("chat/"+pid)){const auto o=v.toObject();if(o.value("text")==coldOwner&&o.value("role")=="user")owner=o;}
        require(!owner.isEmpty()&&owner.value("finiteSourceFreshAtSend").toObject().value("state")=="bound"&&jobFor(db,pid,coldOwner).isEmpty(),"real pending persisted owner before planning");
        record(root+"/seed.json",{{"before",before},{"owner",owner},{"history",history},{"receipts",receipts},{"a",sha(a)},{"b",sha(b)}});std::_Exit(0);}
    settle(15000);require(false,"actual cold proof stage missing");
}
void coldCheck(const QString&root,const QString&a,const QString&b){
    const auto seed=readRecord(root+"/seed.json"),before=seed.value("before").toObject();const auto pid=before.value("id").toString();qputenv(gate,"1");
    MediaEngine m;Studio s(root+"/library",&m);Store db(root+"/library");s.openProject(pid);s.resumeAfterOpen();
    until([&]{return terminal(jobFor(db,pid,coldOwner));},"real cold refusal");
    auto j=jobFor(db,pid,coldOwner);s.retryJob(j.value("id").toString());settle();j=jobFor(db,pid,coldOwner);const auto after=db.get("documents",pid);
    require(j.value("status")!="completed"&&!j.value("outcomeVerified").toBool()&&terminal(j)&&
        ScopeEvidence::snapshotHash(before)==ScopeEvidence::snapshotHash(after)&&db.history(pid,100,true)==seed.value("history")&&
        db.list("scopedWriteReceipts")==seed.value("receipts")&&!db.hasRoundEdits(pid,j.value("id").toString())&&sha(a)==seed.value("a")&&sha(b)==seed.value("b"),"cold owner permit not recreated");
    record(root+"/cold-check.json",{{"job",j},{"before",before},{"after",after}});
}
}
int main(int argc,char**argv){flags();QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
try{
    if(app.arguments().size()==6&&app.arguments().at(1)=="--cold-seed"){coldSeed(app.arguments().at(2),app.arguments().at(3),app.arguments().at(4),app.arguments().at(5)=="owner");return 0;}
    if(app.arguments().size()==5&&app.arguments().at(1)=="--cold-check"){coldCheck(app.arguments().at(2),app.arguments().at(3),app.arguments().at(4));return 0;}
    require(app.arguments().size()<=2,"optional synthetic capture directory");
    QTemporaryDir temporary;require(temporary.isValid(),"temporary scratch");
    const auto root=app.arguments().size()==2?QDir::cleanPath(app.arguments().at(1)):temporary.filePath("actual");
    require(QDir::isAbsolutePath(root)&&!QFileInfo::exists(root)&&QDir().mkpath(root),"new private synthetic root");
    const QDir logs(root+"/logs");Diagnostics::Session diagnostic(logs.path());
    const auto a=fixture(root,"amber-original.mp4","orange",520),b=fixture(root,"violet-original.mp4","purple",910,40),ha=sha(a),hb=sha(b);
    QJsonArray outcomes;
    for(auto mode:QStringList{"off-positive","gain-positive","trim-positive","remote-positive","remote-wrong","cancel-start","cancel-ready",
        "replace-before","byte-drift-ready","manual-same-rev","relink-ready","switch-away-back"}){
        qputenv(gate,mode=="off-positive"?"0":"1");
        const auto target=root+"/target-"+mode+".mp4";require(QFile::copy(b,target),"isolated case source");
        const auto wantSha=sha(target);require(wantSha==hb,"actual identical synthetic input");
        const auto lib=root+"/library-"+mode;QString pid,rid,aid,jid,foreignId,fixtureError;QJsonObject before,after,j,receipt,expected,foreign,renderMetrics;
        bool sawProof=false,acted=false,sawReady=false;QByteArray raw;
        const bool positive=QStringList{"off-positive","gain-positive","trim-positive","remote-positive"}.contains(mode);
        const auto owner=mode=="trim-positive"?QStringLiteral("只把第二段视频保留尾部两秒，其他内容不动。"):
            QStringLiteral("只把第二段视频的音量调到31%，其余片段不动。");
        {
            MediaEngine m;Studio s(lib,&m);Store db(lib);LoopFixture loop;
            before=setup(s,db,a,target,"native "+mode);pid=s.projectId();const auto rows=before.value("clips").toArray();rid=rows.at(1).toObject().value("id").toString();
            const auto asset=sourceFor(before,rid);aid=asset.value("id").toString();require(asset.value("contentId")==wantSha&&asset.value("size").toInteger()==QFileInfo(target).size(),"actual imported SHA/size");
            if(mode=="switch-away-back"){s.newProject("other project");foreignId=s.projectId();foreign=db.get("documents",foreignId);s.openProject(pid);before=db.get("documents",pid);}
            const auto compiled=LegacyScoped::compile(before,owner),command=compiled.value("command").toObject();
            require(command.value("clipId")==rid&&command.value("type")==(mode=="trim-positive"?"trim":"volume"),"exact independent legal finite grammar "+mode);
            if(mode=="remote-positive"||mode=="remote-wrong"){
                require(s.saveConnection({{"id","fresh-finite-loop"},{"name","isolated synthetic loop"},{"kind","api"},{"model","finite-local-fixture"},{"vision",false},{"visionAuto",false},{"endpoint",loop.url()}}),s.error());
                s.setActiveConnectionId("fresh-finite-loop");
            }
            QString preRender;
            if(mode=="gain-positive")preRender=output(s,m,root+"/before-gain.mp4");
            before=db.get("documents",pid);expected=before;const auto history=db.history(pid,100,true),oldReceipts=db.list("scopedWriteReceipts");
            QObject::connect(&s,&Studio::jobsChanged,&s,[&]{
                try{
                    const auto live=jobFor(db,pid,owner);if(live.value("status")!="running")return;
                    const auto jobId=live.value("id").toString();
                    if(live.value("stage")=="finite_source_fresh_proof"){
                        sawProof=true;
                        if(acted)return;
                        if(mode=="cancel-start"){acted=true;s.cancelJob(jobId);}
                        if(mode=="replace-before"){
                            acted=true;const auto original=ProposalSourceProof::nativeFileStamp(target);const auto time=QFileInfo(target).lastModified();
                            const auto retired=target+".retired";require(QFile::rename(target,retired)&&QFile::copy(retired,target),"real different object path");
                            QFile f(target);require(f.open(QIODevice::ReadWrite)&&f.setFileTime(time,QFileDevice::FileModificationTime),"same mtime replacement");f.close();
                            require(sha(target)==wantSha&&ProposalSourceProof::nativeFileStamp(target)!=original,"actual same-byte different file identity");
                        }
                        return;
                    }
                    if(!sawProof||live.value("stage")!="execute")return;sawReady=true;if(acted)return;
                    if(mode=="cancel-ready"){acted=true;s.cancelJob(jobId);}
                    if(mode=="byte-drift-ready"){
                        acted=true;const auto size=QFileInfo(target).size();const auto mtime=QFileInfo(target).lastModified();const auto stamp=ProposalSourceProof::nativeFileStamp(target);
                        const bool wrote=mutate(target);
#ifdef Q_OS_WIN
                        // Actual held READ share may prevent any change. In
                        // this case stop the still-valid authorized edit.
                        require(!wrote&&ProposalSourceProof::nativeFileStamp(target)==stamp&&sha(target)==wantSha,"actual Windows held writer exclusion");
                        s.cancelJob(jobId);
#else
                        require(wrote&&QFileInfo(target).size()==size&&QFileInfo(target).lastModified()==mtime&&
                            sha(target)!=wantSha&&ProposalSourceProof::nativeFileStamp(target)!=stamp,"actual same size and mtime byte drift while held");
#endif
                    }
                    if(mode=="manual-same-rev"){acted=true;auto rows=expected.value("clips").toArray();auto peer=rows.first().toObject();peer["volume"]=.67;rows[0]=peer;expected["clips"]=rows;db.saveDocument(expected);}
                    if(mode=="relink-ready"){
                        acted=true;auto assets=expected.value("assets").toArray();for(int n=0;n<assets.size();++n){auto item=assets.at(n).toObject();if(item.value("id")!=aid)continue;
                            const auto path=QFileInfo(b).canonicalFilePath();item["path"]=path;item["contentId"]=hb;item["contentSignature"]=analysisFileSignature(path);assets[n]=item;}
                        expected["assets"]=assets;db.saveDocument(expected);
                    }
                    if(mode=="switch-away-back"){acted=true;s.openProject(foreignId);s.openProject(pid);}
                }catch(const std::exception&e){fixtureError=QString::fromUtf8(e.what());}
            });
            require(s.send(owner),s.error());
            if(mode=="remote-positive"||mode=="remote-wrong"){
                until([&]{return loop.pending||terminal(jobFor(db,pid,owner));},"actual bounded loopback");
                require(loop.pending&&!loop.context.isEmpty()&&loop.error.isEmpty(),"real actual planner reached");
                raw=loop.raw;const auto p=loop.context.value("project").toObject();const auto clip=p.value("clips").toArray();
                require(clip.size()==1&&clip.first().toObject().value("id")==rid&&p.value("assets").toArray().size()<=1&&
                    !raw.contains("finiteSourceFresh")&&!raw.contains("finiteSourceProof")&&!raw.contains("objectStamp")&&!raw.contains(wantSha.toUtf8())&&
                    !raw.contains(a.toUtf8())&&!raw.contains(target.toUtf8())&&!raw.contains("amber-original.mp4"),"actual wire target-only; no new local marker/hash/path");
                auto result=command;if(mode=="remote-wrong")result["clipId"]=before.value("clips").toArray().first().toObject().value("id");
                loop.answer(result);
            }
            until([&]{return terminal(jobFor(db,pid,owner));},"actual terminal "+mode);
            require(fixtureError.isEmpty(),fixtureError);settle();j=jobFor(db,pid,owner);jid=j.value("id").toString();after=db.get("documents",pid);
            if(positive){
                receipt=native(db,j,before,after,command,mode!="off-positive");
                if(mode=="gain-positive"){const auto out=output(s,m,root+"/after-gain.mp4");renderMetrics=avProof(preRender,out,.31);}
                if(mode!="off-positive")require(sawProof&&sawReady&&verifiedPhase(phases(logs,jid),QFileInfo(target).size()),"actual one worker reads exact related bytes");
                require(sha(target)==wantSha&&sha(a)==ha,"original media untouched");
                s.undoRound();require(clean(db.get("documents",pid))==clean(before),"native undo all rows");
                s.redo();require(clean(db.get("documents",pid))==clean(after),"native redo all rows");
            }else{
                require(j.value("status")!="completed"&&!j.value("outcomeVerified").toBool()&&
                    ScopeEvidence::snapshotHash(after)==ScopeEvidence::snapshotHash(expected)&&db.history(pid,100,true)==history&&
                    db.list("scopedWriteReceipts")==oldReceipts&&!db.hasRoundEdits(pid,jid),"actual no stale or invalid write "+mode);
                if(mode!="remote-wrong")require(sawProof&&acted,"actual intended lifecycle intervention occurred");
                if(mode=="cancel-ready"||mode=="byte-drift-ready"||mode=="manual-same-rev"||mode=="relink-ready"||mode=="switch-away-back")require(sawReady,"worker returned actual held object before intervention");
                if(!foreignId.isEmpty())require(ScopeEvidence::snapshotHash(db.get("documents",foreignId))==ScopeEvidence::snapshotHash(foreign),"foreign project untouched");
                s.retryJob(jid);settle();require(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(after)&&db.history(pid,100,true)==history,"required marker cannot replay");
            }
            if(mode=="remote-positive"||mode=="remote-wrong")require(loop.posts==1,"exactly one actual synthetic model POST");
            require(sha(a)==ha&&sha(b)==hb,"untargeted source and original synthetic reference bytes unchanged");
        }
        if(positive){MediaEngine m;Studio s(lib,&m);Store db(lib);s.openProject(pid);s.resumeAfterOpen();
            require(clean(db.get("documents",pid))==clean(after),"durable cold reopened exact document");}
        const auto trace=phases(logs,jid);
        QJsonObject result{{"mode",mode},{"before",before},{"after",after},{"job",j},{"receipt",receipt},{"diagnostic",trace},{"render",renderMetrics},
            {"sawProof",sawProof},{"sawReady",sawReady},{"acted",acted}};
        if(!raw.isEmpty())result["syntheticWire"]=QString::fromUtf8(raw);record(root+"/"+mode+".json",result);outcomes.append(QJsonObject{{"mode",mode},{"status",j.value("status")}});
        std::printf("%s %s\n",qPrintable(mode),qPrintable(j.value("status").toString()));std::fflush(stdout);
    }
    for(auto phase:QStringList{"owner","proof"}){
        const auto cold=root+"/cold-"+phase;
        runChild({"--cold-seed",cold,a,b,phase});runChild({"--cold-check",cold,a,b});
    }
    record(root+"/summary.json",{{"outcomes",outcomes},{"sourceA",ha},{"sourceB",hb},{"coldOwner","fail-closed"},{"coldProof","fail-closed"}});
    std::puts("finite existing source native actual proof complete");return 0;
}catch(const std::exception&e){std::fprintf(stderr,"finite existing source actual: %s\n",e.what());return 1;}}
