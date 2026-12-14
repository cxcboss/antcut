// Bounded low-confidence source text. Unit envelopes are synthetic; actual
// frame/ASR tests below use the real helper and fresh generated media.
#define main prior_chat_main
#include "chat_routing.cpp"
#undef main
#include "typedintent.h"
#include "creativeauthority.h"
#include "scopeevidence.h"
#include "core/visualtextevidence.h"
#include "core/sourceanalysis.h"
#include "media/speechevidence.h"
#include <QPainter>
#include <iostream>

namespace {
QJsonObject frame(qint64 at,QChar exact,QChar coarse,QString text,double confidence=.3){
    return {{"startMs",at},{"endMs",at+500},{"sampleMs",at},
        {"observedFrameSha256",QString(64,exact)},{"observedFrameCoarseSha256",QString(64,coarse)},
        {"ocrCandidates",QJsonArray{QJsonObject{{"text",text},{"confidence",confidence},{"lowConfidence",true}}}}};
}
QJsonArray refs(const QJsonArray &frames,const QJsonArray&speech={}){
    return {QJsonObject{{"assetId","synthetic"},{"sourceRanges",QJsonArray{QJsonObject{{"startMs",0},{"endMs",10000}}}},
        {"analysis",QJsonObject{{"visualTextEvidenceVersion",1},{"segments",frames},{"audio",QJsonObject{{"speech",speech}}}}}}};
}
void unit(){
    int count=0;
    const auto low=frame(1000,'a','a',"BLUE BOX"),second=frame(2000,'b','b',"BLUE BOX");
    auto expect=[&](bool pass,const QString&message){require(pass,message);++count;};
    auto projected=VisualTextEvidence::candidates(refs({low,second}));
    expect(projected.size()==1&&projected.first().toObject()["verified"]==QJsonValue(false)&&
        projected.first().toObject()["lowConfidence"].toBool()&&projected.first().toObject()["distinctFrameCount"]==QJsonValue(2),
        "two independent frames lost uncertain candidate");
    expect(VisualTextEvidence::candidates(refs({low,frame(3000,'a','a',"BLUE BOX")})).isEmpty(),"same physical frame counted twice");
    expect(VisualTextEvidence::candidates(refs({low,frame(3000,'b','a',"BLUE BOX")})).isEmpty(),"held image/encoding noise counted twice");
    expect(VisualTextEvidence::candidates(refs({low,frame(1000,'b','b',"BLUE BOX")})).isEmpty(),"same timestamp counted twice");
    expect(VisualTextEvidence::candidates(refs({low,frame(2000,'b','b',"BLUE BOY")})).isEmpty(),"conflicting singular observations invented text");
    projected=VisualTextEvidence::candidates(refs({low,second,frame(3000,'c','c',"BLUE BOY"),frame(4000,'d','d',"BLUE BOY")}));
    expect(projected.size()==2&&!projected.at(0).toObject()["verified"].toBool()&&!projected.at(1).toObject()["verified"].toBool(),
        "conflicting groups promoted or discarded");
    expect(VisualTextEvidence::candidates(refs({low,frame(12000,'b','b',"BLUE BOX")})).isEmpty(),"foreign source window counted");
    expect(VisualTextEvidence::candidates(refs({low,frame(2000,'z','b',"BLUE BOX")})).isEmpty(),"fake digest counted");
    expect(VisualTextEvidence::candidates(refs({low,frame(2000,'b','b',"BLUE BOX",.9)})).isEmpty(),"verified candidate disguised as low");
    expect(VisualTextEvidence::candidates(refs({low,frame(2000,'b','b',"BLUE BOX",.05)})).isEmpty(),"garbage confidence counted");
    const QJsonArray spoken{QJsonObject{{"text","A BLUE BOX is here"},{"uncertain",false},{"startMs",1000},{"endMs",4000}}};
    projected=VisualTextEvidence::candidates(refs({low,second},spoken));
    expect(projected.size()==1&&projected.at(0).toObject()["asrAgreement"]=="matching_local_transcript_not_visual_confirmation"&&
        !projected.at(0).toObject()["verified"].toBool(),"local spoken agreement incorrectly certifies visible text");
    expect(VisualTextEvidence::candidates(refs({low},spoken)).isEmpty(),"speech substituted for missing independent frame");
    const QJsonArray assets{QJsonObject{{"id","synthetic"}}};
    auto answer=VisualTextEvidence::guardedAnswer(refs({low,second},spoken),assets,true);
    expect(answer["needsInput"].toBool()&&answer["reply"].toString().contains("未核实")&&
        answer["reply"].toString().contains("原声证据（不确认画面文字）"),"host certainty or mixed evidence confusion");
    answer=VisualTextEvidence::guardedAnswer(refs({low},spoken),assets,false);
    expect(answer["needsInput"].toBool()&&!answer["reply"].toString().contains("BLUE BOX"),"single low frame asserted text");
    auto high=low;high.remove("ocrCandidates");high["ocr"]=QJsonArray{"BLUE BOX"};
    answer=VisualTextEvidence::guardedAnswer(refs({high}),assets,false);
    expect(!answer["needsInput"].toBool()&&answer["reply"].toString().contains("BLUE BOX")&&
        answer["reply"].toString().contains("抽帧识别"),"actual high OCR must be grounded in local text");
    auto multis=refs({high});auto other=refs({second}).first().toObject();other["assetId"]="different";multis.append(other);
    answer=VisualTextEvidence::guardedAnswer(multis,QJsonArray{assets.first(),QJsonObject{{"id","different"}}},false);
    expect(answer["needsInput"].toBool()&&answer["reply"].toString().contains("素材 A1")&&
        answer["reply"].toString().contains("请确认具体素材"),"unrelated high text treated as target proof");
    const auto source=refs({low,second},spoken);
    auto request=QJsonObject{{"prompt","屏幕上那行字写的啥？"},{"creativeStudyOnly",true},{"creativeAuthority",true},{"sourceStudy",true},{"analysis",source}};
    auto payload=CreativeAuthority::providerRequest(request);
    const auto body=QJsonDocument(payload).toJson(QJsonDocument::Compact);
    expect(payload["visualTextCandidates"].toArray().size()==1&&payload["visualTextStudy"].toBool()&&
        !body.contains("observedFrameSha256")&&!body.contains("ocrCandidates")&&!body.contains("observedFrameCoarseSha256"),
        "visual candidate projection disclosed raw frame or failed projection");
    for(const auto &prompt:QStringList{"前几秒他说的那句是啥？","帮我剪成一条短片","时间线第1行字幕写的啥？",
        "把画面文字替换成「BLUE BOX」，再告诉我","你之前说的是什么？"}){
        request["prompt"]=prompt;
        payload=CreativeAuthority::providerRequest(request);
        expect(!payload.contains("visualTextStudy")&&!payload.contains("visualTextCandidates")&&
            !QJsonDocument(payload).toJson(QJsonDocument::Compact).contains("ocrCandidates"),
            "unrequested visual-candidate payload");
    }
    expect(TypedIntent::readNeedsVisualText("没看清那行字，能告诉我写了啥？")&&
        TypedIntent::readNeedsVisualText("屏幕上那行字写的啥？")&&
        TypedIntent::readNeedsVisualText("画面上写了什么，原声也念了这些字吗？"),"actual visual text request lost");
    expect(!TypedIntent::readNeedsVisualText("画面中招牌是什么颜色？")&&
        !TypedIntent::readNeedsVisualText("视频画面上的文字字体是什么？"),"semantic visual property misrouted to text transcription");
    for(const auto &prompt:QStringList{"屏幕上那几个字是什么？","画面里这些字是啥？","这一帧那些字符读起来是什么？",
        "镜头里那两个字是什么？","屏幕上有哪几个字？","最后一帧那串字符是什么？","这段画面那串数字到底是多少？",
        "那几个字我没看清，能告诉我是什么吗？"}){
        expect(TypedIntent::readOnlyRequest(prompt)&&TypedIntent::readNeedsContent(prompt)&&TypedIntent::readNeedsVisualText(prompt),
            "natural text inquiry missing: "+prompt);
    }
    for(const auto &prompt:QStringList{"屏幕上有几个字？","屏幕上那几个字是什么颜色？","画面里那两字字号多大？",
        "请把画面里那几个字改成「BLUE BOX」","时间线第二行字幕那几个字是什么？","你刚才说的那几个字是什么？",
        "屏幕上那几个字是什么，接着把第二段静音","请解释「屏幕上那几个字是什么？」这个句子的用法"}){
        expect(!TypedIntent::readNeedsVisualText(prompt),"nonliteral, edit or conversation misrouted: "+prompt);
    }
    expect(!TypedIntent::readOnlyRequest("请把画面里那几个字改成「BLUE BOX」")&&
        !TypedIntent::readOnlyRequest("先把画面里那几个字改成「BLUE BOX」，接着告诉我目前片长"),
        "direct literal text alteration misclassified as observation");
    std::cerr<<"VISUAL_TEXT_UNIT "<<count<<"\n";
}
bool finished(const QJsonObject&job){
    return QStringList{"completed","awaiting_input","failed","cancelled","paused"}.contains(job["status"].toString());
}
void spinVisual(const std::function<bool()>&ready){
    QElapsedTimer timer;timer.start();
    while(!ready()){
        require(timer.elapsed()<110000,"actual visual text inquiry timed out");
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);
    }
}
QString makeVisualFixture(const QTemporaryDir&scratch,const QString&wav,int mode){
    const bool changing=mode!=0,conflicting=mode==2;
    const int count=conflicting?4:2;
    const QStringList colors{"#224477","#663333","#226633","#663366"};
    QStringList pngs;
    for(int i=0;i<count;++i){
        const auto file=scratch.filePath(QString("card_%1_%2.png").arg(mode).arg(i));
        QImage card(480,270,QImage::Format_RGB32);
        card.fill(changing?QColor(colors[i]):QColor(colors[0]));
        QPainter p(&card);p.setRenderHint(QPainter::TextAntialiasing);p.setPen(Qt::white);
        p.setFont(QFont("Sans Serif",48,QFont::Bold));
        p.drawText(card.rect(),Qt::AlignCenter,conflicting&&i%2?"BLUE BOY":"BLUE BOX");p.end();
        require(card.save(file),"fresh synthetic card save failed");pngs.append(file);
    }
    const auto target=scratch.filePath(conflicting?"conflicting-frames.mp4":changing?"different-frames.mp4":"held-frame.mp4");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-y"};QStringList chains;QString inputs;
    for(int i=0;i<count;++i){
        args<<QStringList{"-loop","1","-framerate","25","-i",pngs[i]};
        chains.append(QString("[%1:v]trim=duration=%2,setpts=PTS-STARTPTS[v%1]").arg(i).arg(conflicting?1.75:3.5));
        inputs+=QString("[v%1]").arg(i);
    }
    chains.append(inputs+QString("concat=n=%1:v=1:a=0[v]").arg(count));
    args<<QStringList{"-i",wav,"-filter_complex",chains.join(";"),"-map","[v]","-map",QString("%1:a:0").arg(count),
        "-t","7","-threads","1","-c:v",encoder,"-c:a","aac","-pix_fmt","yuv420p",target};
    require(QProcess::execute("ffmpeg",args)==0,"fresh synthetic video render failed");
    const auto capture=qEnvironmentVariable("ANTCUT_VISUAL_QUERY_CAPTURE_DIR");
    if(!capture.isEmpty()){
        QDir().mkpath(capture);const auto dest=QDir(capture).filePath(QFileInfo(target).fileName());
        QFile::remove(dest);require(QFile::copy(target,dest),"capture synthetic video failed");
    }
    return target;
}
void actualVisual(bool requireLow){
    const auto wav=qEnvironmentVariable("ANTCUT_VISUAL_QUERY_SYNTHETIC_WAV");
    require(QFileInfo(wav).isFile(),"fresh generated synthetic WAV required");
    QTemporaryDir scratch;require(scratch.isValid(),"temporary fixture root unavailable");
    const auto phases=QCoreApplication::arguments().contains("--conflict-only")?QList<int>{2}:QList<int>{1,0,2};
    for(int mode:phases){
        const bool changing=mode!=0,conflicting=mode==2;
        const auto key=conflicting?QStringLiteral("conflicting"):changing?QStringLiteral("varying"):QStringLiteral("held");
        const auto video=makeVisualFixture(scratch,wav,mode);
        const auto root=scratch.filePath(key+"-studio");
        MediaEngine engine;Studio studio(root,&engine);Store db(root);Endpoint ep;
        require(studio.saveConnection({{"id","visual-loopback"},{"name","synthetic text inquiry"},{"kind","api"},
            {"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),studio.error());
        studio.newProject("synthetic visual candidate");
        studio.importUrls({QUrl::fromLocalFile(video)});spinVisual([&]{return studio.timelineClips().size()==1;});
        const auto pid=studio.projectId();studio.setActiveConnectionId("visual-loopback");
        const auto before=db.get("documents",pid);
        const auto send=[&](const QString&prompt){
            QSet<QString> old;for(auto row:db.list("jobs"))old.insert(row.toObject()["id"].toString());
            require(studio.send(prompt),studio.error());QString id;
            spinVisual([&]{for(auto row:db.list("jobs")){const auto j=row.toObject();if(j["projectId"]==pid&&
                j["prompt"]==prompt&&!old.contains(j["id"].toString()))id=j["id"].toString();}return !id.isEmpty();});
            spinVisual([&]{return ep.pending||finished(db.get("jobs",id));});
            require(ep.pending,"actual visual content did not arrive at loopback: "+db.get("jobs",id)["error"].toString());
            return id;
        };
        const auto complete=[&](const QString&id,const QString&answer,const QString&expected){
            ep.answer(5,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply",answer},{"commands",QJsonArray{}},
                {"readOnlyDisposition","answer"}}).toJson(QJsonDocument::Compact)));
            spinVisual([&]{return finished(db.get("jobs",id));});
            const auto job=db.get("jobs",id);
            require(job["status"]==expected,QStringLiteral("actual terminal expected ")+expected+" got "+job["status"].toString()+" "+job["error"].toString());
            require(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"visual inquiry changed draft");
            int answers=0;for(auto row:db.list("chat/"+pid)){const auto msg=row.toObject();answers+=msg["role"]=="assistant"&&msg["jobId"]==id;}
            require(answers==1&&job["outputPath"].toString().isEmpty(),"visual inquiry duplicated terminal or exported");
            return job["reply"].toString();
        };
        const auto id=send("画面上写了什么，原声也念了这些字吗？");
        require(ep.lastPlan["creativeStudyOnly"].toBool()&&ep.lastPlan["visualTextStudy"].toBool(),"actual visual-text scope unavailable");
        const auto projected=ep.lastPlan["visualTextCandidates"].toArray();
        const auto payload=QJsonDocument(ep.lastPlan).toJson(QJsonDocument::Compact);
        require(!payload.contains("observedFrameSha256")&&!payload.contains("observedFrameCoarseSha256")&&!payload.contains("ocrCandidates"),
            "raw private visual identities leaked");
        const auto job=db.get("jobs",id);
        const auto records=job["analysis"].toArray();require(records.size()==1,"visual query read unexpected source");
        const auto data=db.get(SourceAnalysis::dataSpace,records.first().toObject()["ref"].toString());
        require(VisualTextEvidence::current(data),"actual OCR protocol record missing");
        const auto audio=data["audio"].toObject();
        require(audio["status"]=="transcribed"&&SpeechEvidence::current(audio),"actual speech observation absent");
        bool high=false,matchingLow=false,conflictingHigh=false,conflictingLow=false;QSet<QString> exact,coarse;QSet<qint64> times;
        for(auto row:data["segments"].toArray()){
            const auto f=row.toObject();
            std::cerr<<"REAL_OCR sample="<<f["sampleMs"].toInteger()<<" high="<<QJsonDocument(f["ocr"].toArray()).toJson(QJsonDocument::Compact).toStdString()<<
                " low="<<QJsonDocument(f["ocrCandidates"].toArray()).toJson(QJsonDocument::Compact).toStdString()<<"\n";
            for(auto o:f["ocr"].toArray()){
                high|=VisualTextEvidence::normalized(o.toString())=="blue box";
                conflictingHigh|=VisualTextEvidence::normalized(o.toString())=="blue boy";
            }
            for(auto o:f["ocrCandidates"].toArray())if(VisualTextEvidence::normalized(o.toObject()["text"].toString())=="blue box"){
                exact.insert(f["observedFrameSha256"].toString());coarse.insert(f["observedFrameCoarseSha256"].toString());times.insert(f["sampleMs"].toInteger());
            }
        }
        for(auto row:projected){
            const auto candidate=row.toObject();require(candidate["lowConfidence"].toBool()&&!candidate["verified"].toBool(),"candidate presented as verified");
            conflictingLow|=VisualTextEvidence::normalized(candidate["text"].toString())=="blue boy";
            if(VisualTextEvidence::normalized(candidate["text"].toString())=="blue box"){
                matchingLow=true;require(candidate["distinctFrameCount"].toInt()>=2&&exact.size()>=2&&coarse.size()>=2&&times.size()>=2,"candidate lacks actual independent frames");
            }
        }
        if(!changing)require(projected.isEmpty(),"held image falsely promoted to a repeated visual candidate");
        if(changing){
            require(high||matchingLow,"actual OCR failed to observe known synthetic text");
            if(requireLow)require(matchingLow,"strict low confidence route not observed");
            if(conflicting){
                require(conflictingHigh||conflictingLow,"actual OCR failed to observe differing second text");
                if(requireLow)require(conflictingLow,"strict conflicting low candidate not observed");
            }
        }
        const bool guarded=!projected.isEmpty()||!high||conflictingHigh;
        const auto reply=complete(id,"确定画面文字是虚构的 EXAMPLE CERTAINTY，已核实。",
            guarded?"awaiting_input":"completed");
        require(!reply.contains("EXAMPLE CERTAINTY")&&!reply.contains("已核实")&&
            (reply.contains("未核实")||reply.contains("未能可靠识别")||reply.contains("原片")),"model certainty escaped trusted host");
        if(!guarded)require(reply.contains("BLUE BOX")&&reply.contains("抽帧识别"),"actual high OCR answer lost");
        if(guarded){
            require(reply.contains("原声证据（不确认画面文字）"),"mixed original sound not kept separate");
            if(matchingLow)require(reply.contains("BLUE BOX"),"actual low candidate not preserved");
            if(conflictingLow||conflictingHigh)require(reply.contains("BLUE BOY"),"conflicting actual candidate not preserved");
        }
        std::cerr<<"REAL_VISUAL "<<key.toStdString()<<" high="<<high<<" low="<<matchingLow<<" candidates="<<projected.size()<<" reply="<<reply.toStdString()<<"\n";
        const auto capture=qEnvironmentVariable("ANTCUT_VISUAL_QUERY_CAPTURE_DIR");
        if(!capture.isEmpty()){
            QFile out(QDir(capture).filePath(key+"-evidence.json"));
            require(out.open(QIODevice::WriteOnly),"capture unavailable");
            out.write(QJsonDocument(QJsonObject{{"payload",ep.lastPlan},{"sourceEvidence",data},{"reply",reply}}).toJson(QJsonDocument::Indented));
        }
        const auto audioId=send("前几秒他说的那句是啥？");
        const auto audioPayload=QJsonDocument(ep.lastPlan).toJson(QJsonDocument::Compact);
        require(!ep.lastPlan.contains("visualTextStudy")&&!ep.lastPlan.contains("visualTextCandidates")&&
            !audioPayload.contains("ocrCandidates")&&!audioPayload.contains("observedFrameSha256"),"ordinary audio request leaked cached OCR evidence");
        complete(audioId,"本机转录请核对原声。","completed");
        std::cerr<<"REAL_VISUAL_NARROW_CACHE audio-only projection excluded OCR candidate fields\n";
    }
}

}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{unit();if(app.arguments().contains("--actual"))actualVisual(app.arguments().contains("--require-low"));return 0;}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
