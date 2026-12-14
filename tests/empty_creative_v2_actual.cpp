#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include <cmath>

namespace {
QString toneClip(const QTemporaryDir&tmp,const QString&name,const QString&color,int hz){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","color="+color+":s=160x90:r=25:d=3",
        "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),"-t","3","-threads","1",
        "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",path})==0,"real synthetic media");return path;
}
QString sourceSha(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"actual source open");QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"actual source hash");return QString::fromLatin1(h.result().toHex());}
void outputCheck(const QString&p){
    QProcess rgb;rgb.start("ffmpeg",{"-nostdin","-v","error","-i",p,"-map","0:v:0","-vf","scale=16:16,format=rgb24","-f","rawvideo","-threads","1","-"});
    require(rgb.waitForFinished(30000)&&rgb.exitCode()==0,"decode actual video");
    const auto b=rgb.readAllStandardOutput();constexpr int frame=16*16*3;
    require(b.size()%frame==0&&b.size()/frame==75,"actual film clock");
    const auto channel=[&](int f,int ch){int sum=0;for(int n=0;n<256;++n)sum+=uchar(b[f*frame+n*3+ch]);return sum/256.;};
    require(channel(10,0)>180&&channel(10,2)<60&&channel(64,2)>180&&channel(64,0)<60,"actual source sequence red to blue");
    QProcess pcm;pcm.start("ffmpeg",{"-nostdin","-v","error","-i",p,"-map","0:a:0","-f","s16le","-ac","1","-ar","48000","-"});
    require(pcm.waitForFinished(30000)&&pcm.exitCode()==0,"decode actual audio");
    const auto audio=pcm.readAllStandardOutput();require(audio.size()>=286000,"actual original audio duration");
    const auto power=[&](int first,int hz){double re=0,im=0;for(int i=0;i<12000;++i){const int j=2*(first+i);
        const auto sample=qint16(quint16(uchar(audio[j]))|(quint16(uchar(audio[j+1]))<<8));
        const double phase=6.283185307179586*hz*i/48000.;re+=sample*std::cos(phase);im+=sample*std::sin(phase);}return re*re+im*im;};
    require(power(12000,440)>100*power(12000,740)&&power(100000,740)>100*power(100000,440)&&
        power(12000,440)>100*power(12000,990)&&power(100000,740)>100*power(100000,990),"actual authorized source tones no excluded audio");
}
void runEmptyCreative(){
    const auto root=qEnvironmentVariable("ANTCUT_EMPTY_CREATIVE_CAPTURE");
    QTemporaryDir tmp(root.isEmpty()?QDir::temp().filePath("empty-creative-XXXXXX"):QDir(root).filePath("empty-creative-XXXXXX"));
    require(tmp.isValid(),"actual fixture root");if(!root.isEmpty())tmp.setAutoRemove(false);
    const auto red=toneClip(tmp,"PRIVACY_RED.mp4","red",440),blue=toneClip(tmp,"PRIVACY_BLUE.mp4","blue",740),
        skip=toneClip(tmp,"skip.mp4","green",990),foreign=toneClip(tmp,"PRIVACY_FOREIGN.mp4","yellow",830);
    QMap<QString,QString> hashes;for(const auto&p:QStringList{red,blue,skip,foreign})hashes[p]=sourceSha(p);
    const auto dbroot=tmp.filePath("store");auto media=std::make_unique<MediaEngine>();auto studio=std::make_unique<Studio>(dbroot,media.get());Store db(dbroot);Loopback ep;
    require(studio->saveConnection({{"id","empty-fixture"},{"name","fixture"},{"kind","api"},{"model","mimo-fixture"},{"endpoint",ep.url()},
        {"vision",true},{"visionModel","mimo-fixture"},{"visionAuto",false}}),studio->error());
    studio->newProject("foreign synthetic");const auto peer=studio->projectId();studio->importBinUrls({QUrl::fromLocalFile(foreign)});
    waitFor([&]{return studio->assets().size()==1&&!studio->busy();},"foreign import");const auto peerDoc=db.get("documents",peer);
    studio->newProject("private current bin");const auto pid=studio->projectId();studio->setActiveConnectionId("empty-fixture");
    studio->importBinUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(skip)});
    waitFor([&]{return studio->assets().size()==3&&!studio->busy();},"actual three imported sources");
    const auto before=db.get("documents",pid);require(before.value("clips").toArray().isEmpty(),"empty timeline");
    QString rid,bid,sid;
    for(auto v:before.value("assets").toArray()){const auto a=v.toObject();const auto name=QFileInfo(a.value("path").toString()).fileName();
        if(name=="PRIVACY_RED.mp4")rid=a.value("id").toString();else if(name=="PRIVACY_BLUE.mp4")bid=a.value("id").toString();else if(name=="skip.mp4")sid=a.value("id").toString();}
    require(!rid.isEmpty()&&!bid.isEmpty()&&!sid.isEmpty(),"actual imported identities");
    const bool opaque=qEnvironmentVariableIntValue("ANTCUT_OPAQUE_WHOLE_ENABLE")==1;
    const QString literal="12345678-1234-4321-8123-123456789abc";
    const QString owner=QString("做一部约3秒小电影，让观众感到轻松亲近，不要用「skip.mp4」素材，不加文字和音乐，保留原声")+
        (opaque?QString("，主题 %1").arg(literal):QString{});
    require(ProviderWholeScope::purpose(owner).constraints.value("emptyCreativeV2")==true,"actual new artifact owner");
    const auto good=QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{
        QJsonObject{{"assetId",rid},{"inMs",250},{"durationMs",1500}},
        QJsonObject{{"assetId",bid},{"inMs",500},{"durationMs",1500}}}}};
    bool malicious=false;int posts=0;QString activeOwner=owner,previousAlias,oldProjectAlias;
    int attack=0;
    ep.received=[&](const Capture&c,QTcpSocket*s){
        ++posts;
        if(!root.isEmpty()){QFile f(tmp.filePath(QString("wire-%1.json").arg(posts)));require(f.open(QIODevice::WriteOnly)&&f.write(c.rawBody)==c.rawBody.size(),"actual raw capture");}
        require(c.context.value("prompt")==activeOwner&&c.context.value("executionMode")=="plan"&&c.images.isEmpty()&&
            (opaque?c.context.value("project").toObject().value("id").toString().startsWith('P'):
            c.context.value("project").toObject().value("id")==pid)&&c.context.value("project").toObject().value("clips").toArray().isEmpty(),
            "only actual current owner and empty project");
        require(!containsPrivate(c.context)&&!c.rawBody.contains(sid.toUtf8())&&!c.rawBody.contains(peer.toUtf8())&&
            !c.context.contains("library")&&!c.context.contains("style")&&!c.context.contains("history"),"private other/effect/style must not egress");
        QSet<QString> ids;const auto observations=c.context.value("analysis").toArray();
        for(auto v:observations){const auto r=v.toObject();ids.insert(r.value("assetId").toString());
            require(!r.value("analysis").toObject().contains("audio")&&!r.value("analysis").toObject().value("segments").toArray().isEmpty(),"visual-only actual observations");}
        const auto project=c.context.value("project").toObject();
        const auto assets=project.value("assets").toArray();
        require(assets.size()==2,"actual exact eligible scope");
        QString ra=rid,ba=bid;
        if(opaque){
            const auto pa=project.value("id").toString();
            require(pa.size()==33&&pa!=oldProjectAlias&&!c.rawBody.contains(pid.toUtf8())&&
                !c.rawBody.contains(rid.toUtf8())&&!c.rawBody.contains(bid.toUtf8()),"actual request local identities absent");
            for(auto it=hashes.begin();it!=hashes.end();++it)require(!c.rawBody.contains(it.value().toUtf8()),"real source digests absent");
            for(auto v:observations){
                const auto row=v.toObject(),data=row.value("analysis").toObject();
                for(auto segment:data.value("segments").toArray()){
                    const auto tone=segment.toObject().value("tone").toString();
                    if(tone=="暖红色")ra=row.value("assetId").toString();
                    if(tone=="蓝色")ba=row.value("assetId").toString();
                }
            }
            require(ra.startsWith('A')&&ba.startsWith('A')&&ra.size()==33&&ba.size()==33&&ra!=ba&&
                ids==QSet<QString>{ra,ba},"distinct actual observed source aliases");
            QSet<QString> assetAliases;
            for(auto v:assets){const auto a=v.toObject();require(a.value("editRef")==a.value("id"),"no stable editRef");assetAliases.insert(a.value("id").toString());}
            require(assetAliases==ids,"assets and analysis structurally same alias");
            oldProjectAlias=pa;
            if(activeOwner==owner)require(c.context.value("prompt").toString().contains(literal),"unrelated user UUID survives");
        }else require(ids==QSet<QString>{rid,bid},"actual exact eligible scope");
        auto command=good;
        if(opaque){
            command["segments"]=QJsonArray{QJsonObject{{"assetId",ra},{"inMs",250},{"durationMs",1500}},
                QJsonObject{{"assetId",ba},{"inMs",500},{"durationMs",1500}}};
            if(attack){QString target=attack==1?rid:attack==2?sid:attack==3?QString("AFOREIGN"):attack==4?previousAlias:ra;
                QJsonObject row{{"assetId",target},{"inMs",attack==5?999999:0},{"durationMs",3000}};
                if(attack==6)row["path"]="malformed";
                command["segments"]=QJsonArray{row};
            }
            previousAlias=ra;
        }else if(malicious)command["segments"]=QJsonArray{QJsonObject{{"assetId",sid},{"inMs",0},{"durationMs",3000}}};
        Loopback::answer(s,{{"reply","候选主画面"},{"commands",QJsonArray{command}}});
    };
    auto submit=[&](const QString &prompt){require(studio->send(prompt),studio->error());
        waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,pid,prompt));},"actual terminal",90000);
        require(ep.error.isEmpty(),ep.error);return jobFor(db,pid,prompt);};
    // Unsupported explicit format or new sound cannot silently become
    // the stage-1 visual-only result. These actual requests enter no
    // provider, preserve the real draft and deny all writes.
    for(const QString&prompt:QStringList{"做一部小电影，分辨率设置1080p","做一部小电影，添加旁白","制作一条9:16视频","做一部1080p小电影","做一部带字幕的小电影"}){
        const auto beforePosts=posts;const auto result=submit(prompt);
        require(result.value("status")=="awaiting_input"&&result.value("reply").toString().contains("暂不支持")&&posts==beforePosts&&
            db.get("documents",pid)==before&&!db.hasRoundEdits(pid,result.value("id").toString()),
            "unsupported explicit format/audio no provider or writes");
    }
    if(opaque){
        for(attack=1;attack<=6;++attack){
            const auto prior=posts;
            activeOwner=QString("做一部约3秒小电影，让观众感到自然亲近%1，不要用「skip.mp4」素材，不加文字和音乐，保留原声").arg(attack);
            const auto bad=submit(activeOwner);
            require(posts==prior+1&&bad.value("status")!="completed"&&db.get("documents",pid)==before&&
                !db.hasRoundEdits(pid,bad.value("id").toString()),"opaque rejected raw, excluded, foreign, stale alias, range and extra; zero write");
        }
        attack=0;activeOwner=owner;
    }else{
    malicious=true;activeOwner="做一部约3秒小电影，让观众感到自然亲近，不要用「skip.mp4」素材，不加文字和音乐，保留原声";
    const auto bad=submit(activeOwner);require(bad.value("status")!="completed"&&!db.hasRoundEdits(pid,bad.value("id").toString())&&
        db.get("documents",pid)==before&&posts==2,"two bounded malicious candidates, zero native writes");
    malicious=false;activeOwner=owner;}const auto done=submit(owner);
    const auto after=db.get("documents",pid),cmd=done.value("commands").toArray().first().toObject();
    const auto step=done.value("id").toString()+"/"+cmd.value("stepId").toString();
    const auto receipt=db.get("wholeStyleWriteReceipts",step);
    require(done.value("status")=="completed"&&done.value("outcomeVerified").toBool()&&posts==(opaque?7:3)&&after.value("clips").toArray().size()==2&&
        after.value("assets")==before.value("assets")&&db.get("documents",peer)==peerDoc&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
        db.applied("delta/"+pid+"/"+step)&&db.applied(step),"actual single native receipt and untouched peers");
    const auto out=tmp.filePath("actual.mp4");studio->exportTo(QUrl::fromLocalFile(out));waitFor([&]{return QFileInfo(out).size()>0&&!media->exporting();},"actual rendered MP4");
    outputCheck(out);
    studio->undoRound();require(db.get("documents",pid).value("clips")==before.value("clips"),"whole native undo");
    studio->redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"whole native redo");
    studio.reset();media.reset();media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(dbroot,media.get());studio->openProject(pid);
    require(db.get("documents",pid).value("clips")==after.value("clips")&&db.get("documents",peer)==peerDoc,"cold exact retained");
    for(auto it=hashes.constBegin();it!=hashes.constEnd();++it)require(sourceSha(it.key())==it.value(),"all source bytes unchanged");
    std::cout<<"PASS actual bounded visual draft, native receipt, excluded candidate rejected, real PCM/RGB output, undo/redo/cold\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(const auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE"})qputenv(k,"0");
    qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");try{runEmptyCreative();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
