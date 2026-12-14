#include "common.h"
#include "studio.h"
#include "core/store.h"
#include "core/edits.h"
#include "core/analysisinput.h"
#include "core/diagnostics.h"
#include "legacyscoped.h"
#include "media/mediaengine.h"
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QProcess>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QThread>
#include <QTemporaryDir>
#include <QDataStream>
#include <QUuid>
#include <functional>
#include <cstdio>
namespace {
void until(const std::function<bool()>&ready,const QString&label,int ms=30000){
    QElapsedTimer t;t.start();while(!ready()&&t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(3);}
    require(ready(),"timeout "+label);
}
void record(const QString&p,const QJsonObject&o){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::Truncate),"capture");const auto b=QJsonDocument(o).toJson(QJsonDocument::Indented);require(f.write(b)==b.size(),"capture");}
QString sha(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"source existed");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source SHA");return QString::fromLatin1(h.result().toHex());}
QString fixture(const QString&dir,const QString&name,const QString&color,int hz,int paddingMiB=0){
    const auto p=dir+"/"+name;
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","color="+color+":s=320x180:r=25:d=3",
        "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),
        "-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",p})==0,"synthetic real AV");
    if(paddingMiB){
        // An ISO BMFF free box makes a large independently valid source
        // without artificial wait or expensive encode. All byte proof still
        // reads the actual file, including the trailing legitimate box.
        QFile f(p);require(f.open(QIODevice::Append),"append BMFF free box");
        QDataStream stream(&f);stream.setByteOrder(QDataStream::BigEndian);stream<<quint32(paddingMiB*1024*1024+8);require(f.write("free",4)==4,"free box type");
        const QByteArray block(1024*1024,'X');for(int i=0;i<paddingMiB;++i)require(f.write(block)==block.size(),"free box bytes");
    }
    return p;
}
QJsonObject jobFor(const Store&db,const QString&pid,const QString&owner){
    for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("projectId")==pid&&j.value("prompt")==owner)return j;}return {};
}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","awaiting_input","paused"}.contains(j.value("status").toString());}
void flags(){
    for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TYPED_SESSION_ENABLE","ANTCUT_DIRECTIONAL_SOURCE_FRESH_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_FINITE_ARTIFACT_ENABLE"})qputenv(f,"0");
    qputenv("QT_QPA_PLATFORM","offscreen");qputenv("QT_QUICK_BACKEND","software");qputenv("ANTCUT_FINITE_SOURCE_FRESH_ENABLE","1");
}
}
int main(int argc,char**argv){flags();QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
try{
    require(app.arguments().size()<=2,"new isolated directory only");
    QTemporaryDir temporary;require(temporary.isValid(),"temporary scratch");
    const auto root=app.arguments().size()==2?QDir::cleanPath(app.arguments().at(1)):temporary.filePath("baseline");
    require(QDir::isAbsolutePath(root)&&!QFileInfo::exists(root)&&QDir().mkpath(root),"new synthetic fixture only");
    const QDir logs(root+"/logs");Diagnostics::Session diagnostic(logs.path());
    auto a=fixture(root,"amber-tone.mp4","orange",520,0),b=fixture(root,"violet-tone-large.mp4","purple",910,16);
    const auto ha=sha(a),hb=sha(b);const auto oldSize=QFileInfo(b).size();const auto oldMTime=QFileInfo(b).lastModified();
    MediaEngine m;Studio s(root+"/library",&m);Store db(root+"/library");s.newProject("finite byte-proof baseline");
    const auto pid=s.projectId();s.selectChatConnection("local",false);s.setActiveStyleId("none");
    s.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});
    until([&]{return db.get("documents",pid).value("clips").toArray().size()==2&&!s.busy();},"native import");
    const auto imported=db.get("documents",pid);auto assets=imported.value("assets").toArray(),rows=imported.value("clips").toArray();require(assets.size()==2&&rows.size()==2,"real two sources");
    const auto rid=rows.at(1).toObject().value("id").toString(),aid=rows.at(1).toObject().value("assetId").toString();int at=-1;
    for(int n=0;n<assets.size();++n)if(assets.at(n).toObject().value("id")==aid)at=n;
    require(at>=0,"target asset");
    auto target=assets.at(at).toObject();require(target.value("contentId")==hb&&target.value("imported")==true&&target.value("path").isString(),"actual import full-byte anchor");
    b=target.value("path").toString();
    // Alter one byte in the legitimate free box, never the render samples.
    // Restore ordinary size and modification time; on this real FS ctime
    // changes. Explicitly simulate an older stored metadata rebind retaining
    // prior contentId, to show precisely why current metadata alone cannot
    // certify the previously imported bytes. No user library involved.
    {QFile f(b);require(f.open(QIODevice::ReadWrite)&&f.seek(oldSize-8)&&f.write("Z",1)==1&&f.flush()&&f.setFileTime(oldMTime,QFileDevice::FileModificationTime),"same size/mtime mutation");}
    const auto changedSHA=sha(b);require(changedSHA!=hb&&QFileInfo(b).size()==oldSize&&QFileInfo(b).lastModified()==oldMTime,"actual byte-only SHA drift");
    const auto sig=analysisFileSignature(b);require(!sig.isEmpty(),"actual current metadata");target["contentSignature"]=sig;assets[at]=target;auto rebound=imported;rebound["assets"]=assets;
    db.saveDocument(rebound);s.openProject(pid);
    const auto before=db.get("documents",pid);
    const QString owner="请把第二段视频的音量调到37%，其余片段保持不动。";
    const auto compiled=LegacyScoped::compile(before,owner);
    require(compiled.value("command").toObject()==QJsonObject{{"type","volume"},{"clipId",rid},{"volume",.37}},"independent old finite metadata compiler proof");
    const auto prior=db.history(pid,100,true),receipts=db.list("scopedWriteReceipts");
    require(s.send(owner),"actual send "+s.error());until([&]{return terminal(jobFor(db,pid,owner));},"actual terminal");
    const auto j=jobFor(db,pid,owner),after=db.get("documents",pid);const auto commands=j.value("commands").toArray();
    const auto step=commands.isEmpty()?QString{}:j.value("id").toString()+"/"+commands.first().toObject().value("stepId").toString();
    const auto r=step.isEmpty()?QJsonObject{}:db.get("scopedWriteReceipts",step);
    QJsonArray trace;bool fullRejected=false;
    for(auto n:logs.entryList({"*.log"},QDir::Files)){
        QFile f(logs.filePath(n));require(f.open(QIODevice::ReadOnly),"actual diagnostic log");
        while(!f.atEnd()){const auto row=QJsonDocument::fromJson(f.readLine()).object(),d=row.value("data").toObject();
            if(row.value("event")!="source.finite_fresh"||d.value("jobId")!=Diagnostics::id(j.value("id")))continue;
            trace.append(d);fullRejected|=d.value("state")=="rejected"&&d.value("sourceCount")==1&&d.value("expectedBytes")==oldSize&&d.value("bytesRead")==oldSize;}
    }
    record(root+"/baseline.json",{{"imported",imported},{"before",before},{"after",after},{"job",j},{"receipt",r},{"expectedImportedSHA",hb},{"actualChangedSHA",changedSHA},{"sameSize",QFileInfo(b).size()==oldSize},{"sameMtime",QFileInfo(b).lastModified()==oldMTime},{"compiled",compiled},{"workerTrace",trace}});
    require(sha(a)==ha&&sha(b)==changedSHA,"actual source bytes unchanged by app");
    require(j.value("status")!="completed"&&ScopeEvidence::snapshotHash(after)==ScopeEvidence::snapshotHash(before)&&
        !db.hasRoundEdits(pid,j.value("id").toString())&&db.history(pid,100,true)==prior&&db.list("scopedWriteReceipts")==receipts,
        "real finite command wrote despite stale imported full-byte identity "+j.value("status").toString());
    require(fullRejected&&j.value("stage")=="finite_source_fresh_proof","stale identity reached actual full-byte rejection, not metadata-only refusal");
    std::puts("finite source baseline: all actual target bytes read and stale imported digest refused");return 0;
}catch(const std::exception&e){std::fprintf(stderr,"finite source baseline: %s\n",e.what());return 1;}}
