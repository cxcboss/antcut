// New independent native Home privacy/authority test. Original home_workflow
// remains unchanged; these focused tests have a distinct observable oracle.
#include "common.h"
#include "core/store.h"
#include "homescope.h"
#include "media/mediaengine.h"
#include "studio.h"
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QHostAddress>
#include <QPointer>
#include <QProcess>
#include <QCryptographicHash>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>
#include <functional>

namespace {
QString captureDirectory;
int captureSequence=0;
QString fixturePattern(const QString&name){
    const auto root=qEnvironmentVariable("ANTCUT_HOME_SCOPE_CAPTURE");
    if(root.isEmpty())return QDir::temp().filePath("home-scope-"+name+"-XXXXXX");
    require(QDir().mkpath(root),"explicit capture root");
    return QDir(root).filePath("home-scope-"+name+"-XXXXXX");
}
void retain(QTemporaryDir&area){
    require(area.isValid(),"isolated native Home fixture");
    captureSequence=0;
    captureDirectory.clear();
    if(!qEnvironmentVariable("ANTCUT_HOME_SCOPE_CAPTURE").isEmpty()){
        area.setAutoRemove(false);captureDirectory=area.path();
    }
}
void capture(const QString&label,const QByteArray&bytes){
    if(captureDirectory.isEmpty())return;
    QFile file(QDir(captureDirectory).filePath(QString("%1-%2.json").arg(++captureSequence,4,10,QChar('0')).arg(label)));
    require(file.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&file.write(bytes)==bytes.size(),"save synthetic evidence");
}
void nativeState(const Store&db,const QString&label,const QString&prompt={}){
    if(captureDirectory.isEmpty())return;
    const QJsonObject state{{"prompt",prompt},{"documents",db.list("documents")},{"projects",db.list("projects")},
        {"folders",db.list("folders")},{"jobs",db.list("jobs")},{"jobHeads",db.list("jobHeads")},
        {"ownerMessages",db.list("chat/home")},{"organizationReceipts",db.list("homeOrganizationReceipts")},
        {"memories",db.list("memory")},{"exports",db.list("exports")}};
    capture(label,QJsonDocument(state).toJson(QJsonDocument::Indented));
}

bool terminal(const QJsonObject& j){
    return QStringList{"completed","failed","cancelled","awaiting_input"}.contains(j.value("status").toString());
}
void wait(const std::function<bool()>&done,const QString&label){
    QElapsedTimer t;t.start();
    while(!done()&&t.elapsed()<20000){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(3);}
    require(done(),label);
}
QJsonObject jobFor(const Store&db,const QString&prompt){
    QJsonObject found;
    for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(j.value("scope")=="home"&&j.value("manager").toBool()&&j.value("prompt")==prompt)found=j;
    }
    return found;
}
QByteArray compact(const QJsonObject&o){return QJsonDocument(o).toJson(QJsonDocument::Compact);}
class Endpoint {
  public:
    QTcpServer server;
    QList<QByteArray> raw;
    QList<QJsonObject> contexts;
    std::function<void(QTcpSocket*,const QJsonObject&)> business;
    Endpoint(){
        require(server.listen(QHostAddress::LocalHost,0),server.errorString());
        QObject::connect(&server,&QTcpServer::newConnection,&server,[this]{
            while(server.hasPendingConnections()){
                auto*s=server.nextPendingConnection();
                QObject::connect(s,&QTcpSocket::disconnected,s,&QObject::deleteLater);
                QObject::connect(s,&QTcpSocket::readyRead,s,[this,s,b=QByteArray{},answered=false]()mutable{
                    if(answered)return;b+=s->readAll();const auto i=b.indexOf("\r\n\r\n");if(i<0)return;
                    const auto h=b.left(i);int n=0;
                    for(auto line:h.split('\n'))if(line.toLower().startsWith("content-length:"))n=line.mid(15).trimmed().toInt();
                    if(n<0||n>2*1024*1024){s->abort();return;}if(b.size()<i+4+n)return;answered=true;
                    if(h.startsWith("GET ")){respond(s,{{"data",QJsonArray{QJsonObject{{"id","fixture-manager"},
                        {"architecture",QJsonObject{{"input_modalities",QJsonArray{"text"}}}}}}}});return;}
                    const auto payload=b.mid(i+4,n);
                    const auto msgs=QJsonDocument::fromJson(payload).object().value("messages").toArray();
                    const auto client=msgs.isEmpty()?QJsonObject{}:QJsonDocument::fromJson(msgs.last().toObject().value("content").toString().toUtf8()).object();
                    if(!client.value("prompt").isString()){answer(s,{{"reply",""},{"commands",QJsonArray{}}});return;}
                    // Preserve the exact synthetic HTTP body before any oracle.
                    // Headers/credentials are intentionally never captured.
                    raw.append(payload);contexts.append(client);
                    capture("business-raw",payload);capture("business-context",compact(client));
                    if(business)business(s,client);else answer(s,{{"reply",""},{"commands",QJsonArray{}}});
                });
            }
        });
    }
    QString url()const{return QString("http://127.0.0.1:%1/v1").arg(server.serverPort());}
    static void respond(QTcpSocket*s,const QJsonObject&o){
        const auto b=compact(o);
        s->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+QByteArray::number(b.size())+"\r\n\r\n"+b);
        s->disconnectFromHost();
    }
    static void answer(QTcpSocket*s,const QJsonObject&o){
        respond(s,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content",QString::fromUtf8(compact(o))}}}}}},
            {"usage",QJsonObject{{"prompt_tokens",1},{"completion_tokens",1}}}});
    }
};
void fixtures(Studio&s,Store&db,Endpoint&ep,QString&a,QString&b,QString&c){
    require(s.saveConnection({{"id","home-fixture"},{"name","synthetic loopback"},{"kind","api"},{"model","fixture-manager"},
        {"visionModel","fixture-manager"},{"visionAuto",false},{"vision",false},{"endpoint",ep.url()}}),s.error());
    require(s.selectChatModel("home-fixture","fixture-manager",true),s.error());
    s.newProject("A original title");a=s.projectId();s.perform("rename",{{"name","A_SELECTED"}});
    s.newProject("B_PRIVATE_PEER");b=s.projectId();
    s.newProject("C_PRIVATE_RECYCLED");c=s.projectId();s.goHome();s.perform("trashProject",{{"projectId",c}});
    require(!db.get("projects",c).value("trashedAt").toString().isEmpty(),"actual recycled project");
    require(!db.history(a).isEmpty(),"actual A edit history");
    db.put("memory","synthetic-global",{{"id","synthetic-global"},{"scope","global"},{"text","PRIVATE_GLOBAL_MEMORY"},{"updatedAt",nowISO()}});
    db.put("memory","synthetic-a",{{"id","synthetic-a"},{"scope",a},{"text","PRIVATE_A_MEMORY"},{"updatedAt",nowISO()}});
    db.put("memory","synthetic-b",{{"id","synthetic-b"},{"scope",b},{"text","PRIVATE_B_MEMORY"},{"updatedAt",nowISO()}});
    db.put("chat/home","prior-private",{{"id","prior-private"},{"role","user"},{"status","done"},{"text","PRIVATE_HOME_HISTORY"},
        {"attachments",QJsonArray{QJsonObject{{"kind","project"},{"projectId",b},{"name","PRIVATE_OLD_ATTACHMENT"}}}}});
    db.put("folders","hidden-folder",{{"id","hidden-folder"},{"name","PRIVATE_FOLDER"}});
    db.put("styles","hidden-style",{{"id","hidden-style"},{"name","PRIVATE_STYLE"}});
    db.put("connections","hidden-connection",{{"id","hidden-connection"},{"name","PRIVATE_CONNECTION"},{"kind","api"},
        {"model","fixture-manager"},{"endpoint",ep.url()}});
    db.put("exports","synthetic-output",{{"id","synthetic-output"},{"projectId",b},{"status","completed"},{"path","/tmp/PRIVATE_OUTPUT.mp4"}});
    const QJsonObject old{{"id","old-a-job"},{"scope",a},{"projectId",a},{"status","completed"},
        {"prompt","PRIVATE_A_OLD_JOB"},{"reply","synthetic old status only"},{"commands",QJsonArray{}}};
    db.put("jobs","old-a-job",old);db.put("jobHeads","old-a-job",jobSummary(old));
}
QJsonObject send(Studio&s,Store&db,const QString&prompt){
    nativeState(db,"before",prompt);
    try{
        require(s.send(prompt),s.error());
        wait([&]{return terminal(jobFor(db,prompt))&&!s.busy();},QStringLiteral("native Home terminal: ")+prompt);
    }catch(...){nativeState(db,"failure",prompt);throw;}
    nativeState(db,"after",prompt);return jobFor(db,prompt);
}
void noPrivate(const QByteArray&raw,const QString&peer,const QString&trash){
    for(auto marker:{"B_PRIVATE_PEER","C_PRIVATE_RECYCLED","PRIVATE_HOME_HISTORY","PRIVATE_OLD_ATTACHMENT",
                     "PRIVATE_GLOBAL_MEMORY","PRIVATE_A_MEMORY","PRIVATE_B_MEMORY","PRIVATE_FOLDER","PRIVATE_STYLE",
                     "PRIVATE_CONNECTION","PRIVATE_OUTPUT.mp4","PRIVATE_A_OLD_JOB","conversation","memories","lookupResults"})
        require(!raw.contains(marker),QStringLiteral("unexpected unrequested wire field: ")+QString::fromUtf8(marker));
    require(!raw.contains(peer.toUtf8())&&!raw.contains(trash.toUtf8()),"unexpected peer/recycle IDs");
}
void ordinary(){
    QTemporaryDir tmp(fixturePattern("ordinary"));retain(tmp);Endpoint ep;QString a,b,c;
    Store db(tmp.path());
    {
        MediaEngine media;Studio s(tmp.path(),&media);fixtures(s,db,ep,a,b,c);
        const auto baseA=db.get("documents",a),baseB=db.get("documents",b),baseC=db.get("documents",c);
        s.attachProject(a);
        auto read=send(s,db,QStringLiteral("请查看这个项目的剪辑记录"));
        require(read.value("status")=="completed"&&read.value("reply").toString().contains("A_SELECTED")&&
            read.value("reply").toString().contains("最近")&&read.value("reply").toString().contains("completed")&&
            !read.value("reply").toString().contains("B_PRIVATE_PEER")&&ep.raw.isEmpty(),"actual local bounded history");
        auto names=send(s,db,QStringLiteral("请列出全部正常项目的名称"));
        const auto list=names.value("reply").toString().split('\n');
        require(names.value("status")=="completed"&&list.contains("A_SELECTED")&&list.contains("B_PRIVATE_PEER")&&
            list.size()==2&&ep.raw.isEmpty(),"actual explicitly normal all-project list; no recycle or POST");
        require(db.get("documents",a)==baseA&&db.get("documents",b)==baseB&&db.get("documents",c)==baseC,"local reads changed documents");

        s.attachProject(a);
        auto hold=send(s,db,QStringLiteral("不要收藏这个项目"));
        require(hold.value("status")=="awaiting_input"&&db.get("documents",a)==baseA&&ep.raw.isEmpty(),"negative no-writes no POST");
        s.attachProject(a);
        auto favorite=send(s,db,QStringLiteral("请把这个项目收藏起来"));
        require(favorite.value("status")=="completed"&&db.get("projects",a).value("favorite").toBool()&&ep.raw.isEmpty()&&
            db.get("documents",b)==baseB&&db.get("documents",c)==baseC,"actual owner-selected favorite");
        const auto favoriteSnap=db.get("documents",a);
        s.saveStyle({{"id","list-sample"},{"name","回放风格"},{"pace","不要把节奏当名称"}});
        auto styles=send(s,db,"列出所有剪辑风格");
        require(styles["reply"].toString().contains("回放风格")&&!styles["reply"].toString().contains("不要把节奏当名称")&&ep.raw.isEmpty(),"list style names only");
        auto inventory=send(s,db,"列出我有哪些项目，告诉我哪个已收藏。");
        require(inventory["reply"].toString().contains("A_SELECTED（已收藏）")&&
                !inventory["reply"].toString().contains("B_PRIVATE_PEER（已收藏）"),"favorite readback");
        s.attachProject(a);
        auto help=send(s,db,"先别删除这个项目，只告诉我怎么操作。");
        require(help["reply"].toString().contains("恢复项目")&&help["status"]=="completed"&&
                db.get("documents",a)==favoriteSnap&&ep.raw.isEmpty(),"help must not trash project or call model");
        const QStringList noAction{
            QStringLiteral("请告诉我“剪辑”是什么意思"),
            QStringLiteral("如果以后决定，就把这个项目改名为「FUTURE_TITLE」"),
            QStringLiteral("我只是比较收藏方案"),
            QStringLiteral("请收藏这个项目，同时处理其他任务"),
            QStringLiteral("请解释“查看这个项目的剪辑记录”这句话")};
        for(const auto&text:noAction){
            s.attachProject(a);
            const auto j=send(s,db,text);
            require(j.value("status")=="awaiting_input"&&j.value("commands").toArray().isEmpty()&&
                db.get("documents",a)==favoriteSnap&&db.get("documents",b)==baseB&&ep.raw.isEmpty(),
                QStringLiteral("quoted/future/compound/read without complete action: ")+text);
        }
        const auto step=favorite.value("commands").toArray().first().toObject().value("stepId").toString();
        require(!step.isEmpty()&&db.applied("delta/"+a+"/"+favorite.value("id").toString()+"/"+step)&&
            db.hasSingleActiveAIRoundEdit(a,favorite.value("id").toString()),"native favorite receipt");

        // A real provider proposal request for an explicitly scoped edit.
        // The fixture supplies only a harmless, unrequested operation family,
        // not a foreign lookup or any executable content. Host must deny it.
        const QString prompt=QStringLiteral("请剪辑这个项目，不要导出。");
        ep.business=[&](QTcpSocket*socket,const QJsonObject&payload){
            require(payload.value("prompt")==prompt&&payload.size()==6&&
                payload.value("focusProjects").toArray()==QJsonArray{QJsonObject{{"id",a}}}&&
                payload.value("authorizedActions").toArray()==QJsonArray{"delegateEdits"}&&
                payload.value("library").toObject().keys()==QStringList{"styles"},"actual scoped purpose payload");
            noPrivate(ep.raw.last(),b,c);
            Endpoint::answer(socket,{{"reply","synthetic rejected proposal"},{"commands",QJsonArray{QJsonObject{
                {"type","renameProject"},{"projectId",a},{"name","UNREQUESTED_TITLE"}}}}});
        };
        s.attachProject(a);
        auto refused=send(s,db,prompt);
        require(ep.raw.size()==1&&refused.value("status")=="awaiting_input"&&
            refused.value("commands").toArray().isEmpty()&&db.get("documents",a)==favoriteSnap&&
            db.get("documents",b)==baseB&&db.get("documents",c)==baseC,"unrequested management command blocked");

        const QString second=QStringLiteral("请剪辑当前所选项目，不要导出。");
        ep.business=[&](QTcpSocket*socket,const QJsonObject&payload){
            require(payload.value("prompt")==second,"second actual owner turn");noPrivate(ep.raw.last(),b,c);
            // Generic unexpected lookup discriminator only; it contains no
            // foreign scope, sensitive field or real data.
            Endpoint::answer(socket,{{"reply",""},{"commands",QJsonArray{}},{"lookups",QJsonArray{
                QJsonObject{{"kind","unsupported-fixture-read"}}}}});
        };
        s.attachProject(a);
        auto lookup=send(s,db,second);
        require(ep.raw.size()==2&&lookup.value("status")=="awaiting_input"&&
            lookup.value("commands").toArray().isEmpty()&&lookup.value("recordRequests").toArray().isEmpty()&&
            db.get("documents",a)==favoriteSnap,"no unsolicited read or second POST");
        s.openProject(a);s.undoRound();
        require(!db.get("projects",a).value("favorite").toBool(),"actual favorite undo");
        s.redo();require(db.get("projects",a).value("favorite").toBool(),"actual favorite redo");
        s.goHome();
    }
    {
        MediaEngine media;Studio reopened(tmp.path(),&media);
        require(db.get("projects",a).value("favorite").toBool(),"cold saved management receipt");
        reopened.attachProject(a);
        auto read=send(reopened,db,QStringLiteral("请查询这个项目的编辑记录"));
        require(read.value("status")=="completed"&&ep.raw.size()==2,"cold local history still zero POST");
    }
}
void exactManagement(){
    QTemporaryDir tmp(fixturePattern("exact-management"));retain(tmp);
    Endpoint ep;Store db(tmp.path());MediaEngine media;Studio s(tmp.path(),&media);QString a,b,c;
    fixtures(s,db,ep,a,b,c);
    const auto peer=db.get("documents",b);
    s.attachProject(a);
    auto rename=send(s,db,QStringLiteral("请把这个项目改名为「A_RENAMED_LOCALLY」"));
    require(rename.value("status")=="completed"&&db.get("projects",a).value("name")=="A_RENAMED_LOCALLY"&&
        db.get("documents",b)==peer&&ep.raw.isEmpty(),"native exact literal rename");
    s.attachProject(a);
    auto move=send(s,db,QStringLiteral("请把这个项目移到「PRIVATE_FOLDER」"));
    require(move.value("status")=="completed"&&db.get("projects",a).value("folderId")=="hidden-folder"&&
        db.get("documents",b)==peer&&ep.raw.isEmpty(),"native exact folder move");
    const auto step=move.value("commands").toArray().first().toObject().value("stepId").toString();
    require(!step.isEmpty()&&db.applied("delta/"+a+"/"+move.value("id").toString()+"/"+step),"native move receipt");
    s.openProject(a);s.undoRound();
    require(db.get("projects",a).value("folderId").toString().isEmpty(),"move undo");
    s.redo();require(db.get("projects",a).value("folderId")=="hidden-folder","move redo");
}

void organization(){
    QTemporaryDir tmp(fixturePattern("organization"));retain(tmp);
    Endpoint ep;Store db(tmp.path());MediaEngine media;Studio s(tmp.path(),&media);QString a,b,c;
    fixtures(s,db,ep,a,b,c);
    s.newProject("D_ALREADY_FILED_PRIVATE");const auto filed=s.projectId();
    s.perform("moveProject",{{"projectId",filed},{"folderId","hidden-folder"}});s.goHome();
    const auto beforeFiled=db.get("documents",filed),beforeTrash=db.get("documents",c);
    const QString owner=QStringLiteral("请把全部项目按题材分类整理");
    ep.business=[&](QTcpSocket*socket,const QJsonObject&p){
        require(p.value("prompt")==owner&&p.size()==2,"explicit library classification purpose");
        const auto l=p.value("library").toObject();const auto rows=l.value("projects").toArray();
        QSet<QString> ids;for(auto row:rows){const auto r=row.toObject();require(r.size()==2,"eligible metadata only");ids.insert(r.value("id").toString());}
        require(ids==QSet<QString>{a,b}&&l.value("folders").toArray().isEmpty()&&
            !ep.raw.last().contains(filed.toUtf8())&&!ep.raw.last().contains(c.toUtf8())&&
            !ep.raw.last().contains("PRIVATE_HOME_HISTORY")&&!ep.raw.last().contains("PRIVATE_FOLDER"),"only current normal unfiled project metadata");
        Endpoint::answer(socket,{{"reply",""},{"commands",QJsonArray{QJsonObject{{"type","organizeProjects"},{"groups",
            QJsonArray{QJsonObject{{"name","合成分类"},{"projects",QJsonArray{a,b}}}}}}}}});
    };
    auto result=send(s,db,owner);
    const auto folder=db.get("projects",a).value("folderId").toString();
    require(result.value("status")=="completed"&&ep.raw.size()==1&&!folder.isEmpty()&&
        db.get("projects",b).value("folderId")==folder&&db.get("documents",filed)==beforeFiled&&
        db.get("documents",c)==beforeTrash,"actual organization eligible only");
    const auto receipts=db.list("homeOrganizationReceipts");require(receipts.size()==2,"two actual organization readback receipts");
    for(auto v:receipts){const auto row=v.toObject();const auto pid=row.value("projectId").toString(),sid=row.value("stepId").toString();
        require((pid==a||pid==b)&&db.applied("delta/"+pid+"/"+sid)&&db.hasRoundEdits(pid,result.value("id").toString()),"actual atomic native delta");}
}
void organizationStale(){
    QTemporaryDir tmp(fixturePattern("organization-stale"));retain(tmp);
    Endpoint ep;Store db(tmp.path());MediaEngine media;Studio s(tmp.path(),&media);QString a,b,c;
    fixtures(s,db,ep,a,b,c);
    const auto docA=db.get("documents",a),docC=db.get("documents",c);
    const QString owner=QStringLiteral("请把全部项目整理一下");
    ep.business=[&](QTcpSocket*socket,const QJsonObject&p){
        require(p.value("prompt")==owner,"actual stale owner request");
        s.openProject(b);s.perform("rename",{{"name","B changed locally before response"}});s.goHome();
        Endpoint::answer(socket,{{"reply",""},{"commands",QJsonArray{QJsonObject{{"type","organizeProjects"},{"groups",
            QJsonArray{QJsonObject{{"name","合成类别"},{"projects",QJsonArray{a,b}}}}}}}}});
    };
    auto result=send(s,db,owner);
    require(ep.raw.size()==1&&result.value("status")=="awaiting_input"&&
        db.get("documents",a)==docA&&db.get("documents",c)==docC&&
        db.get("projects",b).value("name")=="B changed locally before response"&&
        db.get("projects",b).value("folderId").toString().isEmpty()&&db.list("homeOrganizationReceipts").isEmpty(),
        "stale whole-library scope must keep manual change and make no classification write");
}

void queuedNameSwap(){
    QTemporaryDir tmp(fixturePattern("queued-name-swap"));retain(tmp);
    Endpoint ep;Store db(tmp.path());MediaEngine media;Studio s(tmp.path(),&media);QString a,b,c;
    fixtures(s,db,ep,a,b,c);
    const QString first=QStringLiteral("请剪辑这个项目，不要导出。");
    const QString second=QStringLiteral("请收藏项目A_SELECTED");
    QPointer<QTcpSocket> held;
    ep.business=[&](QTcpSocket*socket,const QJsonObject&p){
        require(p.value("prompt")==first,"only first authorized wire request");held=socket;
    };
    nativeState(db,"before-queued-swap");
    s.attachProject(a);require(s.send(first),s.error());
    wait([&]{return ep.raw.size()==1&&!held.isNull();},"first native remote Home planning in flight");
    require(s.send(second),s.error());
    QJsonObject queued;
    for(auto v:db.list("chat/home"))if(v.toObject().value("role")=="user"&&v.toObject().value("text")==second)queued=v.toObject();
    const auto proof=queued.value("homeScopeAtSend").toObject();
    require(proof.value("focus").toArray().size()==1&&proof.value("focus").toArray().first().toObject().value("id")==a,
        "actual queued owner scope pinned at acceptance, not dispatch");
    s.openProject(a);s.perform("rename",{{"name","A changed while queued"}});
    s.newProject("A newly opened unrelated");
    s.openProject(b);s.perform("rename",{{"name","A_SELECTED"}});s.goHome();
    Endpoint::answer(held.data(),{{"reply",""},{"commands",QJsonArray{}}});
    wait([&]{return terminal(jobFor(db,first))&&terminal(jobFor(db,second))&&!s.busy();},"queued swap terminal");
    const auto refused=jobFor(db,second);nativeState(db,"after-queued-swap");
    require(refused.value("status")!="completed"&&ep.raw.size()==1&&!db.get("projects",a).value("favorite").toBool()&&
        !db.get("projects",b).value("favorite").toBool()&&db.get("projects",b).value("name")=="A_SELECTED",
        "queued same name now different project cannot gain scope; manual names preserved");
}
void oldUnboundChild(bool lostParent=false){
    QTemporaryDir tmp(fixturePattern(lostParent?"cold-old-child-marker-loss":"cold-old-child"));retain(tmp);Endpoint ep;QString a,b,c;
    Store db(tmp.path());
    {
        MediaEngine media;Studio s(tmp.path(),&media);fixtures(s,db,ep,a,b,c);
    }
    const auto before=db.get("documents",a);
    const QJsonObject parent{{"id","old-parent"},{"manager",true},{"scope","home"},{"messageId","old-owner"},
        {"prompt","synthetic previous job"},{"status","completed"},{"stage","execute"}};
    QJsonObject child{{"id","old-child"},{"homeManagerId","old-parent"},{"scope","home"},{"projectId",a},
        {"messageId","old-owner"},{"prompt","synthetic previous job"},{"status","queued"},{"stage","prepare"},
        {"connectionId","home-fixture"},{"requestedModel","fixture-manager"},{"sourcePaths",QJsonArray{}},{"attachments",QJsonArray{}},
        {"createdAt",nowISO()}};
    if(lostParent)child.remove("homeManagerId");
    db.put("chat/home","old-owner",{{"id","old-owner"},{"role","user"},{"text","synthetic previous job"},{"status","done"}});
    db.put("jobs","old-parent",parent);db.put("jobHeads","old-parent",jobSummary(parent));
    db.put("jobs","old-child",child);db.put("jobHeads","old-child",jobSummary(child));
    require(!HomeScope::childCurrent(db,child),"old child has no new authorization");
    nativeState(db,"before-old-child-reopen");
    MediaEngine media;Studio reopened(tmp.path(),&media);reopened.resumeQueue();
    wait([&]{return terminal(db.get("jobs","old-child"))&&!reopened.busy();},"old child honest cold terminal");
    const auto result=db.get("jobs","old-child");nativeState(db,"after-old-child-reopen");
    require(result.value("status")=="failed"&&result.value("outcomeNotVerified").toBool()&&
        db.get("documents",a)==before&&!db.hasRoundEdits(a,"old-child")&&ep.raw.isEmpty(),"old child no write or egress");
}
QByteArray fileHash(const QString&path){
    QFile f(path);QCryptographicHash h(QCryptographicHash::Sha256);
    require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"actual synthetic original SHA");return h.result();
}
void validAnalysisChild(){
    QTemporaryDir tmp(fixturePattern("analysis-child"));retain(tmp);
    const auto path=tmp.filePath("synthetic-home-scope-source.mp4");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=blue:s=160x96:r=25:d=1.2",
        "-an","-c:v",encoder,"-pix_fmt","yuv420p",path})==0,"fresh tiny actual synthetic video");
    const auto original=fileHash(path);
    Endpoint ep;Store db(tmp.filePath("library"));MediaEngine media;Studio s(tmp.filePath("library"),&media);QString a,b,c;
    fixtures(s,db,ep,a,b,c);
    s.openProject(a);s.selectChatConnection("local",false);
    s.importBinUrls({QUrl::fromLocalFile(path)});
    wait([&]{return s.assets().size()==1&&!s.busy();},"actual video placed in bin only");
    const auto before=db.get("documents",a),peer=db.get("documents",b);
    s.goHome();s.attachProject(a);
    const auto parent=send(s,db,QStringLiteral("请查看这个项目的视频画面"));
    require(parent.value("status")=="completed"&&ep.raw.isEmpty(),"local explicitly selected native analysis parent");
    QJsonObject child;
    for(auto v:db.list("jobs")){
        const auto j=v.toObject();if(j.value("homeManagerId")==parent.value("id")&&j.value("analysisOnly").toBool())child=j;
    }
    const auto proof=child.value("homeChildBasis").toObject();
    require(!child.isEmpty()&&child.value("status")=="completed"&&proof.value("kind")=="analysis"&&
        proof.value("projectId")==a&&db.applied(proof.value("dispatchStep").toString())&&
        !child.value("analysis").toArray().isEmpty()&&fileHash(path)==original&&
        db.get("documents",a).value("clips")==before.value("clips")&&db.get("documents",a).value("revision")==before.value("revision")&&
        db.get("documents",b)==peer,"valid actual bound child, real evidence and unchanged media/project");
}

void unit(){
    const QJsonObject job{{"prompt",QStringLiteral("请分别剪辑这些素材，不要导出，不要配音。")},
        {"sourcePaths",QJsonArray{"synthetic-a","synthetic-b"}},{"focusProjects",QJsonArray{}}};
    const QJsonArray native{QJsonObject{{"type","delegateEdits"}}};QJsonArray accepted;
    require(HomeScope::remoteCandidate(native,QJsonArray{QJsonObject{{"type","delegateEdits"},{"videos",QJsonArray{1,2}}}},job,"",accepted)&&
        accepted==native,"complete owner source coverage and protected no-audio");
    accepted={};require(!HomeScope::remoteCandidate(native,QJsonArray{QJsonObject{{"type","delegateEdits"},{"videos",QJsonArray{1}}}},job,"",accepted),"subset not complete");
    accepted={};require(!HomeScope::remoteCandidate(native,QJsonArray{QJsonObject{{"type","delegateEdits"},{"instruction","synthetic unrelated instruction"}}},job,"",accepted),"advisory cannot become owner");
    require(!HomeScope::desired(QStringLiteral("不要收藏这个项目"),"favorite"),"negative owner action");
    for(const auto&text:{QStringLiteral("请告诉我“剪辑”是什么意思"),QStringLiteral("如果以后决定，剪辑这个项目"),
        QStringLiteral("剪辑这个项目，同时执行其他事项"),QStringLiteral("我只是比较剪辑方案")})
        require(!HomeScope::desired(text,"delegateEdits"),QStringLiteral("fully consumed action constraint: ")+text);
    require(HomeScope::read("列出我有哪些项目，告诉我哪个已收藏。").libraryList&&
            !HomeScope::read("列出我有哪些项目，再删除一个").libraryList,"bounded inventory");
    require(HomeScope::desired("学习这个视频的风格，保存为「车库节拍」","learnStyle")&&
            !HomeScope::desired("学习这个视频的风格，保存为「节拍」，再删除项目","learnStyle"),"named reference only");
    require(HomeScope::desired("请安排剪辑助手把这个项目剪得更紧凑一点，保留开头，控制在大约十秒，不要导出。","delegateEdits")&&
            !HomeScope::desired("请安排剪辑助手把这个项目剪得更紧凑一点，再导出","delegateEdits"),"delegated pace only");
    require(HomeScope::desired(QStringLiteral("第一组请用儿童解说风格剪辑这三个视频，不要导出。"),"delegateEdits"),"explicit old-style batch grammar");
    require(HomeScope::desired(QStringLiteral("请把这个项目移到「分类」"),"moveProject"),"exact local folder action");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE",
        "ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(flag,"0");
    try{
        if(QCoreApplication::arguments().contains("--analysis")){validAnalysisChild();std::cout<<"HOME_SCOPE_PRIVACY actual authorized local source child\n";return 0;}
        unit();ordinary();exactManagement();organization();organizationStale();queuedNameSwap();oldUnboundChild();oldUnboundChild(true);
        std::cout<<"HOME_SCOPE_PRIVACY actual local history/list/favorite/undo/cold; bounded proposal and whole organization\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
