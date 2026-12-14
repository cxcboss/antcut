// Fresh synthetic native current-project source evidence: no external API,
// user media, model credentials or previously generated benchmark artifacts.
#define main original_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "core/readevidence.h"
#include "core/sourceanalysis.h"
#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QFile>
namespace {
void capture(const QString&path,const QJsonObject&o){
    QFile f(path);const auto bytes=QJsonDocument(o).toJson(QJsonDocument::Indented);
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size(),"fresh advice capture");
}
QString sampleFile(const QTemporaryDir&dir,const QString&name,const QString&color,int hz){
    const auto path=dir.filePath(name);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=3","-f","lavfi","-i",
        QStringLiteral("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),"-t","3","-threads","1",
        "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",path})==0,"fresh native A/V media");
    return path;
}
QString sha(const QString&path){QFile f(path);QCryptographicHash h(QCryptographicHash::Sha256);
    require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"actual source bytes");return QString::fromLatin1(h.result().toHex());}
QJsonObject pick(const QJsonObject&r){QJsonObject s;for(auto k:{"id","modality","startMs","endMs","literal"})s[k]=r.value(k);return s;}
void actual(){
    const auto root=qEnvironmentVariable("ANTCUT_EDITORIAL_ADVICE_CAPTURE");
    require(!root.isEmpty()&&QDir().mkpath(root),"fresh capture required");
    QTemporaryDir dir(QDir(root).filePath("advice-XXXXXX"));require(dir.isValid(),"isolated fixture");dir.setAutoRemove(false);
    const auto a=sampleFile(dir,"ADVICE_PRIVATE_CYAN.mp4","cyan",390);
    const auto b=sampleFile(dir,"ADVICE_PRIVATE_AMBER.mp4","orange",570);
    const auto c=sampleFile(dir,"ADVICE_PRIVATE_UNUSED.mp4","green",810);
    const auto ha=sha(a),hb=sha(b),hc=sha(c);
    const auto store=dir.filePath("studio");MediaEngine media;Studio studio(store,&media);Store db(store);Loopback server;
    require(studio.saveConnection({{"id","advice-provider"},{"name","isolated advice"},{"kind","api"},{"model","synthetic-advice"},
        {"endpoint",server.url()},{"vision",false},{"visionAuto",false}}),studio.error());
    studio.newProject("PRIVATE EDITORIAL DRAFT");studio.setActiveConnectionId("advice-provider");
    studio.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b),QUrl::fromLocalFile(c)});
    waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();},"three actual placed synthetic imports");
    const auto pid=studio.projectId();const auto imported=db.get("documents",pid);const auto clips=imported.value("clips").toArray();
    const auto a1=clips.at(0).toObject().value("assetId").toString(),a2=clips.at(1).toObject().value("assetId").toString(),a3=clips.at(2).toObject().value("assetId").toString();
    studio.perform("remove",{{"clipId",clips.at(2).toObject().value("id").toString()}});
    const auto before=db.get("documents",pid);require(before.value("assets").toArray().size()==3&&before.value("clips").toArray().size()==2,"unused source remains in bin");
    QJsonObject earlier;
    QByteArray originalTail;QDateTime originalMtime;
    for(const auto&mode:QStringList{"contrast","single","foreign-alias","forged-literal","model-command","extra-field","wrong-category","stale","cancel","fact","source-drift"}){
        const auto prompt=mode=="fact"?QStringLiteral("第二段视频画面是什么颜色？"):
            QStringLiteral("请评价一下当前草稿的画面，给我一些改善镜头衔接的建议，不要动草稿");
        const auto base=db.get("documents",pid);const auto posts=server.posts.size();
        QSet<QString> existing;for(auto v:db.list("jobs"))existing.insert(v.toObject().value("id").toString());
        QString jid;QTcpSocket*held=nullptr;QJsonArray selections;QJsonObject local;
        server.received=[&](const Capture&cap,QTcpSocket*socket){
            require(!held&&cap.images.isEmpty()&&server.posts.size()==posts+1&&!containsPrivate(cap.context),"only one bounded text request");
            for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("scope")==pid&&!existing.contains(j.value("id").toString()))jid=j.value("id").toString();}
            const auto job=db.get("jobs",jid),scope=job.value("readEvidenceScope").toObject(),cat=job.value("readEvidenceCatalog").toObject();
            const auto ranges=scope.value("ranges").toObject(),read=cap.context.value("readEvidence").toObject();
            const bool fact=mode=="fact";
            require(!jid.isEmpty()&&scope.value("strict")==true&&job.value("sourceScopeCertificate").toObject().value("kind")=="read"&&
                ranges.size()==(fact?1:2)&&ranges.contains(a2)&&!ranges.contains(a3)&&(fact||ranges.contains(a1)),"current placed-only real scope");
            require((read.value("contract")=="editorial_advice_selection_v1")==!fact,"advisory-specific marker only on advice");
            QJsonArray actualRefs;
            for(auto v:job.value("analysis").toArray()){
                const auto ref=v.toObject(),data=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
                const auto asset=ref.value("assetId").toString();
                require((asset==a1||asset==a2)&&ref.value("contentId").toString()==(asset==a1?ha:hb)&&
                    !data.value("segments").toArray().isEmpty(),"actual native frame observations, hashed source bytes");
                if(!fact)require(!data.value("audio").isObject(),"review not audio speech authority");
                actualRefs.append(QJsonObject{{"ref",ref},{"record",data}});
            }
            require(actualRefs.size()==ranges.size(),"actual evidence coverage");
            QSet<QString> sources;
            for(auto v:read.value("observations").toArray()){
                const auto r=v.toObject();const auto source=r.value("source").toString();
                if(sources.contains(source))continue;
                if(!fact)require(r.value("literal").toString().startsWith("本机抽帧平均色调：")&&
                    !r.value("literal").toString().contains("画面描述")&&r.value("modality")=="visual_scene","scene description omitted from advice wire");
                sources.insert(source);selections.append(pick(r));
            }
            require(selections.size()==ranges.size(),"opaque support per placed source");
            for(const auto&native:QStringList{pid,a1,a2,a3,jid,job.value("messageId").toString()})require(!cap.rawBody.contains(native.toUtf8()),"native ID escaped");
            require(!cap.rawBody.contains("ADVICE_PRIVATE_")&&!cap.rawBody.contains("PRIVATE EDITORIAL DRAFT"),"name/path escaped");
            local={{"catalog",cat},{"scope",scope},{"actualRefs",actualRefs},{"job",job}};
            capture(dir.filePath(mode+"-wire.json"),QJsonDocument::fromJson(cap.rawBody).object());
            capture(dir.filePath(mode+"-proof.json"),local);held=socket;
        };
        require(studio.send(prompt),studio.error());
        waitFor([&]{for(auto v:db.list("jobs")){auto j=v.toObject();if(j.value("scope")==pid&&!existing.contains(j.value("id").toString()))jid=j.value("id").toString();}
            return held||!server.error.isEmpty()||(!jid.isEmpty()&&terminal(db.get("jobs",jid)));},"native advice provider reached",120000);
        require(server.error.isEmpty()&&held,"actual advice provider reached");
        if(mode=="contrast")earlier=selections.first().toObject();
        if(mode=="single")selections=QJsonArray{selections.first()};
        if(mode=="foreign-alias")selections.replace(0,earlier);
        if(mode=="forged-literal"){auto r=selections.at(0).toObject();r["literal"]="unobserved statement";selections.replace(0,r);}
        QJsonArray ids;for(auto v:selections)ids.append(v.toObject().value("id"));
        QJsonObject result{{"reply","UNTRUSTED MODEL PROSE"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",selections}};
        if(mode!="fact")result["editorialSuggestion"]=QJsonObject{{"version",1},{"kind",mode=="single"?"visual_continuity_review":mode=="wrong-category"?"palette_preserve_trial":"palette_contrast_trial"},{"observations",ids}};
        if(mode=="extra-field"){auto f=result.value("editorialSuggestion").toObject();f["claim"]="fake facts";result["editorialSuggestion"]=f;}
        if(mode=="model-command")result["commands"]=QJsonArray{QJsonObject{{"type","remove"},{"clipId",clips.at(0).toObject().value("id")}}};
        auto expected=base;
        if(mode=="stale"){auto rows=expected.value("clips").toArray();auto first=rows.first().toObject();first["volume"]=.64;rows.replace(0,first);expected["clips"]=rows;db.saveDocument(expected);}
        if(mode=="source-drift"){
            QFile f(a);require(f.open(QIODevice::ReadWrite)&&f.size()>32,"fixture drift bytes available");
            originalMtime=f.fileTime(QFileDevice::FileModificationTime);const auto size=f.size();
            require(f.seek(size-8),"fixture tail position");originalTail=f.read(1);require(originalTail.size()==1,"fixture tail");
            QByteArray changed=originalTail;changed[0]=char(uchar(changed.at(0))^0x51);
            require(f.seek(size-8)&&f.write(changed)==1&&f.flush()&&f.setFileTime(originalMtime,QFileDevice::FileModificationTime),"actual same-size/mtime drift");
            f.close();require(QFileInfo(a).size()==size&&QFileInfo(a).lastModified()==originalMtime&&sha(a)!=ha,"actual byte drift confirmed");
        }
        if(mode=="cancel")studio.cancelJob(jid);
        else Loopback::answer(held,result);
        waitFor([&]{return terminal(db.get("jobs",jid));},"native editorial terminal");
        const auto done=db.get("jobs",jid),after=db.get("documents",pid);
        capture(dir.filePath(mode+"-terminal.json"),{{"before",base},{"expected",expected},{"after",after},{"job",done}});
        require(server.posts.size()==posts+1&&after==expected&&!db.hasRoundEdits(pid,jid)&&done.value("outputPath").toString().isEmpty(),"one actual provider, zero native edits/exports");
        const auto reply=done.value("reply").toString();
        if(mode=="contrast"||mode=="single")require(done.value("status")=="completed"&&done.value("readEvidenceHostAnswer")==true&&
            reply.contains("建议：")&&reply.contains("仅依据已核对的抽帧样本")&&!reply.contains("UNTRUSTED")&&!reply.contains("画面描述"),"useful conditional advice, no provider prose");
        else if(mode!="fact")require(done.value("status")!="completed"&&!reply.contains("fake facts")&&!reply.contains("unobserved statement"),"reject malformed, stale or inapplicable candidate");
        else require(!reply.contains("建议：")&&!reply.contains("UNTRUSTED"),"ordinary factual read not downgraded into advice");
    }
    {QFile f(a);require(f.open(QIODevice::ReadWrite)&&f.seek(f.size()-8)&&f.write(originalTail)==1&&f.flush()&&
        f.setFileTime(originalMtime,QFileDevice::FileModificationTime),"restore independent synthetic drift fixture");}
    require(sha(a)==ha&&sha(b)==hb&&sha(c)==hc,"original source bytes restored/unchanged");
    std::cout<<"PASS grounded editorial advice, native source proof, redacted wire, zero native writes\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto f:{"ANTCUT_OWNER_TURN_ARBITRATION_ENABLE","ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE",
        "ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_MEASURED_TONE_ENABLE","ANTCUT_PROVIDER_READ_ALIAS_ENABLE",
        "ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","ANTCUT_EDITORIAL_ADVICE_ENABLE"})qputenv(f,"1");
    try{actual();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
