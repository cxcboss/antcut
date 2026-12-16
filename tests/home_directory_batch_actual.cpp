#include "homebatchlocal.h"
#include "homeprivatestage.h"
#include "homescope.h"
#include "studio.h"
#include "media/mediaengine.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QProcess>
#include <QFile>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QStandardPaths>
#include <QtEndian>
#include <cmath>

namespace {
void tick(){QEventLoop loop;QTimer::singleShot(12,&loop,&QEventLoop::quit);loop.exec();}
void wait(const std::function<bool()>&ready,const QString&label,int ms=90000){
    QElapsedTimer timer;timer.start();while(!ready()){require(timer.elapsed()<ms,label);tick();}
}
QByteArray run(const QString&program,const QStringList&args){
    QProcess p;p.start(QStandardPaths::findExecutable(program),args);
    require(p.waitForStarted()&&p.waitForFinished(60000)&&p.exitCode()==0,QString::fromUtf8(p.readAllStandardError()));
    return p.readAllStandardOutput();
}
void video(const QString&path,const QString&color,int frequency){
#ifdef Q_OS_WIN
    const QString codec="libopenh264";
#else
    const QString codec="libx264";
#endif
    run("ffmpeg",{"-nostdin","-loglevel","error","-n","-f","lavfi","-i","color="+color+":s=320x180:r=24",
        "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000").arg(frequency),"-t","3.5","-c:v",codec,
        "-pix_fmt","yuv420p","-c:a","aac","-threads","1",path});
}
QString sha(const QString&path){QFile f(path);require(f.open(QIODevice::ReadOnly),"source");QCryptographicHash h(QCryptographicHash::Sha256);
    require(h.addData(&f),"hash");return QString::fromLatin1(h.result().toHex());}
QList<QJsonObject> jobs(const Store&db,const QString&prompt,bool managers){
    QList<QJsonObject> result;
    for(auto v:db.list("jobs")){auto j=v.toObject();if(j.value("prompt")==prompt&&j.value("manager").toBool()==managers)result.append(j);}
    return result;
}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","awaiting_input","cancelled"}.contains(j.value("status").toString());}
void attach(Studio&s,const QString&path,const QString&role="auto"){
    s.goHome();s.attachUrls({QUrl::fromLocalFile(path)});
    require(s.attachments().size()==1,"fixture attached directory");
    if(role!="auto")s.setAttachmentRole(s.attachments().first().toMap().value("id").toString(),role);
}
void checkDraft(const Store&db,const QJsonObject&j,const QString&literal,bool caption,bool exported,const QString&out){
    require(j.value("status")=="completed","native batch not completed: "+j.value("error").toString());
    const auto pid=j.value("projectId").toString(),path=j.value("sourcePath").toString(),id=j.value("id").toString();
    const auto doc=db.get("documents",pid),input=j.value("homeDirectoryInput").toObject();
    require(HomeDirectoryBatch::receiptCurrent(db,j,doc,HomeDirectoryBatch::speechStep(j))&&
        db.hasActiveAIRoundEdits(pid,id,2),"exact native history proof");
    QJsonObject picture,voice,sub,src,generated;
    for(auto v:doc.value("clips").toArray()){const auto r=v.toObject();
        if(r.value("track")=="video")picture=r;else if(r.value("track")=="voice")voice=r;
        else if(r.value("track")=="subtitle")sub=r;else require(false,"extra track");}
    for(auto v:doc.value("assets").toArray()){const auto a=v.toObject();if(a.value("kind")=="video")src=a;else generated=a;}
    require(src.value("path")==path&&src.value("contentId")==sha(path)&&picture.value("assetId")==src.value("id")&&
        picture.value("startMs").toInteger()==0&&picture.value("inMs").toInteger()==0&&picture.value("durationMs")==src.value("durationMs")&&
        picture.value("volume").toDouble(1)==1&&voice.value("assetId")==generated.value("id")&&generated.value("contentId")==sha(generated.value("path").toString())&&
        voice.value("startMs").toInteger()==0&&voice.value("speechChoice")=="system"&&generated.value("name")==literal&&
        (caption?(sub.value("text")==literal&&sub.value("pairId")==voice.value("pairId")&&sub.value("durationMs")==voice.value("durationMs")):sub.isEmpty()),
        "native draft exact literal and peers");
    const auto output=j.value("outputPath").toString();
    if(!exported){require(output.isEmpty(),"unexpected output");return;}
    require(QFileInfo(output).isFile()&&QFileInfo(output).canonicalPath()==QFileInfo(out).canonicalFilePath(),"native output target");
    const auto finalProof=j.value("homeDirectoryFinalProof").toObject();
    require(finalProof.value("path")==output&&finalProof.value("sha256")==sha(output)&&
        j.value("homeDirectoryRenderProof").toObject().value("sha256")==finalProof.value("sha256")&&
        finalProof.value("objectStamp")==ProposalSourceProof::nativeFileStamp(output),"actual render and renamed full byte proof");
    const auto probe=QJsonDocument::fromJson(run("ffprobe",{"-v","error","-show_entries","stream=codec_type,width,height:format=duration","-of","json",output})).object();
    int videoCount=0,audioCount=0;
    for(auto v:probe.value("streams").toArray()){const auto r=v.toObject();
        if(r.value("codec_type")=="video"){++videoCount;require(r.value("width")==320&&r.value("height")==180,"frame geometry");}
        if(r.value("codec_type")=="audio")++audioCount;}
    require(videoCount==1&&audioCount==1&&std::abs(probe.value("format").toObject().value("duration").toString().toDouble()-3.5)<.15,"real output streams");
    const auto pcm=run("ffmpeg",{"-nostdin","-loglevel","error","-i",output,"-map","0:a:0","-ac","1","-ar","8000","-f","s16le","pipe:1"});
    double sum=0;for(qsizetype i=0;i+1<pcm.size();i+=2){auto x=qFromLittleEndian<qint16>(pcm.constData()+i);sum+=double(x)*x;}
    require(pcm.size()>50000&&std::sqrt(sum/(pcm.size()/2))>100,"real decoded sound");
    const auto audioWindow=[](const QString&file,QString start,QString length){return run("ffmpeg",{"-nostdin","-loglevel","error",
        "-ss",start,"-i",file,"-t",length,"-map","0:a:0","-ac","1","-ar","8000","-f","s16le","pipe:1"});};
    require(voice.value("durationMs").toInteger()<2600,"known short literal leaves independent original sound window");
    const auto before=audioWindow(path,"2.6","0.6"),after=audioWindow(output,"2.6","0.6");
    require(before.size()==after.size()&&before.size()==9600,"original sound comparison length");
    double aa=0,bb=0,ab=0;
    for(qsizetype i=0;i<before.size();i+=2){const double a=qFromLittleEndian<qint16>(before.constData()+i),b=qFromLittleEndian<qint16>(after.constData()+i);
        aa+=a*a;bb+=b*b;ab+=a*b;}
    const auto corr=ab/std::sqrt(aa*bb),gain=std::sqrt(bb/aa);
    require(corr>.995&&std::abs(gain-1)<.02,"original sound after narration remains aligned and same gain");
    const auto first=audioWindow(path,"0","1.0"),mixed=audioWindow(output,"0","1.0");
    require(first.size()==mixed.size()&&first.size()>=15000,"voice comparison");
    double residual=0;
    for(qsizetype i=0;i<first.size();i+=2){double delta=qFromLittleEndian<qint16>(first.constData()+i)-qFromLittleEndian<qint16>(mixed.constData()+i);residual+=delta*delta;}
    const auto voiceRms=std::sqrt(residual/(first.size()/2))/32768.;
    require(voiceRms>.02,"actual added audible narration contribution");
    const auto image=[](const QString&file){return run("ffmpeg",{"-nostdin","-loglevel","error","-ss","2.9","-i",file,
        "-frames:v","1","-vf","scale=16:9","-f","rawvideo","-pix_fmt","rgb24","pipe:1"});};
    const auto sourceFrame=image(path),outputFrame=image(output);
    require(sourceFrame.size()==432&&outputFrame.size()==432,"decoded comparison frame");
    double mae=0;for(qsizetype i=0;i<sourceFrame.size();++i)mae+=std::abs(int(uchar(sourceFrame.at(i)))-int(uchar(outputFrame.at(i))));
    mae/=sourceFrame.size();require(mae<3,"late picture retains correct source color");
    qInfo().noquote()<<QFileInfo(output).fileName()<<"original PCM correlation"<<corr<<"gain"<<gain<<"voice residual RMS"<<voiceRms<<"late RGB MAE"<<mae;
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        const QString parent=qEnvironmentVariable("ANTCUT_HOME_DIRECTORY_CAPTURE",QDir::tempPath());
        require(QDir().mkpath(parent),"capture root");
        QTemporaryDir tmp(QDir(parent).filePath("home-directory-native-XXXXXX"));require(tmp.isValid(),"fixture");
        tmp.setAutoRemove(false);QDir base(tmp.path());qInfo().noquote()<<tmp.path();
        for(const auto&n:{"sources","other","exports","library"})require(base.mkdir(n),"fixture folders");
        const auto a=base.filePath("sources/alpha.mp4"),b=base.filePath("sources/beta.mp4"),foreign=base.filePath("other/excluded.mp4");
        video(a,"0x9a2733",311);video(b,"0x3779ac",503);video(foreign,"0x22a767",719);
        const auto hashA=sha(a),hashB=sha(b),hashForeign=sha(foreign),library=base.filePath("library"),output=base.filePath("exports");
        // Actual nested output subdirectory must never enter source scope.
        require(QDir(base.filePath("sources")).mkdir("剪辑成片"),"nested output");
        require(QFile::copy(foreign,base.filePath("sources/剪辑成片/old-output.mp4")),"create excluded output");
#ifndef Q_OS_WIN
        require(QFile::link(foreign,base.filePath("sources/outside-link.mp4")),"outside symlink");
#endif
        const auto draft=QStringLiteral("请把这个目录内的两条视频逐条剪辑；新增对应字幕和旁白；配音文案为「收纳完成」；只保存草稿。");
        const auto render=QStringLiteral("整个目录两条原片各自处理，制作旁白和字幕，旁白内容是“放回原位”，每条成片分别导出。");
        require(HomeDirectoryBatch::intent(draft).value("caption")==true&&HomeDirectoryBatch::intent(draft).value("export")==false&&
            HomeDirectoryBatch::intent(render).value("export")==true,"independent complete grammar");
        for(const auto&p:{QStringLiteral("如果以后把这个目录两条视频分别剪辑，添加旁白，旁白说「不改」"),
                          QStringLiteral("请把这个目录内的两条视频逐条剪辑，添加旁白，旁白说「保持原样」，添加背景音乐。"),
                          QStringLiteral("请告诉我“整个目录两条原片各自处理，制作旁白，旁白说什么”"),
                          QStringLiteral("整个目录两条视频各自处理，添加旁白，旁白说「保持原样」，每条导出，不要导出。")})
            require(HomeDirectoryBatch::intent(p).isEmpty(),"unknown/quote/deferred cannot authorize");
        Store db(library);QJsonObject saved;
        const auto initialCatalog=db.list("sources");
        {
            MediaEngine media;Studio s(library,&media);s.resumeAfterOpen();s.setOutputDirectory(output);
            attach(s,base.filePath("sources"));require(s.send(draft),"send draft");
            wait([&]{const auto found=jobs(db,draft,false);return found.size()==2&&terminal(found[0])&&terminal(found[1]);},"draft jobs");
            require(s.sessionBatches().size()==2 && s.sessionExports().isEmpty(),"session batch must contain only the two draft jobs");
            QSet<QString> paths;for(const auto&j:jobs(db,draft,false)){checkDraft(db,j,"收纳完成",true,false,output);paths.insert(j.value("sourcePath").toString());saved=j;}
            require(paths==QSet<QString>{QFileInfo(a).canonicalFilePath(),QFileInfo(b).canonicalFilePath()}&&QDir(output).entryList({"*.mp4"},QDir::Files).isEmpty(),"scope and no output");
            // Read genuine journal and actively prove copied/forged receipt not sufficient.
            const auto sid=HomeDirectoryBatch::speechStep(saved);const auto actual=db.get("documents",saved.value("projectId").toString());
            const auto receipt=db.get(HomeDirectoryBatch::receiptSpace(),sid);
            auto forged=receipt;forged["seq"]=0;db.put(HomeDirectoryBatch::receiptSpace(),sid,forged);
            require(!HomeDirectoryBatch::receiptCurrent(db,saved,actual,sid),"forged seq");
            forged=receipt;forged["patchHash"]=QString(64,'0');db.put(HomeDirectoryBatch::receiptSpace(),sid,forged);
            require(!HomeDirectoryBatch::receiptCurrent(db,saved,actual,sid),"forged patch");
            db.put(HomeDirectoryBatch::receiptSpace(),sid,receipt);
            s.openProject(saved.value("projectId").toString());const auto before=db.get("documents",saved.value("projectId").toString());
            s.undoRound();require(db.get("documents",saved.value("projectId").toString()).value("clips").toArray().isEmpty(),"native round undo");
            s.redo();s.redo();require(db.get("documents",saved.value("projectId").toString()).value("clips")==before.value("clips"),"native round redo");
            // Actual subsequent manual re-synthesis must resolve the
            // durable supported system voice without a synthetic style ID.
            QJsonObject voice,caption;
            for(auto v:before.value("clips").toArray()){const auto row=v.toObject();
                if(row.value("track")=="voice")voice=row;else if(row.value("track")=="subtitle")caption=row;}
            const auto pid=saved.value("projectId").toString(),capId=caption.value("id").toString(),voiceId=voice.value("id").toString();
            s.perform("subtitle",{{"clipId",capId},{"text","手动调整"}});
            s.readClip(capId,{},false);
            wait([&]{const auto d=db.get("documents",pid);for(auto v:d.value("clips").toArray()){
                const auto r=v.toObject();if(r.value("id")==voiceId&&r.value("assetId")!=voice.value("assetId")&&r.value("speechChoice")=="system")return true;}return false;},
                "native manual subsequent system voice");
            require(s.error().isEmpty()&&db.list("sources")==initialCatalog,"batch did not register global source");
            attach(s,base.filePath("sources"));require(s.send(render),"send export");
            wait([&]{const auto found=jobs(db,render,false);return found.size()==2&&terminal(found[0])&&terminal(found[1]);},"export jobs",180000);
            for(const auto&j:jobs(db,render,false))checkDraft(db,j,"放回原位",true,true,output);
            require(QDir(output).entryList({"*.mp4"},QDir::Files).size()==2,"exact two files");
            // Dispatch-time addition after durable send must never expand.
            const auto drift=QStringLiteral("该目录所有视频分别处理，添加旁白，旁白说「只处理当前」；每条单独导出。");
            attach(s,base.filePath("sources"));require(s.send(drift),"send drift");
            require(QFile::copy(foreign,base.filePath("sources/newly-added.mp4")),"post-send addition");
            wait([&]{const auto found=jobs(db,drift,true);return found.size()==1&&terminal(found[0]);},"drift terminal");
            require(jobs(db,drift,false).isEmpty(),"drift must not create draft");
            const auto reference=QStringLiteral("这个文件夹所有视频各自剪辑，添加旁白，旁白说「参考禁止改动」；每条单独导出。");
            attach(s,base.filePath("sources"),"reference");require(s.send(reference),"send reference");
            wait([&]{const auto found=jobs(db,reference,true);return found.size()==1&&terminal(found[0]);},"reference terminal");
            require(jobs(db,reference,false).isEmpty(),"reference only must not create draft");
            require(QDir(output).entryList({"*.mp4"},QDir::Files).size()==2,"negative outputs");
            require(base.mkdir("late")&&QFile::copy(a,base.filePath("late/a.mp4"))&&QFile::copy(b,base.filePath("late/b.mp4")),"late fixture");
            const auto changed=base.filePath("late/a.mp4");
            const auto late=QStringLiteral("所附目录两条视频逐个剪辑，添加旁白，旁白说「保留各自」；每条单独导出。");
            attach(s,base.filePath("late"));require(s.send(late),"late send");
            wait([&]{return jobs(db,late,false).size()==2;},"late children");
            const auto batch=jobs(db,late,false).first().value("batchId").toString();
            s.pauseBatch(batch);
            const QString oldHash=sha(changed);const auto modified=QFileInfo(changed).lastModified();
            QFile file(changed);require(file.open(QIODevice::ReadWrite)&&file.seek(file.size()-1),"mutate synthetic source");
            const auto old=file.read(1);require(old.size()==1&&file.seek(file.size()-1)&&file.write(QByteArray(1,char(old.at(0)^1)))==1&&file.flush(),"same size mutate");
            require(file.setFileTime(modified,QFileDevice::FileModificationTime),"restore mtime");file.close();
            require(sha(changed)!=oldHash,"different actual bytes");
            s.resumeBatch(batch);
            wait([&]{const auto found=jobs(db,late,false);return found.size()==2&&terminal(found[0])&&terminal(found[1]);},"late terminal");
            for(const auto&j:jobs(db,late,false)){
                if(j.value("sourcePath")==QFileInfo(changed).canonicalFilePath()){
                    require(j.value("status")=="failed"&&j.value("outputPath").toString().isEmpty()&&
                        !db.applied(HomeDirectoryBatch::speechStep(j)),"changed source must not speak or export");
                }else checkDraft(db,j,"保留各自",false,true,output);
            }
            require(QDir(output).entryList({"*.mp4"},QDir::Files).size()==3,"only unaffected source exported");
            require(base.mkdir("cancel")&&QFile::copy(a,base.filePath("cancel/a.mp4"))&&QFile::copy(b,base.filePath("cancel/b.mp4")),"cancel fixture");
            const auto cancel=QStringLiteral("当前文件夹两条视频分别处理，添加字幕和旁白，旁白说「就此保留」。");
            attach(s,base.filePath("cancel"));require(s.send(cancel),"cancel send");
            wait([&]{return jobs(db,cancel,false).size()==2;},"cancel children");
            const auto children=jobs(db,cancel,false);const auto cancelBatch=children.first().value("batchId").toString();
            s.pauseBatch(cancelBatch);s.cancelJob(children.first().value("id").toString());s.resumeBatch(cancelBatch);
            wait([&]{const auto found=jobs(db,cancel,false);return found.size()==2&&terminal(found[0])&&terminal(found[1]);},"cancel terminal");
            for(const auto&j:jobs(db,cancel,false)){
                if(j.value("id")==children.first().value("id"))
                    require(j.value("status")=="cancelled"&&!db.applied(HomeDirectoryBatch::speechStep(j)),"cancelled before speech");
                else checkDraft(db,j,"就此保留",true,false,output);
            }
            require(QDir(output).entryList({"*.mp4"},QDir::Files).size()==3,"cancel no duplicate output");
        }
        // Cold open terminal records cannot repeat already published outputs.
        {
            QMap<QString,QString> completed;
            for(const auto&j:jobs(db,render,false)){const auto p=j.value("outputPath").toString();completed[p]=sha(p);}
            MediaEngine media;Studio s(library,&media);s.resumeAfterOpen();for(int i=0;i<20;++i)tick();
            for(auto it=completed.begin();it!=completed.end();++it)require(sha(it.key())==it.value(),"cold output unchanged");
            require(QDir(output).entryList({"*.mp4"},QDir::Files).size()==3,"no cold duplicate");
        }
        // Pause exactly after the real renderer has produced and hashed a
        // staged MP4 but before the native rename. Reopen from durable
        // proof, not a handwritten stage. A second run tampers with the
        // actual staged object after closing the host.
        for(const bool tamper:{false,true}){
            const QString stem=tamper?"sealed-tamper":"sealed-resume";
            require(base.mkdir(stem)&&QFile::copy(a,base.filePath(stem+"/single.mp4")),"sealed fixture");
            const QString prompt=tamper?
                QStringLiteral("这批目录一条视频逐条处理，添加字幕和旁白，旁白说「原样核对」；逐条导出。"):
                QStringLiteral("这个目录一条视频各自剪辑，添加旁白，旁白说「正常恢复」；每条单独导出。");
            QString bid,id,staged,expectedDigest,destination;
            {
                MediaEngine media;Studio s(library,&media);s.resumeAfterOpen();s.setOutputDirectory(output);
                QObject::connect(&s,&Studio::jobsChanged,&s,[&]{
                    if(!id.isEmpty())return;
                    const auto found=jobs(db,prompt,false);if(found.size()!=1)return;
                    const auto j=found.first(),proof=j.value("homeDirectoryRenderProof").toObject();
                    if(proof.isEmpty()||j.value("status")!="running"||QFileInfo::exists(j.value("outputPath").toString()))return;
                    id=j.value("id").toString();bid=j.value("batchId").toString();staged=j.value("stageFile").toString();
                    destination=j.value("outputPath").toString();expectedDigest=proof.value("sha256").toString();
                    s.pauseBatch(bid);
                });
                attach(s,base.filePath(stem));require(s.send(prompt),"sealed send");
                wait([&]{return !id.isEmpty()&&db.get("jobs",id).value("status")=="paused";},"actual rendered stage pause",120000);
                require(QFileInfo(staged).isFile()&&sha(staged)==expectedDigest&&!QFileInfo::exists(destination),"actual persisted staged bytes");
                const auto paused=db.get("jobs",id);
                require(HomePrivateStage::stageNamespace(paused,staged)&&QFileInfo(QFileInfo(staged).absolutePath()).isHidden()&&
                    paused.value("homeDirectoryRenderProof").toObject().value("stageOwner")==HomePrivateStage::sealIdentity(paused)&&
                    !QDir(output).entryList({QFileInfo(staged).fileName()},QDir::Files|QDir::Hidden).contains(QFileInfo(staged).fileName()),
                    "actual paused sealed stage lies under private directory");
            }
            if(tamper){
                const auto modified=QFileInfo(staged).lastModified();const auto size=QFileInfo(staged).size();
                QFile file(staged);require(file.open(QIODevice::ReadWrite)&&file.seek(size-1),"own actual staged mutation");
                const auto byte=file.read(1);require(byte.size()==1&&file.seek(size-1)&&file.write(QByteArray(1,char(byte.at(0)^1)))==1&&file.flush()&&
                    file.setFileTime(modified,QFileDevice::FileModificationTime),"same size and mtime staged mutation");file.close();
                require(QFileInfo(staged).size()==size&&QFileInfo(staged).lastModified()==modified&&sha(staged)!=expectedDigest,"actual tamper");
            }
            {
                MediaEngine media;Studio s(library,&media);s.resumeAfterOpen();s.resumeBatch(bid);
                wait([&]{return terminal(db.get("jobs",id));},"sealed cold terminal");
                const auto j=db.get("jobs",id);
                if(tamper)require(j.value("status")=="failed"&&!QFileInfo::exists(destination)&&QFileInfo(staged).isFile()&&
                    sha(staged)!=expectedDigest,"corrupt sealed file must not publish or overwrite");
                if(tamper)require(HomePrivateStage::stageNamespace(j,staged)&&QFileInfo(QFileInfo(staged).absolutePath()).isHidden(),
                    "corrupt actual retained stage remains private across cold open");
                else {
                    checkDraft(db,j,"正常恢复",false,true,output);
                    require(sha(j.value("outputPath").toString())==expectedDigest&&!QFileInfo::exists(staged),"cold sealed file faithfully moved");
                    require(HomePrivateStage::finalNamespace(j,j.value("outputPath").toString()),"cold exact final visible and regular");
                }
            }
        }
        require(QDir(output).entryList({"*.mp4"},QDir::Files).size()==4,"cold proof no extra visible files");
        require(db.list("sources")==initialCatalog,"all batches preserved global source catalog");
        {MediaEngine media;Studio s(library,&media);s.perform("addSource",{{"path",base.filePath("other")}});
            const auto added=db.get("sources",QFileInfo(base.filePath("other")).canonicalFilePath());
            require(added.value("explicitDirectory").toBool()&&db.count("sources")==initialCatalog.size()+1,
                "existing explicit Add Source retained");}

        require(sha(a)==hashA&&sha(b)==hashB&&sha(foreign)==hashForeign,"source SHA unchanged");
        qInfo()<<"Actual Home directory draft/export, bounds, receipts, undo redo, source integrity and cold output passed";
        return 0;
    }catch(const std::exception&e){qCritical().noquote()<<e.what();return 1;}
}
