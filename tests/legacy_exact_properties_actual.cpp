// Independent native default-OFF property edits, not held-out model answers.
#define main old_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacyscoped.h"
#include <QCryptographicHash>

namespace {
QJsonObject propTurn(Studio&s,Store&db,const QString&pid,const QString&prompt){
    require(s.send(prompt),s.error());waitFor([&]{return terminal(jobFor(db,pid,prompt));},"actual property terminal: "+prompt);
    return jobFor(db,pid,prompt);
}
void proof(Store&db,const QJsonObject&j,const QJsonObject&before,const QJsonObject&after,const QJsonObject&cmd){
    const auto pid=before.value("id").toString(),id=j.value("id").toString();const auto steps=j.value("scopeBoundSteps").toArray();
    require(j.value("status")=="completed"&&steps.size()==1&&j.value("outcomeVerified").toBool()&&!j.contains("typedIntentKey")&&
        steps.first().toObject().value("command")==cmd&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,
        "actual independent exact property native terminal");
    const auto st=steps.first().toObject();const auto sid=st.value("stepId").toString();const auto receipt=db.get("scopedWriteReceipts",id+"/"+sid);
    require(receipt.value("version")==2&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&
        receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&receipt.value("exactResultHash")==LegacyScoped::resultHash(before,after,cmd)&&
        db.applied("delta/"+pid+"/"+id+"/"+sid)&&db.hasRoundEdits(pid,id),"exact native property receipt");
}
void zero(Store&db,const QJsonObject&before,const QJsonObject&j){
    const auto pid=before.value("id").toString();
    require(j.value("status")!="completed"&&!db.hasRoundEdits(pid,j.value("id").toString())&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"no property authority, no write");
}
QByteArray decode(const QString&path,const QStringList&args){
    QProcess p;QStringList a{"-nostdin","-v","error","-i",path};a.append(args);p.start("ffmpeg",a);
    require(p.waitForFinished(30000)&&p.exitCode()==0,"actual decode");return p.readAllStandardOutput();
}
double pixelDelta(const QImage&a,const QImage&b){
    require(!a.isNull()&&a.size()==b.size(),"actual pixels comparable");double v=0;
    for(int y=0;y<a.height();++y)for(int x=0;x<a.width();++x){const auto l=a.pixelColor(x,y),r=b.pixelColor(x,y);
        v+=(std::abs(l.red()-r.red())+std::abs(l.green()-r.green())+std::abs(l.blue()-r.blue()))/3.;}
    return v/(a.width()*a.height());
}
double rms(const QByteArray&pcm,int sampleFrom,int count){
    require(pcm.size()>=2*(sampleFrom+count),"actual complete decoded audio samples");double e=0;
    for(int i=sampleFrom;i<sampleFrom+count;++i){const unsigned n=uchar(pcm[2*i])|(unsigned(uchar(pcm[2*i+1]))<<8);
        const double x=(n>=32768?double(n)-65536.:double(n))/32768.;e+=x*x;}
    return std::sqrt(e/count);
}
void runProperties(){
    using O=LegacyGrammar::Operation;
    const auto f=LegacyGrammar::parse("给第二段视频画面加0.25秒淡入和450毫秒淡出，原声不变");
    require(f.valid&&f.operation==O::VisualFade&&f.fadeIn==250&&f.fadeOut==450,"complete two-edge visual property AST");
    const auto one=LegacyGrammar::parse("第一段视频淡出0.3秒，淡入保持不变");
    require(one.valid&&one.fadeOut==300&&one.fadeIn<0,"one edge only");
    const auto c=LegacyGrammar::parse("把第二条字幕改成「新 规格，23 元」");
    require(c.valid&&c.operation==O::CaptionText&&c.captionText=="新 规格，23 元","exact literal including spaces/punctuation");
    for(auto p:QStringList{"第一段视频音频淡入0.2秒","第一段视频转场淡入0.2秒","第一段视频淡入0.3秒和淡入0.4秒",
        "把第一条音频改为「新字」","把第一条字幕改成「新字」，再删除第一段","把第一条字幕改成新字",
        "如果确认，把第一条字幕改成「新字」","第一段视频淡入0.3秒吗"})
        require(!LegacyGrammar::propertyParse(p).valid,"unsupported/ambiguous property grammar rejected: "+p);
    QTemporaryDir tmp;require(tmp.isValid(),"synthetic property workspace");
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    const auto red=tmp.filePath("synthetic-red.mp4"),blue=tmp.filePath("synthetic-blue.mp4");
    for(int i=0;i<2;++i)require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        QString("color=%1:s=160x90:r=25:d=3").arg(i?"blue":"red"),"-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(i?730:410),
        "-c:v",encoder,"-pix_fmt","yuv420p","-threads","1","-c:a","aac","-t","3",i?blue:red})==0,"synthetic actual video/tone");
    auto hash=[](const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"actual source bytes");return QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256);};
    const auto rh=hash(red),bh=hash(blue);const auto root=tmp.filePath("db");QString pid,first,second,manual,automatic;
    const auto exportPath=[&](Studio&s,MediaEngine&m,const QString&name){
        const auto path=tmp.filePath(name);s.exportTo(QUrl::fromLocalFile(path));
        waitFor([&]{return QFileInfo(path).size()>0&&!m.exporting();},"actual property render");return path;
    };
    QJsonObject finalDoc;
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.newProject("Synthetic properties");pid=s.projectId();
        s.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
        waitFor([&]{return s.timelineClips().size()==2&&!s.busy();},"actual media import");
        auto d=db.get("documents",pid);first=d.value("clips").toArray().at(0).toObject().value("id").toString();
        second=d.value("clips").toArray().at(1).toObject().value("id").toString();
        s.perform("subtitle",{{"text","PRIVACY_OLD_CAPTION"},{"startMs",1000},{"durationMs",800}});
        s.perform("subtitle",{{"text","甲"},{"startMs",3500}});
        d=db.get("documents",pid);for(auto v:d.value("clips").toArray()){
            const auto row=v.toObject();if(row.value("text")=="PRIVACY_OLD_CAPTION")manual=row.value("id").toString();
            if(row.value("text")=="甲")automatic=row.value("id").toString();}
        require(!manual.isEmpty()&&!automatic.isEmpty(),"native caption creation");
        // Synthetic prior-version property shape: visual fade with absent
        // explicit audioFade keys. Real media and native old effective mix.
        auto clips=d.value("clips").toArray();auto row=clips.at(0).toObject();row["fadeInMs"]=100;row["fadeOutMs"]=150;
        row.remove("audioFadeInMs");row.remove("audioFadeOutMs");clips.replace(0,row);d["clips"]=clips;db.saveDocument(d);
    }
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();s.setActiveConnectionId("local");
        const auto baseline=db.get("documents",pid);
        // Golden marker semantics from the genuine native-created subtitle,
        // plus old saved legal/malformed marker variants. Property parity
        // independently rejects any fabricated peer or timing change.
        for(auto marker:QList<QJsonValue>{QJsonValue(QJsonValue::Undefined),QJsonValue::Null,0,1200,800.5,QString("800"),false}){
            auto b=baseline;auto rows=b.value("clips").toArray();for(qsizetype i=0;i<rows.size();++i){
                auto r=rows.at(i).toObject();if(r.value("id")!=manual)continue;
                if(marker.isUndefined())r.remove("autoReadingMs");else r["autoReadingMs"]=marker;rows.replace(i,r);}
            b["clips"]=rows;const auto p=LegacyScoped::compile(b,"把第一条字幕改为「独立文字」");
            require(!p.isEmpty(),"complete manual caption proof");const auto cmd=p.value("command").toObject();auto a=b;
            Edit::apply(a,"subtitle",cmd);
            require(LegacyScoped::resultHash(b,a,cmd).size()==64&&ScopeEvidence::referenceRow(a,manual).value("durationMs")==800&&
                ScopeEvidence::referenceRow(a,manual).value("autoReadingMs")==marker,"old marker native exact parity");
            auto changed=a;auto c=changed.value("clips").toArray();auto peer=c.at(0).toObject();peer["volume"]=.11;c.replace(0,peer);changed["clips"]=c;
            require(LegacyScoped::resultHash(b,changed,cmd).isEmpty(),"forged peer delta rejected");
        }
        const auto original=exportPath(s,media,"before.mp4");
        auto j=propTurn(s,db,pid,"给第一段视频画面加0.45秒淡入和0.35秒淡出，原声不变");
        auto faded=db.get("documents",pid);
        proof(db,j,baseline,faded,{{"type","setFade"},{"clipId",first},{"fadeInMs",450},{"fadeOutMs",350}});
        const auto r=ScopeEvidence::referenceRow(faded,first);
        require(r.value("audioFadeInMs")==100&&r.value("audioFadeOutMs")==150&&
            ScopeEvidence::referenceRow(faded,second)==ScopeEvidence::referenceRow(baseline,second),"legacy effective audio preservation and exact peer");
        const auto afterFade=exportPath(s,media,"fade.mp4");
        auto frame=[&](const QString&path,QString t){return QImage::fromData(decode(path,{"-ss",t,"-frames:v","1","-f","image2pipe","-vcodec","png","-threads","1","-"}));};
        const auto pcmBefore=decode(original,{"-vn","-ac","1","-ar","16000","-f","s16le","-"}),
            pcmAfter=decode(afterFade,{"-vn","-ac","1","-ar","16000","-f","s16le","-"});
        require(pixelDelta(frame(original,"0.20"),frame(afterFade,"0.20"))>8.0,"real visible changed visual fade");
        require(pixelDelta(frame(original,"0.75"),frame(afterFade,"0.75"))<1.5,"untargeted nonfade picture retained");
        for(int x:{1280,3200,16000,44800,64000}){
            const auto a=rms(pcmBefore,x,640),b=rms(pcmAfter,x,640);
            require(a>.002&&std::abs(a-b)<.0015,"real original audio envelope preserved");
        }
        s.undo();require(db.get("documents",pid).value("clips")==baseline.value("clips"),"actual fade undo");
        s.redo();require(db.get("documents",pid).value("clips")==faded.value("clips"),"actual fade redo");
        const auto beforeOne=db.get("documents",pid);
        j=propTurn(s,db,pid,"第一段视频淡出0.2秒，淡入不变");
        auto afterOne=db.get("documents",pid);proof(db,j,beforeOne,afterOne,{{"type","setFade"},{"clipId",first},{"fadeOutMs",200}});
        require(ScopeEvidence::referenceRow(afterOne,first).value("fadeInMs")==450,"one edge retained");
        // Remote candidate must use the exact one current caption ID. The
        // actual old text is unnecessary, even for the target itself.
        Loopback ep;require(s.saveConnection({{"id","property-api"},{"name","synthetic"},{"kind","api"},{"model","mimo-fixture"},
            {"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),s.error());s.setActiveConnectionId("property-api");
        const QString owner="把第一条字幕改成「新 规格，23 元」，只改文字，其他不动";
        ep.received=[&](const Capture&cap,QTcpSocket*sock){
            const auto p=cap.context.value("project").toObject();const auto rows=p.value("clips").toArray();
            require(cap.context.value("prompt")==owner&&cap.images.isEmpty()&&rows.size()==1&&rows.first().toObject().value("id")==manual&&
                p.value("assets").toArray().isEmpty()&&!cap.rawBody.contains("PRIVACY_OLD_CAPTION")&&!cap.rawBody.contains(second.toUtf8())&&
                !containsPrivate(cap.context),"actual minimal private caption projection");
            const auto alias=rows.first().toObject().value("editRef").toString(manual);
            Loopback::answer(sock,{{"reply","candidate"},{"commands",QJsonArray{QJsonObject{{"type","subtitle"},{"clipId",alias},{"text","新 规格，23 元"}}}}});
        };
        j=propTurn(s,db,pid,owner);auto afterCaption=db.get("documents",pid);
        proof(db,j,afterOne,afterCaption,{{"type","subtitle"},{"clipId",manual},{"text","新 规格，23 元"}});
        require(ep.posts.size()==1&&ep.error.isEmpty()&&ScopeEvidence::referenceRow(afterCaption,manual).value("durationMs")==800,"actual manual text-only and one POST");
        // A helper may target a wrong existing caption or send an
        // unauthorized timing field. No raw response can bypass exact
        // candidate equality; wrong literal/field/target must fail closed.
        const QString wrongOwner="把第一条字幕改为「本次目标」";
        ep.received=[&](const Capture&,QTcpSocket*sock){Loopback::answer(sock,{{"reply","wrong"},
            {"commands",QJsonArray{QJsonObject{{"type","subtitle"},{"clipId",manual},{"text","本次目标"},{"durationMs",1700}}}}});};
        auto badRemote=propTurn(s,db,pid,wrongOwner);zero(db,afterCaption,badRemote);
        require(ep.posts.size()==2,"wrong timing candidate does not enter broad repair");
        const auto captionOutput=exportPath(s,media,"caption.mp4");
        const auto preCaption=frame(afterFade,"1.3"),postCaption=frame(captionOutput,"1.3");
        require(pixelDelta(preCaption,postCaption)>.5,"real caption glyph change");
        s.setActiveConnectionId("local");
        const auto beforeAuto=db.get("documents",pid);const QString newText="阅读时间需要变长，七个字";
        j=propTurn(s,db,pid,"把第二条字幕改为「"+newText+"」");auto afterAuto=db.get("documents",pid);
        proof(db,j,beforeAuto,afterAuto,{{"type","subtitle"},{"clipId",automatic},{"text",newText}});
        require(ScopeEvidence::referenceRow(afterAuto,automatic).value("durationMs")==LegacyScoped::captionReadingDuration(newText)&&
            ScopeEvidence::referenceRow(afterAuto,automatic).value("autoReadingMs")==LegacyScoped::captionReadingDuration(newText),"actual legitimate automatic reading duration");
        for(auto p:QStringList{"第一段视频淡入5秒","第一段视频淡入0.4秒，淡入不变","把第二条字幕改为「短」，字幕时长不变",
            "把第一条字幕改成「不应保存」，字幕文字不变","把第三条字幕改为「不存在」","把第一条字幕改为「拒绝」，然后删除第一段"}){
            const auto b=db.get("documents",pid);zero(db,b,propTurn(s,db,pid,p));
        }
        finalDoc=db.get("documents",pid);
    }
    {
        MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
        require(db.get("documents",pid).value("clips")==finalDoc.value("clips"),"actual cold exact property document");
        s.undo();s.redo();require(db.get("documents",pid).value("clips")==finalDoc.value("clips"),"cold undo redo exact");
    }
    require(hash(red)==rh&&hash(blue)==bh,"original source bytes unchanged");
    std::cout<<"LEGACY_EXACT_PROPERTIES_ACTUAL native fade/caption receipts and decoded media passed\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(flag,"0");
    try{runProperties();return 0;}catch(const std::exception&e){std::cerr<<"legacy_exact_properties_actual: "<<e.what()<<std::endl;return 1;}
}
