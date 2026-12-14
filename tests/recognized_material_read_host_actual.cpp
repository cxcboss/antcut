// A native Studio journey with actual recognition/Store data; the endpoint
// recognizes synthetic pixels independently and no subsequent inquiry posts.
#define main source_understanding_existing_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "currenttimelineevidence.h"
#include "core/sourceunderstandingcatalog.h"
#include "turnexecutioncontract.h"
#include <QPainter>
#include <QFont>
#include <QColor>
namespace C=SourceUnderstandingCatalog;
namespace E=CurrentTimelineEvidence;
namespace H=RecognizedMaterialReadHost;
namespace S=SourceUnderstandingPlanProof;
namespace {
// Deterministic local synthetic pixels. The loopback observer checks frame
// color and white lettering pixels before emitting its known fixture label.
// This validates actual transport/receipt and local reuse, not open-model OCR.
QString labeledVideo(const QTemporaryDir&tmp,const QString&name,const QString&color,const QString&wav={},int seconds=6){
    QImage img(160,90,QImage::Format_RGB32);img.fill(QColor(color));
    QPainter painter(&img);painter.setPen(Qt::white);QFont font;font.setPixelSize(15);font.setBold(true);painter.setFont(font);
    painter.drawText(QRect(5,2,150,25),Qt::AlignCenter,color=="blue"?"VISIBLE BLUE":"VISIBLE RED");painter.end();
    const auto file=tmp.filePath(name+".png"),output=tmp.filePath(name+".mp4");
    require(img.save(file),"synthetic text frame");
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-loop","1","-framerate",seconds>6?"2":"25","-i",file};
    if(!wav.isEmpty())args+=QStringList{"-i",wav};
    args+=QStringList{"-map","0:v:0"};
    if(!wav.isEmpty())args+=QStringList{"-map","1:a:0","-af","apad","-c:a","aac"};
    args+=QStringList{"-t",QString::number(seconds),"-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",output};
    require(QProcess::execute(AudioTiming::executable("ffmpeg"),args)==0,"synthetic labeled video");
    return QFileInfo(output).canonicalFilePath();
}
void answerLabeled(Endpoint&ep,const QString&color,int duration,const QString&digest,const QString&path){
    require(ep.pending&&ep.imageCount>0&&ep.lastImages.size()==ep.imageCount&&!ep.lastRaw.contains(digest.toUtf8())&&
        !ep.lastRaw.contains(path.toUtf8()),"actual isolated image request");
    const auto frames=ep.lastPlan["frames"].toArray();require(frames.size()==ep.imageCount,"sample frames");
    QJsonArray observations;
    for(qsizetype i=0;i<frames.size();++i){
        const auto f=frames.at(i).toObject();const auto image=ep.lastImages.at(i);
        require(f["sampleMs"].toInteger()>=0&&f["sampleMs"].toInteger()<duration&&!image.isNull(),"actual sample clock");
        const auto pixel=image.pixelColor(image.width()/2,image.height()/2);
        require(color=="blue"?pixel.blue()>pixel.red()+60:pixel.red()>pixel.blue()+60,"actual sample source color");
        int white=0;for(int y=0;y<image.height()/3;++y)for(int x=0;x<image.width();++x){
            const auto c=image.pixelColor(x,y);if(c.red()>190&&c.green()>190&&c.blue()>190)++white;
        }
        require(white>20,"expected actual visible lettering");
        observations.append(QJsonObject{{"frameId",f["frameId"]},{"scene",color+" frame"},{"events",QJsonArray{"visible lettering"}},
            {"visibleText",QJsonArray{QJsonObject{{"text",color=="blue"?"VISIBLE BLUE":"VISIBLE RED"},{"role","caption"},{"box",QJsonValue::Null},{"uncertain",false}}}}});
    }
    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observations}}).toJson(QJsonDocument::Compact)));
}
QString newJob(Store&db,const QString&pid,const QSet<QString>&before,const char*marker){
    QString id;
    wait([&]{for(auto v:db.list("jobs")){
        const auto row=v.toObject();const auto key=row.value("id").toString();
        if(!before.contains(key)&&row.value("projectId")==pid&&row.contains(marker)){id=key;return true;}
    }return false;},"new marked native job");
    return id;
}
QJsonObject byAsset(const QJsonObject&doc,const QString&aid){
    for(auto v:doc.value("clips").toArray())if(v.toObject().value("assetId")==aid)return v.toObject();
    return {};
}
QString prompt(qint64 a,qint64 b,bool speech=false){
    return QStringLiteral("选中片段在时间线%1毫秒到%2毫秒的%3？").arg(a).arg(b).arg(speech?"原话是什么":"画面是什么");
}
// Every raw terminal/control snapshot is saved before assertions, in
// this test's private synthetic-only capture directory.
void captureRead(const QString&label,const QJsonObject&body){
    const auto root=qEnvironmentVariable("ANTCUT_RECOGNIZED_READ_CAPTURE");
    require(!root.isEmpty()&&QFileInfo(root).isDir(),"fresh isolated read capture required");
    static int next=0;const QDir d(root);
    QFile out(d.filePath(QString("%1-%2.json").arg(++next,3,10,QChar('0')).arg(label)));
    const auto bytes=QJsonDocument(body).toJson(QJsonDocument::Indented);
    require(out.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&out.write(bytes)==bytes.size()&&out.flush(),"preserve raw read evidence");
}
void verifyNoPost(Endpoint&ep,int count){
    QCoreApplication::processEvents();require(ep.models.size()==count&&!ep.pending,"local query called provider");
}
QString inquiry(Studio&s,Store&db,Endpoint&ep,int posts,const QString&pid,const QString&text,bool completed){
    const auto before=db.get("documents",pid);const auto jobs=jobIds(db);
    require(s.send(text),s.error());
    const auto id=newJob(db,pid,jobs,"recognizedMaterialReadAtSend");
    wait([&]{verifyNoPost(ep,posts);return terminal(db.get("jobs",id));},"actual local timeline observation");
    const auto j=db.get("jobs",id);
    const auto after=db.get("documents",pid);
    captureRead("terminal",{{"request",text},{"job",j},{"beforeHash",C::hash(before)},{"afterHash",C::hash(after)},
        {"expectedPosts",posts},{"actualPosts",ep.models.size()},{"roundEdits",db.hasRoundEdits(pid,id)},{"terminalReceipt",db.applied("dialogue-terminal/"+id)}});
    const bool statusMatches=j.value("status")== (completed?"completed":"awaiting_input"),
        commandsEmpty=j.value("commands").toArray().isEmpty(),noRound=!db.hasRoundEdits(pid,id),
        receipt=db.applied("dialogue-terminal/"+id),documentEqual=after==before;
    // Preserve the original conjunction; independently report the actual
    // failed predicate if the fixture or product fails again.
    if(!(statusMatches&&commandsEmpty&&noRound&&receipt&&documentEqual))
        qCritical()<<"D2 actual terminal diagnostic"
            << "requested" << text << "expected" << (completed?"completed":"awaiting_input")
            << "status" << j.value("status") << "stage" << j.value("stage")
            << "reply" << j.value("reply") << "boundCertificate" << !j.value("currentTimelineEvidenceAtSend").toObject().isEmpty()
            << "commandsEmpty" << commandsEmpty << "noRound" << noRound << "receipt" << receipt
            << "documentEqual" << documentEqual << "beforeRev" << before.value("revision") << "afterRev" << after.value("revision");
    require(statusMatches&&commandsEmpty&&noRound&&receipt&&documentEqual,
        "query changed draft, lacked exact terminal receipt or coverage");
    verifyNoPost(ep,posts);
    if(completed){
        const auto stats=j["recognizedMaterialReadStats"].toObject();
        require(stats["receiptCount"].toInt()>0&&stats["fullSnapshots"]==3&&stats["sourceBytesHashed"].toInteger()>0,"read proof cost receipt missing");
        qInfo()<<"recognized read stats"<<stats;
    }
    return j.value("reply").toString();
}
void inFlightControl(Studio&s,Store&db,Endpoint&ep,int posts,const QString&pid,const QString&text,bool cancel){
    const auto before=db.get("documents",pid);const auto jobs=jobIds(db);
    require(s.send(text),s.error());const auto id=newJob(db,pid,jobs,"recognizedMaterialReadAtSend");
    wait([&]{const auto j=db.get("jobs",id);return j["currentTimelineEvidenceAttempted"]==true||terminal(j);},"actual read worker admitted");
    const auto started=db.get("jobs",id);captureRead(cancel?"cancel-before":"owner-drift-before",{{"job",started},{"posts",ep.models.size()}});
    require(started["status"]=="running"&&started["currentTimelineEvidenceAttempted"]==true,"in-flight fixture precondition (never assume)");
    if(cancel)s.cancelJob(id);
    else{
        // Deliberate fixture-only persisted route fault after actual send,
        // not source receipt fabrication or a real user's record.
        const auto mid=started["messageId"].toString();auto owner=db.get("chat/"+pid,mid);
        owner["ownerProjectRoute"]=QJsonObject{};db.put("chat/"+pid,mid,owner);
    }
    wait([&]{verifyNoPost(ep,posts);return terminal(db.get("jobs",id));},"actual control terminal");
    const auto j=db.get("jobs",id),after=db.get("documents",pid);
    captureRead(cancel?"cancel-after":"owner-drift-after",{{"job",j},{"beforeHash",C::hash(before)},{"afterHash",C::hash(after)},{"posts",ep.models.size()}});
    require(j["status"]!="completed"&&j["dialogueVerified"]!=true&&j["commands"].toArray().isEmpty()&&
        !db.hasRoundEdits(pid,id)&&after==before,"stale/cancelled read became factual or changed draft");
    verifyNoPost(ep,posts);
}

}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_CURRENT_TIMELINE_EVIDENCE_ENABLE","0");
    qputenv("ANTCUT_RECOGNIZED_MATERIAL_READ_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture required");
        const auto capture=qEnvironmentVariable("ANTCUT_RECOGNIZED_READ_CAPTURE");
        require(!capture.isEmpty()&&QFileInfo(capture).isDir()&&QDir(capture).entryList(QDir::AllEntries|QDir::NoDotAndDotDot).isEmpty(),"fresh private capture directory required");
        require(QDir(capture).mkdir("visual-wire"),"private initial visual wire capture");
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE",QDir(capture).filePath("visual-wire").toUtf8());
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV"),expected=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(C::fingerprint(expected)&&sha(wav)==expected,"qualified synthetic audio required");
        const auto blue=labeledVideo(tmp,"scoped-blue","blue",wav),red=labeledVideo(tmp,"scoped-red","red");
        const auto blueHash=sha(blue),redHash=sha(red),root=tmp.filePath("library");
        Endpoint ep;ep.captureImages=true;
        QString pid,aid,rid,clip,queue;int posts=0;
        QJsonObject finalDoc,catState;
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            require(s.saveConnection({{"id","evidence-loopback"},{"name","evidence-loopback"},{"kind","api"},{"model","image-model"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),s.error());
            s.newProject("editable current evidence");pid=s.projectId();
            // This journey deliberately places the recognized sources by
            // hand only AFTER recognition. Default importUrls already
            // appends clips and would insert them a second time below.
            s.importBinUrls({QUrl::fromLocalFile(blue),QUrl::fromLocalFile(red)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==2;},"real source imports");
            require(db.get("documents",pid).value("clips").toArray().isEmpty(),"fixture bin import must not pre-place timeline");
            for(auto v:db.get("documents",pid).value("assets").toArray()){
                const auto row=v.toObject();
                if(QFileInfo(row.value("path").toString()).canonicalFilePath()==blue)aid=row.value("id").toString();
                else rid=row.value("id").toString();
            }
            require(!aid.isEmpty()&&!rid.isEmpty(),"actual asset IDs");
            s.setActiveConnectionId("evidence-loopback");
            const auto before=jobIds(db);s.reidentifyAllSource(true);
            const auto job=newJob(db,pid,before,"sourceUnderstandingQueue");
            queue=db.get("jobs",job).value("sourceUnderstandingQueue").toString();
            wait([&]{
                if(ep.pending){
                    const auto im=ep.lastImages.first();const auto color=im.pixelColor(im.width()/2,im.height()/2);
                    if(color.blue()>color.red()+70)answerLabeled(ep,"blue",6000,blueHash,blue);
                    else answerLabeled(ep,"red",6000,redHash,red);
                }
                return terminal(db.get("jobs",job));
            },"actual independent A2 recognition");
            require(db.get("jobs",job).value("status")=="completed"&&ep.models.size()==2,"actual source queue must finish");
            posts=ep.models.size();catState=C::state(db,queue);
            const auto asset=C::assetRow(db.get("documents",pid),aid);const auto label=asset["name"].toString();
            require(OwnerLocator::safeLiteral(label),"bin fixture name");
            const auto binPrompt=QStringLiteral("素材“%1”在原片0毫秒到6000毫秒的画面是什么？").arg(label);
            require(inquiry(s,db,ep,posts,pid,binPrompt,true).contains("blue frame"),"exact bin read failed");
            inquiry(s,db,ep,posts,pid,QStringLiteral("素材“missing-source”在原片0毫秒到6000毫秒的画面是什么？"),false);
            s.dropTimelineAsset(aid,0);
            s.dropTimelineAsset(rid,6000);
            auto doc=db.get("documents",pid);auto row=byAsset(doc,aid);clip=row.value("id").toString();
            const auto otherRow=byAsset(doc,rid);
            require(doc.value("clips").toArray().size()==2&&!clip.isEmpty()&&!otherRow.isEmpty()&&
                row.value("startMs")==0&&row.value("inMs")==0&&row.value("durationMs")==6000&&
                otherRow.value("startMs")==6000&&otherRow.value("inMs")==0&&otherRow.value("durationMs")==6000,
                "fixture must contain exactly two manually placed source intervals");
            s.setClipSelection({clip},clip);
            const auto beforeReply=inquiry(s,db,ep,posts,pid,prompt(0,row.value("durationMs").toInteger()),true);
            require(beforeReply.contains("blue frame")&&!beforeReply.contains("red frame"),"query crossed source scope");
            const auto visible=inquiry(s,db,ep,posts,pid,QStringLiteral("选中片段在时间线0毫秒到6000毫秒的画面文字是什么？"),true);
            require(visible.contains("VISIBLE BLUE")&&!visible.contains("VISIBLE RED")&&!visible.contains("blue frame"),"visible text modality boundary");
            const auto compare=inquiry(s,db,ep,posts,pid,QStringLiteral("选中片段在时间线0毫秒到6000毫秒的画面文字和原话是否一致？"),true);
            require(compare.contains("VISIBLE BLUE")&&compare.contains("原声转录待核对")&&compare.contains("候选"),"source speech/text compare not separated");
            const auto originalSpeech=inquiry(s,db,ep,posts,pid,prompt(0,row.value("durationMs").toInteger(),true),true);
            require(originalSpeech.contains("原声转录待核对"),"actual source speech not returned");
            s.perform("volume",{{"clipId",clip},{"volume",0.0}});
            const auto mutedSpeech=inquiry(s,db,ep,posts,pid,prompt(0,row.value("durationMs").toInteger(),true),true);
            require(mutedSpeech.contains("原片")&&mutedSpeech.contains("非混合成片")&&mutedSpeech.contains("原声转录待核对"),"current mute state and source speech conflated");
            s.perform("trim",{{"clipId",clip},{"inMs",500},{"durationMs",2000}});
            s.perform("setSpeed",{{"clipId",clip},{"speed",2.0}});
            s.perform("move",{{"clipId",clip},{"startMs",12000},{"magnetic",false}});
            doc=db.get("documents",pid);row=byAsset(doc,aid);
            require(row.value("volume")==0&&row.value("speed")==2&&row.value("inMs")==500,"manual edits not real");
            const auto start=row.value("startMs").toInteger(),end=start+row.value("durationMs").toInteger();
            const auto bound=E::bind(doc,{clip},E::parse(prompt(start,end)));
            require(bound&&bound->source.start==500&&bound->source.end==2500,"inverse edited map incorrect");
            s.setClipSelection({clip},clip);
            const auto editedReply=inquiry(s,db,ep,posts,pid,prompt(start,end),true);
            require(editedReply.contains("blue frame")&&!editedReply.contains("red frame")&&editedReply!=beforeReply,"updated source/time facts not recomputed");
            // Out-of-clip and multi-selection never read or fallback.
            inquiry(s,db,ep,posts,pid,prompt(start,end+1),false);
            const auto other=byAsset(doc,rid).value("id").toString();
            s.setClipSelection({clip,other},clip);inquiry(s,db,ep,posts,pid,prompt(start,end),false);
            s.undo();const auto undoDoc=db.get("documents",pid),undoRow=byAsset(undoDoc,aid);
            const auto us=undoRow.value("startMs").toInteger(),ue=us+undoRow.value("durationMs").toInteger();
            s.setClipSelection({clip},clip);inquiry(s,db,ep,posts,pid,prompt(us,ue),true);
            s.redo();finalDoc=db.get("documents",pid);
            require(ScopeEvidence::semanticHash(doc)==ScopeEvidence::semanticHash(finalDoc),"local query corrupted native undo/redo");
            // Identical bytes imported in another project do not inherit
            // the first project's queue receipt.
            s.newProject("separate unrecognized project");const auto otherPid=s.projectId();
            s.importBinUrls({QUrl::fromLocalFile(blue)});
            wait([&]{return db.get("documents",otherPid).value("assets").toArray().size()==1;},"peer same-byte import");
            require(db.get("documents",otherPid).value("clips").toArray().isEmpty(),"peer bin import must not pre-place timeline");
            const auto otherAid=db.get("documents",otherPid).value("assets").toArray().first().toObject().value("id").toString();
            s.dropTimelineAsset(otherAid,0);
            const auto peer=byAsset(db.get("documents",otherPid),otherAid);const auto peerClip=peer.value("id").toString();
            require(!peerClip.isEmpty()&&peer.value("startMs")==0&&peer.value("inMs")==0&&
                peer.value("durationMs")==6000&&db.get("documents",otherPid).value("clips").toArray().size()==1,
                "peer must contain exactly one manually placed source interval");
            s.setClipSelection({peerClip},peerClip);inquiry(s,db,ep,posts,otherPid,prompt(0,peer.value("durationMs").toInteger()),false);
            require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(finalDoc),"peer query altered first project");
            require(C::state(db,queue)==catState&&sha(blue)==blueHash&&sha(red)==redHash,"recognition cache/original changed");
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
            const auto doc=db.get("documents",pid),row=byAsset(doc,aid);
            require(ScopeEvidence::semanticHash(doc)==ScopeEvidence::semanticHash(finalDoc),"cold edited state changed");
            const auto start=row.value("startMs").toInteger(),end=start+row.value("durationMs").toInteger();
            s.setClipSelection({clip},clip);inquiry(s,db,ep,posts,pid,prompt(start,end),true);
            // Native saved endpoint drift; neither endpoint gets a query.
            const auto saved=db.get("connections","evidence-loopback");Endpoint changed;
            require(s.saveConnection({{"id","evidence-loopback"},{"endpoint",changed.url().section('?',0,0)},
                {"vision",true},{"visionModel","image-model"}}),s.error());
            inquiry(s,db,ep,posts,pid,prompt(start,end),false);
            captureRead("endpoint-drift",{{"actualPosts",changed.models.size()},{"pending",changed.pending!=nullptr}});
            require(changed.models.isEmpty()&&!changed.pending,"changed endpoint received query");
            db.put("connections","evidence-loopback",saved);
            // Isolated registry fault injection must change the actual
            // configured recognition model, not just display settings.
            auto modelDrift=saved;modelDrift.remove("visionModels");modelDrift["visionModel"]="changed-vision";
            db.put("connections","evidence-loopback",modelDrift);
            captureRead("model-drift",{{"oldRoute",S::recognitionRoute(saved,"image-model")},{"newRoute",S::recognitionRoute(modelDrift,"image-model")}});
            require(S::recognitionRoute(saved,"image-model")!=S::recognitionRoute(modelDrift,"image-model"),"model drift fixture must actually differ");
            inquiry(s,db,ep,posts,pid,prompt(start,end),false);db.put("connections","evidence-loopback",saved);
            const auto oldCli=qgetenv("ANT_WHISPER_CLI");const bool hadCli=qEnvironmentVariableIsSet("ANT_WHISPER_CLI");
            qputenv("ANT_WHISPER_CLI",tmp.filePath("missing-recognition-runtime").toUtf8());
            inquiry(s,db,ep,posts,pid,prompt(start,end,true),false);
            if(hadCli)qputenv("ANT_WHISPER_CLI",oldCli);else qunsetenv("ANT_WHISPER_CLI");
            inquiry(s,db,ep,posts,pid,prompt(start,end),true);
            inFlightControl(s,db,ep,posts,pid,prompt(start,end),true);
            inFlightControl(s,db,ep,posts,pid,prompt(start,end),false);
            // Preserve length and mtime, but change actual bytes. Only
            // synthetic original is modified deliberately as stale control.
            QFile file(blue);require(file.open(QIODevice::ReadWrite),"stale fixture open");
            const auto mtime=file.fileTime(QFileDevice::FileModificationTime);
            require(file.seek(32),"stale position");const auto old=file.read(1);require(old.size()==1&&file.seek(32),"stale byte");
            require(file.write(QByteArray(1,char(old[0]^1)))==1&&file.flush()&&file.setFileTime(mtime,QFileDevice::FileModificationTime),"stale write");
            file.close();require(sha(blue)!=blueHash,"stale fixture unchanged");
            inquiry(s,db,ep,posts,pid,prompt(start,end),false);
            require(C::state(db,queue)==catState,"query republished source cache");
        }
        return 0;
    }catch(const std::exception&e){qCritical()<<e.what();return 1;}
}
