// Actual new host routes; reuse the independent synthetic native media cues,
// not any blind/user-case data or product model response.
#define main timing_core_fixture_main
#include "timing_proof.cpp"
#undef main
#include "finitetiming.h"
#include "scopeevidence.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cstdlib>

namespace {
const auto gate="ANTCUT_FINITE_TIMING_ENABLE";
const QString speedOwner=QStringLiteral("把第1段主轨视频调成2倍速，其他片段保持原位。");
const QString slowOwner=QStringLiteral("把第一段主轨视频调成半倍速，其他片段不移动。");
const QString transitionOwner=QStringLiteral("在第1段和第2段主轨视频交界添加400毫秒叠化，原声不变。");
void settle(int ms=120){QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(2);}}
void until(const std::function<bool()> &p,const QString &why,int ms=20000){QElapsedTimer t;t.start();while(!p()&&t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(2);}check(p(),why);}
void save(const QString&p,const QJsonObject&o){QFile f(p);check(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(QJsonDocument(o).toJson(QJsonDocument::Indented))>0,"capture write");}
QJsonObject read(const QString&p){QFile f(p);check(f.open(QIODevice::ReadOnly),"capture read");return QJsonDocument::fromJson(f.readAll()).object();}
QJsonObject jobFor(const Store&db,const QString&pid,const QString&owner){for(auto v:db.list("jobs")){auto j=v.toObject();if(j.value("projectId")==pid&&j.value("prompt")==owner)return j;}return {};}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString());}
void putFreeAtom(const QString&p,int bytes=64){QFile f(p);check(bytes>=16&&f.open(QIODevice::Append),"free atom fixture");QByteArray box(bytes,'\0');qToBigEndian<quint32>(bytes,reinterpret_cast<uchar*>(box.data()));box.replace(4,4,"free");check(f.write(box)==box.size(),"valid free atom fixture");}
bool mutate(const QString&p){const auto n=QFileInfo(p).size();const auto mtime=QFileInfo(p).lastModified();QFile f(p);return f.open(QIODevice::ReadWrite)&&f.seek(n-8)&&f.write("Q",1)==1&&f.flush()&&f.setFileTime(mtime,QFileDevice::FileModificationTime);}
QJsonObject setup(Studio&s,Store&db,const QString&a,const QString&b,bool transition,bool sameAsset=false){
    s.newProject("synthetic timing pilot");const auto pid=s.projectId();s.selectChatConnection("local",false);s.setActiveStyleId("none");s.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});
    until([&]{return db.get("documents",pid).value("clips").toArray().size()==2&&!s.busy();},"actual original import");
    auto d=db.get("documents",pid);d["width"]=W;d["height"]=H;d["fps"]=Fps;d["formatManual"]=true;d["fpsAutomatic"]=false;auto r=d.value("clips").toArray();auto l=r.at(0).toObject(),rr=r.at(1).toObject();l["startMs"]=0;l["inMs"]=transition?0:500;l["durationMs"]=transition?2000:3000;l["volume"]=.6;
    rr["startMs"]=transition?2000:7000;rr["inMs"]=0;rr["durationMs"]=transition?2000:1000;rr["volume"]=.7;if(sameAsset)rr["assetId"]=l.value("assetId");r[0]=l;r[1]=rr;d["clips"]=r;
    // Test fixture only: deterministic gap/cut while preserving real imported
    // content hashes and actual metadata, not a production edit or receipt.
    db.transaction([&]{db.saveDocument(d);});s.openProject(pid);return db.get("documents",pid);
}
QJsonObject source(const QJsonObject&d,const QString &rid){const auto row=ScopeEvidence::referenceRow(d,rid);for(auto a:d.value("assets").toArray())if(a.toObject().value("id")==row.value("assetId"))return a.toObject();return {};}
QJsonObject commitProof(const Store&db,const QJsonObject&before,const QJsonObject&after,const QJsonObject&j,int expectedFiles,int expectedRows){
    const auto pid=before.value("id").toString(),jid=j.value("id").toString(),step=FiniteTiming::step(j);const auto op=FiniteTiming::parse(j.value("prompt").toString(),before).operation;const auto expected=TimingProof::prepare(before,op);
    check(j.value("status")=="completed"&&j.value("outcomeVerified")==true&&FiniteTiming::committed(db,j)&&!expected.isEmpty()&&stable(expected)==stable(after)&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,"actual host result and receipt");
    check(db.applied(step)&&db.applied("delta/"+pid+"/"+step)&&db.hasSingleActiveAIRoundEdit(pid,jid),"actual atomic step/history");const auto e=db.undoEntries(pid,false,false);check(e.size()==1&&e.first().toObject().value("patch")==Edit::diff(before,expected),"actual exact native patch");
    const auto receipt=db.get(FiniteTiming::receiptSpace(),step);const auto sources=receipt.value("sources").toArray();check(sources.size()==expectedFiles,"only authorized original files proven");int rows=0;qint64 bytes=0;for(auto v:sources){const auto desc=v.toObject();check(!desc.contains("path")&&!desc.contains("signature")&&!desc.contains("objectStamp"),"private path or raw object stamp persisted in receipt");bytes+=desc.value("bytes").toInteger();for(auto b:desc.value("rows").toArray()){const auto binding=b.toObject();const auto aid=binding.value("assetId");const auto rid=binding.value("rowId").toString();const auto a=source(before,rid);check(a.value("id")==aid&&a.value("contentId")==desc.value("sha256")&&a.value("size")==desc.value("bytes"),"source row/current imported evidence");++rows;}}
    check(rows==expectedRows&&!j.value("sourceStudy").toBool()&&j.value("analysis").toArray().isEmpty()&&!j.value("wantsExport").toBool()&&!db.get("jobHeads",jid).contains("finiteTimingAtSend"),"no provider or unneeded source/jobhead leakage");
    auto r=receipt;r["expectedBytes"]=bytes;return r;
}
QJsonArray sourcePhases(const QString&dir,const QString&jid){QJsonArray a;QDir d(dir);for(const auto &n:d.entryList({"*.log"},QDir::Files)){QFile f(d.filePath(n));if(!f.open(QIODevice::ReadOnly))continue;while(!f.atEnd()){const auto x=QJsonDocument::fromJson(f.readLine()).object(),v=x.value("data").toObject();if(x.value("event")=="source.finite_timing"&&v.value("jobId")==Diagnostics::id(jid))a.append(v);}}return a;}
bool verifiedPhase(const QJsonArray&a,int n,qint64 bytes){for(auto v:a){const auto x=v.toObject();if(x.value("state")=="verified"&&x.value("sourceCount")==n&&x.value("bytesRead")==bytes)return true;}return false;}
void parserUnit(){auto d=doc();check(FiniteTiming::parse(speedOwner,d).status==FiniteTiming::Status::Bound&&FiniteTiming::parse(slowOwner,d).status==FiniteTiming::Status::Bound,"direct exact fixed-placement grammar");
    for(auto p:QStringList{"把第1段视频调成2倍速","把第1段主轨视频调成2倍速，其他片段不动，添加字幕","把第1段主轨视频调成2倍速，原声不变，其他片段不动","把第1段主轨视频调成2倍速？","把第1段主轨视频调成2 0倍速，其他片段不动","把第8段视频调成2倍速，其他片段不动","把第1段视频调成1倍速，其他片段不动","把第1段主轨视频调成2倍速，导出"})check(FiniteTiming::parse(p,d).status!=FiniteTiming::Status::Bound,"unsafe grammar accepted "+p);
    auto a=row(d,"a"),b=row(d,"b");a["inMs"]=0;a["durationMs"]=2000;b["startMs"]=2000;b["durationMs"]=2000;d=replace(replace(d,a),b);check(FiniteTiming::parse(transitionOwner,d).status==FiniteTiming::Status::Bound,"exact adjacent transition grammar");
    for(auto p:QStringList{"在第1段和第3段主轨视频交界添加400毫秒叠化","在第1段和第2段主轨视频交界添加1200毫秒叠化","在第1段和第2段主轨视频交界添加80毫秒叠化","在第1段和第2段主轨视频交界添加转场","在第1段和第2段主轨视频交界添加400毫秒淡黑"})check(FiniteTiming::parse(p,d).status!=FiniteTiming::Status::Bound,"unsafe transition accepted "+p);
    b["startMs"]=2010;check(FiniteTiming::parse(transitionOwner,replace(d,b)).status!=FiniteTiming::Status::Bound,"gap accepted");std::cout<<"PASS timing exact owner grammar, explicit fixed placement, adjacency, ambiguous/extra/contradictory protection refused\n";
}
void child(const QStringList&args){QProcess p;p.setProcessChannelMode(QProcess::MergedChannels);p.start(QCoreApplication::applicationFilePath(),args);check(p.waitForStarted()&&p.waitForFinished(40000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"actual subprocess "+QString::fromUtf8(p.readAll()));}
void coldSeed(const QString&root,const QString&a,const QString&b,bool ready){check(QDir().mkpath(root),"cold root");qputenv(gate,"1");MediaEngine m;Studio s(root+"/lib",&m);Store db(root+"/lib");const auto before=setup(s,db,a,b,false);const auto pid=before.value("id").toString();QObject::connect(&s,&Studio::jobsChanged,&s,[&]{const auto j=jobFor(db,pid,speedOwner);if(j.value("status")!="running"||j.value("stage")!=(ready?"finite_timing_execute":"finite_timing_hash"))return;check(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&!db.hasRoundEdits(pid,j.value("id").toString()),"cold seed before real write");save(root+"/seed.json",{{"before",before},{"job",j}});std::_Exit(0);});check(s.send(speedOwner),"cold send");settle(15000);check(false,"cold stage absent");}
void coldCheck(const QString&root){const auto seed=read(root+"/seed.json"),before=seed.value("before").toObject();const auto pid=before.value("id").toString();qputenv(gate,"1");MediaEngine m;Studio s(root+"/lib",&m);Store db(root+"/lib");s.openProject(pid);s.resumeAfterOpen();until([&]{return terminal(jobFor(db,pid,speedOwner));},"actual interrupted cold terminal");const auto j=jobFor(db,pid,speedOwner);s.retryJob(j.value("id").toString());settle();check(j.value("status")!="completed"&&db.list(FiniteTiming::receiptSpace()).isEmpty()&&!db.hasRoundEdits(pid,j.value("id").toString())&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"cold did not recreate owner permit");save(root+"/cold-check.json",{{"job",j},{"actual",db.get("documents",pid)}});}
void runActual(const QString &root){check(!QFileInfo::exists(root)&&QDir().mkpath(root),"isolated new synthetic root");const auto varied=root+"/source-varied.mp4",peer=root+"/source-peer.mp4",red=root+"/source-red.mp4",blue=root+"/source-blue.mp4",logs=root+"/logs";makeVaried(varied);makeColor(peer,"white",1120,2);makeColor(red,"red",220,3);makeColor(blue,"blue",880,3);putFreeAtom(varied);const auto h1=sha(varied),h2=sha(peer),h3=sha(red),h4=sha(blue);Diagnostics::Session diag(logs);QJsonArray report;
    for(const auto &mode:QStringList{"fast","slow","transition","same-source","invalid-no-fixed","invalid-gap","cancel-hash","cancel-ready","stale-full-bytes","late-source-drift","manual-same-rev","switch-away-back","cancel-after-save","legacy-off"}){
        const bool tr=QStringList{"transition","same-source","invalid-gap"}.contains(mode),positive=QStringList{"fast","slow","transition","same-source"}.contains(mode);qputenv(gate,mode=="legacy-off"?"0":"1");const auto a=root+"/case-"+mode+".mp4";check(QFile::copy(tr?red:varied,a),"actual per-case source copy");const auto b=tr?blue:peer,original=sha(a),other=sha(b);auto prompt=tr?transitionOwner:mode=="slow"?slowOwner:speedOwner;if(mode=="invalid-no-fixed")prompt="把第1段主轨视频调成2倍速。";const auto lib=root+"/lib-"+mode;
        QJsonObject before,after,j,receipt,foreign;QString pid,peerPid;bool acted=false;QJsonArray history;{
            MediaEngine m;Studio s(lib,&m);Store db(lib);before=setup(s,db,a,b,tr,mode=="same-source");pid=before.value("id").toString();s.newProject("protected other project");peerPid=s.projectId();foreign=db.get("documents",peerPid);s.openProject(pid);before=db.get("documents",pid);
            if(mode=="invalid-gap"){auto rr=before.value("clips").toArray().at(1).toObject();rr["startMs"]=2010;before=replace(before,rr);db.transaction([&]{db.saveDocument(before);});s.openProject(pid);before=db.get("documents",pid);}
            if(mode=="stale-full-bytes"){check(mutate(a)&&sha(a)!=original,"actual preserved-size byte mutation");auto aa=before.value("assets").toArray();for(qsizetype i=0;i<aa.size();++i){auto as=aa.at(i).toObject();if(as.value("path")==QFileInfo(a).canonicalFilePath()){as["contentSignature"]=analysisFileSignature(a);aa[i]=as;}}before["assets"]=aa;db.transaction([&]{db.saveDocument(before);});s.openProject(pid);before=db.get("documents",pid);}
            history=db.history(pid,100,true);
            if(mode=="legacy-off"){
                const auto r=before.value("clips").toArray().first().toObject();s.perform("setSpeed",QVariantMap{{"clipId",r.value("id").toString()},{"speed",2.}});after=db.get("documents",pid);check(after.value("revision").toInteger()==before.value("revision").toInteger()+1&&row(after,r.value("id").toString()).value("speed")==2&&db.list(FiniteTiming::receiptSpace()).isEmpty(),"legacy actual manual unaffected");report.append(QJsonObject{{"case",mode},{"before",before},{"after",after}});continue;
            }
            QObject::connect(&s,&Studio::jobsChanged,&s,[&]{const auto live=jobFor(db,pid,prompt);if(live.value("status")!="running"||acted)return;const auto stage=live.value("stage");const auto jid=live.value("id").toString();if(mode=="cancel-hash"&&stage=="finite_timing_hash"){acted=true;s.cancelJob(jid);}else if(stage=="finite_timing_execute"){
                    if(mode=="cancel-ready"){acted=true;s.cancelJob(jid);}else if(mode=="late-source-drift"){acted=true;check(mutate(a),"late actual source mutation");}else if(mode=="manual-same-rev"){acted=true;auto d=db.get("documents",pid);d["name"]="actual manual peer title";db.transaction([&]{db.saveDocument(d);});}else if(mode=="switch-away-back"){acted=true;s.openProject(peerPid);s.openProject(pid);}}
            });
            QObject::connect(&s,&Studio::feedbackPosted,&s,[&](const QString&message,bool){if(mode=="cancel-after-save"&&!acted&&message.startsWith("已保存 · 常规变速")){acted=true;s.cancelJob(jobFor(db,pid,prompt).value("id").toString());}});
            check(s.send(prompt),"actual owner send "+mode);until([&]{return terminal(jobFor(db,pid,prompt));},"real timing terminal "+mode);j=jobFor(db,pid,prompt);after=db.get("documents",pid);const auto pidPeer=peerPid;check(stable(db.get("documents",pidPeer))==stable(foreign),"protected separate project");
            if(positive){const int files=mode=="transition"?2:1,rows=tr?2:1;receipt=commitProof(db,before,after,j,files,rows);check(verifiedPhase(sourcePhases(logs,j.value("id").toString()),files,receipt.value("expectedBytes").toInteger()),"actual exact related bytes diagnostics");
                if(mode=="fast"||mode=="slow"||mode=="transition"){
                    const auto out=root+"/actual-"+mode+".mp4";const auto r=render(after,out,tr?4000:8000);
                    if(tr){const auto hard=render(before,root+"/actual-cut-control.mp4",4000);const auto mid=pixel(r,2.2);check(mid.r>40&&mid.b>40&&mid.g<60&&r.pcm==hard.pcm,"actual native dissolve + original audio");}
                    else{const auto times=mode=="fast"?QList<double>{.12,.4,1.,1.4}:QList<double>{.35,1.5,3.5,5.5};const QList<int> hz{220,440,690,880};for(int i=0;i<4;++i){color(r,times[i],i);audio(r,times[i],mode=="fast"?.1:.2,hz[i]);}audio(r,7.5,.2,1120);}
                }
                s.undoRound();check(stable(db.get("documents",pid))==stable(before),"actual host native undo");
            }else if(mode=="cancel-after-save"){check(acted&&j.value("status")=="cancelled"&&j.value("outcomePartial")==true&&db.hasRoundEdits(pid,j.value("id").toString())&&!db.get(FiniteTiming::receiptSpace(),FiniteTiming::step(j)).isEmpty(),"truthful cancelled after real save");}
            else {const auto expected=mode=="manual-same-rev"?QString("actual manual peer title"):before.value("name").toString();auto prior=before;prior["name"]=expected;check(j.value("status")!="completed"&&stable(after)==stable(prior)&&db.history(pid,100,true)==history&&db.list(FiniteTiming::receiptSpace()).isEmpty()&&!db.hasRoundEdits(pid,j.value("id").toString()),"negative actual zero new document/history "+mode);if(QStringList{"cancel-hash","cancel-ready","late-source-drift","manual-same-rev","switch-away-back"}.contains(mode))check(acted,"negative injection occurred");}
        }
        if(positive){MediaEngine m;Studio s(lib,&m);Store db(lib);s.openProject(pid);s.redo();check(stable(db.get("documents",pid))==stable(after),"cold redo exact actual host");}
        check(sha(b)==other,"original peer bytes intact");if(mode!="stale-full-bytes"&&mode!="late-source-drift")check(sha(a)==original,"original native source bytes intact");report.append(QJsonObject{{"case",mode},{"before",before},{"after",after},{"job",j},{"receipt",receipt},{"sourcePhases",sourcePhases(logs,j.value("id").toString())}});save(root+"/outcomes.json",{{"cases",report}});
        std::cout<<"PASS actual timing host "<<mode.toStdString()<<'\n';
    }
    child({"--cold-seed",root+"/cold-hash",varied,peer,"hash"});child({"--cold-check",root+"/cold-hash"});child({"--cold-seed",root+"/cold-ready",varied,peer,"ready"});child({"--cold-check",root+"/cold-ready"});check(sha(varied)==h1&&sha(peer)==h2&&sha(red)==h3&&sha(blue)==h4,"original input seed bytes unchanged");std::cout<<"PASS actual cold hash and ready no replay\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);try{const auto args=app.arguments();if(args.size()==6&&args[1]=="--cold-seed"){coldSeed(args[2],args[3],args[4],args[5]=="ready");return 0;}if(args.size()==3&&args[1]=="--cold-check"){coldCheck(args[2]);return 0;}parserUnit();if(args.contains("--unit"))return 0;if(QStandardPaths::findExecutable("ffmpeg").isEmpty())return 77;QTemporaryDir tmp;check(tmp.isValid(),"actual scratch");const auto root=args.size()==2?args[1]:tmp.filePath("actual");runActual(root);return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
