// Independent actual synthetic current-source read, strict opaque egress,
// raw HTTP receipt and native source proof. No external API or user media.
#define main original_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "core/readevidence.h"
#include "core/sourceanalysis.h"
#include <QRegularExpression>
#include <QDir>
#include <QFile>
namespace {
void save(const QString&path,const QJsonObject&o){QFile f(path);const auto data=QJsonDocument(o).toJson(QJsonDocument::Indented);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(data)==data.size(),"actual current read evidence capture");}
QString digest(const QString&path){QFile f(path);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"source bytes");return QString::fromLatin1(h.result().toHex());}
QJsonObject selection(const QJsonObject&r){QJsonObject s;for(auto k:{"id","modality","startMs","endMs","literal"})s[k]=r.value(k);return s;}
void actual(){
    const auto root=qEnvironmentVariable("ANTCUT_READ_ALIAS_CAPTURE_DIR");require(!root.isEmpty()&&QDir().mkpath(root),"isolated capture required");
    QTemporaryDir tmp(QDir(root).filePath("read-alias-XXXXXX"));require(tmp.isValid(),"isolated fixture");tmp.setAutoRemove(false);
    const auto first=video(tmp,"PRIVACY_RED.mp4","red"),second=video(tmp,"PRIVACY_BLUE.mp4","blue"),third=video(tmp,"PRIVACY_UNPLACED.mp4","magenta");
    const auto h1=digest(first),h2=digest(second),h3=digest(third);
    const auto store=tmp.filePath("studio");MediaEngine media;Studio studio(store,&media);Store db(store);Loopback ep;
    require(studio.saveConnection({{"id","read-provider"},{"name","isolated synthetic read"},{"kind","api"},{"model","synthetic-read"},
        {"endpoint",ep.url()},{"vision",false},{"visionAuto",false}}),studio.error());
    studio.newProject("PRIVATE CURRENT DRAFT");studio.setActiveConnectionId("read-provider");
    studio.importUrls({QUrl::fromLocalFile(first),QUrl::fromLocalFile(second),QUrl::fromLocalFile(third)});
    waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();},"three actual placed import sources");
    const auto pid=studio.projectId();const auto original=db.get("documents",pid);const auto rows=original.value("clips").toArray();
    const auto a1=rows.at(0).toObject().value("assetId").toString(),a2=rows.at(1).toObject().value("assetId").toString(),a3=rows.at(2).toObject().value("assetId").toString();
    require(!a1.isEmpty()&&!a2.isEmpty()&&!a3.isEmpty(),"actual source identities");
    studio.perform("remove",{{"clipId",rows.at(2).toObject().value("id").toString()}});
    const auto before=db.get("documents",pid);require(before.value("assets").toArray().size()==3&&before.value("clips").toArray().size()==2,"unplaced source stays in project bin");
    QJsonObject former;QSet<QString> formerIds;
    for(const auto&mode:QStringList{"positive","foreign-alias","wrong-literal","write","empty","stale"}){
        const auto prompt=QStringLiteral("第二段视频画面是什么颜色？");const auto base=db.get("documents",pid);const auto postsBefore=ep.posts.size();
        QSet<QString> existing;for(auto v:db.list("jobs"))existing.insert(v.toObject().value("id").toString());
        QString jid;QTcpSocket*held=nullptr;QJsonObject picked,catalog;
        ep.received=[&](const Capture&cap,QTcpSocket*sock){
            require(!held&&ep.posts.size()==postsBefore+1&&cap.images.isEmpty()&&!containsPrivate(cap.context),"one exact text-only evidence request");
            for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("scope")==pid&&!existing.contains(j.value("id").toString()))jid=j.value("id").toString();}
            const auto job=db.get("jobs",jid),scope=job.value("readEvidenceScope").toObject();catalog=job.value("readEvidenceCatalog").toObject();
            const auto cert=job.value("sourceScopeCertificate").toObject();
            require(!jid.isEmpty()&&cert.value("kind")=="read"&&cert.value("ranges").toObject().size()==1&&cert.value("ranges").toObject().contains(a2)&&
                job.value("analysis").toArray().size()==1&&job.value("analysis").toArray().first().toObject().value("assetId")==a2,"actual independently authorized source-only range");
            const auto ref=job.value("analysis").toArray().first().toObject();const auto observed=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
            require(!observed.value("segments").toArray().isEmpty()&&ref.value("contentId")==h2,"actual local frame measurements and source hash");
            const auto wire=cap.context.value("readEvidence").toObject(),project=cap.context.value("project").toObject();
            require(cap.context.value("creativeStudyOnly")==true&&scope.value("strict")==true&&project.size()==2&&project.value("id")!=pid&&wire.value("turnId")!=job.value("messageId"),"strict alias purpose and project/turn privacy");
            QSet<QString> ids;const auto observations=wire.value("observations").toArray();const auto actualRows=catalog.value("rows").toArray();
            require(!observations.isEmpty()&&observations.size()==actualRows.size(),"exact scoped catalog rows");
            for(qsizetype i=0;i<observations.size();++i){const auto r=observations.at(i).toObject(),a=actualRows.at(i).toObject();
                const auto id=r.value("id").toString();require(!id.isEmpty()&&id!=a.value("id")&&!formerIds.contains(id)&&!ids.contains(id)&&r.value("source")!=a.value("source")&&a.value("assetId")==a2,"fresh private observation/source alias only");
                ids.insert(id);for(auto key:{"modality","startMs","endMs","literal"})require(r.value(key)==a.value(key),"actual evidence unchanged");
                if(picked.isEmpty()&&r.value("literal").toString().contains(QStringLiteral("蓝")))picked=r;
            }
            require(!picked.isEmpty(),"actual measured blue observation");
            for(const auto&native:QStringList{pid,a1,a2,a3,jid,job.value("messageId").toString()})require(!cap.rawBody.contains(native.toUtf8()),"stable native ID escaped projection");
            require(!cap.rawBody.contains("PRIVACY_")&&!cap.rawBody.contains("PRIVATE CURRENT DRAFT"),"private title/source name escaped projection");
            formerIds.unite(ids);save(tmp.filePath(mode+"-wire.json"),QJsonDocument::fromJson(cap.rawBody).object());
            save(tmp.filePath(mode+"-local-proof.json"),{{"job",job},{"catalog",catalog},{"source",observed}});held=sock;
        };
        require(studio.send(prompt),studio.error());waitFor([&]{
            for(auto v:db.list("jobs")){auto j=v.toObject();if(j.value("scope")==pid&&!existing.contains(j.value("id").toString()))jid=j.value("id").toString();}
            return held||!ep.error.isEmpty()||(!jid.isEmpty()&&terminal(db.get("jobs",jid)));},"strict source read dispatch or terminal",120000);
        require(ep.error.isEmpty()&&held,"real strict source read did not reach loopback");
        auto chosen=selection(picked);auto expected=base;
        if(mode=="foreign-alias")chosen["id"]=former.value("id");
        if(mode=="wrong-literal")chosen["literal"]="synthetic unobserved statement";
        if(mode=="stale"){auto after=expected.value("clips").toArray();auto protectedPeer=after.first().toObject();protectedPeer["volume"]=.71;after.replace(0,protectedPeer);expected["clips"]=after;db.saveDocument(expected);}
        if(mode=="positive")former=picked;
        const auto commands=mode=="write"?QJsonArray{QJsonObject{{"type","remove"},{"clipId",rows.at(0).toObject().value("id")}}}:QJsonArray{};
        const auto selected=mode=="empty"?QJsonArray{}:QJsonArray{chosen};
        Loopback::answer(held,{{"reply","MODEL PROSE MUST NOT BECOME FACT"},{"commands",commands},{"readOnlyDisposition",mode=="empty"?"clarify":"answer"},{"readEvidenceSelections",selected}});
        waitFor([&]{return terminal(db.get("jobs",jid));},"actual native evidence revalidation terminal");
        const auto done=db.get("jobs",jid),after=db.get("documents",pid);
        save(tmp.filePath(mode+"-terminal.json"),{{"before",base},{"after",after},{"job",done}});
        require(ep.posts.size()==postsBefore+1&&after==expected&&!db.hasRoundEdits(pid,jid)&&done.value("outputPath").toString().isEmpty(),"strict source read zero native writes/exports and one POST");
        if(mode=="positive")require(done.value("readEvidenceHostAnswer")==true&&done.value("reply").toString().contains(picked.value("literal").toString())&&!done.value("reply").toString().contains("MODEL PROSE")&&
            (done.value("status")=="completed"||done.value("status")=="awaiting_input"),"actual independent host fact or explicit uncertainty");
        else require(done.value("status")!="completed"&&!done.value("reply").toString().contains("synthetic unobserved statement"),"invalid/unselected evidence cannot verify an answer");
    }
    require(digest(first)==h1&&digest(second)==h2&&digest(third)==h3,"all actual synthetic sources preserved");
    std::cout<<"PASS strict one-time source read aliases with real local observation, raw wire and host zero-write evidence\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_PROVIDER_READ_ALIAS_ENABLE","1");qputenv("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","1");
    try{actual();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
