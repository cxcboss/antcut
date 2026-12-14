// Scope and observation-selection tests. The actual gate uses real synthetic
// media, real local ASR/OCR, actual Studio::send and a single HTTP loopback
// provider. The provider copies actual observed rows; never invent evidence.
#define main prior_chat_main
#include "chat_routing.cpp"
#undef main
#include "core/readevidence.h"
#include "typedintent.h"
#include "creativeauthority.h"
#include "core/store.h"
#include "core/analysisinput.h"
#include <QPainter>
#include <iostream>

namespace {
QString json(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
bool terminal(const QJsonObject&j){return QStringList{"completed","awaiting_input","failed","cancelled","paused"}.contains(j["status"].toString());}
void spin(const std::function<bool()>&ready,int ms=160000,std::source_location caller=std::source_location::current()){
    QElapsedTimer timer;timer.start();while(!ready()){
        require(timer.elapsed()<ms,QString("timed out at line %1").arg(caller.line()));
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(5);}
}
QJsonObject choose(const QJsonObject&r){
    QJsonObject s;for(auto k:{"id","modality","startMs","endMs","literal"})s[k]=r[k];return s;
}
QJsonObject row(QString id,QString modality,QString asset,QString literal,qint64 start,qint64 end,bool uncertain=false){
    return {{"id",id},{"modality",modality},{"assetId",asset},{"source",asset},{"literal",literal},
        {"startMs",start},{"endMs",end},{"uncertain",uncertain}};
}
QJsonObject response(const QJsonArray&selections){
    return {{"reply","provider prose must not be trusted as source observation"}, {"commands",QJsonArray{}},
        {"readOnlyDisposition","answer"},{"readEvidenceSelections",selections}};
}
QJsonObject simpleDoc(){
    QJsonArray assets,clips;
    for(int i=1;i<=3;i++){
        const auto id=QString("a%1").arg(i);
        assets.append(QJsonObject{{"id",id},{"name",QString("card-%1.mp4").arg(i)},{"kind","video"},{"durationMs",8000},{"hasAudio",true}});
        if(i<=2)clips.append(QJsonObject{{"id",QString("v%1").arg(i)},{"track","video"},{"assetId",id},{"startMs",(i-1)*6000},
            {"durationMs",6000},{"sourceDurationMs",6000},{"inMs",1000}});
    }
    clips.append(QJsonObject{{"id","t1"},{"track","subtitle"},{"text","editor label"},{"startMs",0},{"durationMs",4000}});
    return {{"id","isolated"},{"revision",1},{"assets",assets},{"clips",clips}};
}
void unit(){
    int n=0;auto expect=[&](bool ok,const QString&why){require(ok,why);++n;};
    for(const auto&p:QStringList{"只听第一个视频原声的内容，先不看字幕。","原视频里讲话的原话是什么？","现有字幕不算，第一段实际台词说了什么？",
        "这段音频的原话是什么？","不看现有字幕，真实口播内容是什么？"}){
        auto m=ReadEvidence::modes(p);expect(m["speech"].toBool()&&!m["visual"].toBool(),"speech modality "+p);
    }
    for(const auto&p:QStringList{"画面上的字卡写了什么？","第一个视频画面中那几个字是什么？"}){
        auto m=ReadEvidence::modes(p);expect(m["visual"].toBool()&&!m["speech"].toBool(),"visual modality "+p);
    }
    auto m=ReadEvidence::modes("第一个视频画面写着什么，原声说了什么，两者一致吗？");
    expect(m["speech"].toBool()&&m["visual"].toBool()&&m["compare"].toBool(),"dual modality lost");
    m=ReadEvidence::modes("第一个视频现有字幕内容和原声说的话一致吗？");
    expect(m["speech"].toBool()&&!m["visual"].toBool()&&m["captionCompare"].toBool(),"caption versus actual speech");
    for(const auto&p:QStringList{"现有第一行字幕是什么？","当前工程多少秒？","如何转录原声？","画面文字是什么颜色？","以后我打算听写原话，目前第一段时长多少？","你刚才说了什么？"}){
        expect(ReadEvidence::modes(p).isEmpty(),"metadata/howto mislabeled "+p);
    }
    const auto doc=simpleDoc();
    auto s=ReadEvidence::scope("第一段画面写了什么？",doc,{},0);
    expect(s.value("reason").isUndefined()&&s["ranges"].toObject().size()==1&&s["ranges"].toObject().contains("a1"),"ordinal exact scope "+json(s));
    s=ReadEvidence::scope("画面写了什么？",doc,{},0);
    expect(s["ranges"].toObject().size()==2&&!s["ranges"].toObject().contains("a3"),"unplaced source implicitly scanned");
    s=ReadEvidence::scope("素材库中的某个视频画面写了什么？",doc,{},0);
    expect(!s["reason"].toString().isEmpty()&&s["ranges"].toObject().isEmpty(),"ambiguous library request scanned entire bin");
    s=ReadEvidence::scope("所有原片的画面分别写了什么？",doc,{},0);
    expect(s["ranges"].toObject().size()==3,"explicit all originals lost: "+json(s));
    s=ReadEvidence::scope("不要查看全部素材库，只核对第一段画面写了什么？",doc,{},0);
    expect(s["ranges"].toObject().size()==1&&s["ranges"].toObject().contains("a1"),"negated library expanded permission");
    s=ReadEvidence::scope("素材库里 card-3.mp4 画面写了什么？",doc,{},0);
    expect(s["ranges"].toObject().size()==1&&s["ranges"].toObject().contains("a3"),"exact named original scope");
    s=ReadEvidence::scope("这段视频画面写了什么？",doc,QJsonArray{"v2"},0);
    expect(s["ranges"].toObject().size()==1&&s["ranges"].toObject().contains("a2"),"current selected actual source lost");
    s=ReadEvidence::scope("不要看 card-1.mp4，画面分别写了什么？",doc,{},0);
    expect(s["ranges"].toObject().size()==1&&s["ranges"].toObject().contains("a2"),"excluded named source leaked");
    s=ReadEvidence::scope("第一段视频前2秒的原话是什么？",doc,{},0);
    expect(s["ranges"].toObject().value("a1").toArray()==QJsonArray{QJsonObject{{"startMs",1000},{"endMs",3000}}},"bounded leading source range");
    s=ReadEvidence::scope("第二个视频最后2秒的原话是什么？",doc,{},0);
    expect(s["ranges"].toObject().value("a2").toArray()==QJsonArray{QJsonObject{{"startMs",5000},{"endMs",7000}}},"bounded trailing source range");
    s=ReadEvidence::scope("第一段视频从1秒到2秒说了什么？",doc,{},0);
    expect(s["ranges"].toObject().value("a1").toArray()==QJsonArray{QJsonObject{{"startMs",2000},{"endMs",3000}}},"bounded explicit source interval "+json(s));
    s=ReadEvidence::scope("前2秒的原话是什么？",doc,{},0);
    expect(!s.value("reason").toString().isEmpty()&&s["ranges"].toObject().isEmpty(),"multi-source time ambiguity scanned full clips");
    s=ReadEvidence::scope("第一段视频不要看前2秒，画面写了什么？",doc,{},0);
    expect(!s.value("reason").toString().isEmpty()&&s["ranges"].toObject().isEmpty(),"explicitly excluded interval was scanned");
    const auto speech=row("O1","speech_transcript","a1","Blue box costs seventy dollars.",1200,3400);
    const auto visual=row("O2","visual_ocr","a1","BLUE BOX",2000,2000);
    const auto other=row("O3","visual_ocr","a2","GREEN CARD",2000,2000);
    const auto low=row("O4","visual_low","a1","BLUE BOY",2500,3700,true);
    const auto cap=row("O5","editor_caption","t1","Blue box costs a hundred dollars.",500,3000);
    const auto laterCap=row("O6","editor_caption","t2","Unrelated caption",7000,8000);
    QJsonObject catalog{{"version",1},{"modes",QJsonObject{{"speech",true},{"visual",true},{"compare",true},{"exactFact",true}}},
        {"rows",QJsonArray{speech,visual,other,low,cap,laterCap}},
        {"timelineWindows",QJsonArray{QJsonObject{{"assetId","a1"},{"sourceIn",1000},{"sourceSpan",6000},{"startMs",0},{"durationMs",6000},{"speed",1}}}}};
    auto out=ReadEvidence::answer(catalog,response({choose(speech),choose(visual)}));
    expect(out["reply"].toString().contains("BLUE BOX")&&out["reply"].toString().contains("seventy dollars")&&
        out["reply"].toString().contains("BLUE BOY")&&out["needsInput"].toBool(),"model suppressed relevant conflicting low candidate");
    out=ReadEvidence::answer(catalog,response({choose(speech),choose(other)}));
    expect(out["needsInput"].toBool()&&!out["reply"].toString().contains("GREEN CARD"),"cross-source comparison permitted");
    auto forged=choose(visual);forged["literal"]="INVENTED";
    expect(ReadEvidence::answer(catalog,response({choose(speech),forged}))["needsInput"].toBool(),"forged literal permitted");
    forged=choose(speech);forged["startMs"]=4;
    expect(ReadEvidence::answer(catalog,response({forged}))["needsInput"].toBool(),"forged source time permitted");
    forged=choose(visual);forged["modality"]="speech_transcript";
    expect(ReadEvidence::answer(catalog,response({forged}))["needsInput"].toBool(),"forged modality permitted");
    expect(ReadEvidence::answer(catalog,response({choose(visual),choose(visual)}))["needsInput"].toBool(),"duplicate selector permitted");
    out=ReadEvidence::answer(catalog,response({choose(speech)}));
    expect(out["needsInput"].toBool()&&out["reply"].toString().contains("seventy dollars")&&out["reply"].toString().contains("没有选到可核实的画面"),"missing visual evidence hid real audio or asserted success");
    catalog["modes"]=QJsonObject{{"visual",true},{"exactFact",true},{"literalQuery","BLUE BOX"}};
    out=ReadEvidence::answer(catalog,response({choose(low)}));
    expect(out["needsInput"].toBool()&&out["reply"].toString().contains("BLUE BOY")&&out["reply"].toString().contains("未选到引文逐字一致"),"near actual literal incorrectly discarded or certified");
    catalog["modes"]=QJsonObject{{"speech",true},{"captionCompare",true},{"exactFact",true}};
    out=ReadEvidence::answer(catalog,response({choose(speech),choose(cap)}));
    expect(out["needsInput"].toBool()&&out["reply"].toString().contains("现有字幕（非原声）")&&out["reply"].toString().contains("本机原声转录"),"same source timing caption comparison lost");
    out=ReadEvidence::answer(catalog,response({choose(speech),choose(laterCap)}));
    expect(out["needsInput"].toBool()&&!out["reply"].toString().contains("Unrelated caption"),"unrelated timeline caption comparison permitted");
    auto longSpeech=row("O9","speech_transcript","a1",QString(180,'S')+" END OF SPOKEN EVIDENCE",0,4000,true);
    auto longVisual=row("O10","visual_low","a1",QString(120,'V')+" END OF VISUAL EVIDENCE",0,2000,true);
    QJsonObject big{{"version",1},{"modes",QJsonObject{{"speech",true},{"visual",true},{"compare",true},{"exactFact",true}}},
        {"rows",QJsonArray{longSpeech,longVisual}}};
    out=ReadEvidence::answer(big,response({choose(longSpeech),choose(longVisual)}));
    expect(out["needsInput"].toBool()&&out["reply"].toString().size()>200&&out["reply"].toString().size()<=600&&
        out["reply"].toString().contains("画面低置信候选")&&out["reply"].toString().contains("本机原声转录")&&
        out["reply"].toString().endsWith("请核对这一段原片。"),"long dual evidence or its final clarification truncated");
    big["modes"]=QJsonObject{{"speech",true},{"exactFact",false}};
    out=ReadEvidence::answer(big,response({choose(longSpeech)}));
    expect(out["reply"].toString().contains("END OF SPOKEN EVIDENCE"),"one bounded long original utterance unnecessarily truncated");
    auto missing=doc;missing["assets"]=QJsonArray{};missing["clips"]=QJsonArray{};
    expect(CreativeAuthority::studyOnlyEligible("原声说了什么？",missing,false)&&
        !ReadEvidence::scope("原声说了什么？",missing,{},0).value("reason").toString().isEmpty(),"no source speech may fall back to unsupported model facts");
    auto proj=ReadEvidence::projection(catalog);const auto p=json(proj);
    expect(!p.contains("assetId")&&!p.contains("timelineWindows")&&!p.contains("signature"),"private binding in public model scope");
    std::cerr<<"READ_EVIDENCE_UNIT "<<n<<" passed\n";
}

QString render(const QTemporaryDir&tmp,const QString&stem,const QString&text,const QString&sentence,const QColor&color){
    const auto png=tmp.filePath(stem+".png"),png2=tmp.filePath(stem+"-second.png"),aiff=tmp.filePath(stem+".aiff"),wav=tmp.filePath(stem+".wav"),mp4=tmp.filePath(stem+".mp4");
    for(int i=0;i<2;++i){
        QImage card(480,270,QImage::Format_RGB32);card.fill(i?color.darker(160):color);
        QPainter p(&card);p.setPen(Qt::white);p.setRenderHint(QPainter::TextAntialiasing);p.setFont(QFont("Arial",45,QFont::Bold));
        p.drawText(card.rect(),Qt::AlignCenter,text);p.setPen(i?Qt::yellow:Qt::white);p.fillRect(i?QRect(8,8,60,30):QRect(410,228,60,30),i?Qt::yellow:Qt::white);
        p.end();require(card.save(i?png2:png),"synthetic changing physical card render");
    }
#ifdef Q_OS_MACOS
    require(QProcess::execute("/usr/bin/say",{"-v","Samantha","-r","132","-o",aiff,sentence})==0,"fresh TTS failed");
#else
    const auto provided=qEnvironmentVariable((stem=="alpha"?QByteArray("ANTCUT_READ_WAV_A"):QByteArray("ANTCUT_READ_WAV_B")).constData());
    require(QFileInfo(provided).isFile()&&QFile::copy(provided,aiff),"fresh synthetic PCM fixture required");
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-i",aiff,"-af","apad","-t","6","-ar","16000","-ac","1",wav})==0,"fresh TTS PCM failed");
#ifdef Q_OS_WIN
    QString enc="libopenh264";
#else
    QString enc="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-loop","1","-framerate","25","-i",png,
        "-loop","1","-framerate","25","-i",png2,"-i",wav,
        "-filter_complex","[0:v]trim=duration=3,setpts=PTS-STARTPTS[v0];[1:v]trim=duration=3,setpts=PTS-STARTPTS[v1];[v0][v1]concat=n=2:v=1:a=0[v]",
        "-map","[v]","-map","2:a:0","-t","6","-threads","1","-c:v",enc,"-c:a","aac","-pix_fmt","yuv420p",mp4})==0,"fresh synthetic video failed");
    return mp4;
}
QString renderTextSequence(const QTemporaryDir&tmp,bool held){
    const QString stem=held?"held-observation":"conflicting-observation";
    const auto target=tmp.filePath(stem+".mp4");
    const QStringList colors{"#224477","#663333","#226633","#663366"};
    QStringList args{"-nostdin","-v","error","-y"},chains;QString inputs;
    for(int i=0;i<4;++i){
        const auto path=tmp.filePath(stem+QString::number(i)+".png");
        QImage card(480,270,QImage::Format_RGB32);card.fill(QColor(colors[held?0:i]));
        QPainter p(&card);p.setRenderHint(QPainter::TextAntialiasing);p.setPen(Qt::white);
        p.setFont(QFont("Arial",48,QFont::Bold));
        p.drawText(card.rect(),Qt::AlignCenter,!held&&i%2?"BLUE BOY":"BLUE BOX");p.end();
        require(card.save(path),"synthetic text conflict frame");
        args<<QStringList{"-loop","1","-framerate","25","-i",path};
        chains.append(QString("[%1:v]trim=duration=1.75,setpts=PTS-STARTPTS[v%1]").arg(i));
        inputs+=QString("[v%1]").arg(i);
    }
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    chains<<inputs+"concat=n=4:v=1:a=0[v]";
    args<<QStringList{"-filter_complex",chains.join(";"),"-map","[v]","-t","7","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",target};
    require(QProcess::execute("ffmpeg",args)==0,"fresh text conflict video failed");
    return target;
}
void actual(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture directory");
    const auto srcA=render(tmp,"alpha","ALPHA 71","Alpha costs seventy one dollars. Here is the blue box.","#28578b");
    const auto srcB=render(tmp,"beta","BETA 93","Beta is ninety three dollars. Here is the red bag.","#7e3744");
    const auto unused=tmp.filePath("beta.wav");
    const auto fixtureOutput=qEnvironmentVariable("ANTCUT_READ_EVIDENCE_CAPTURE");
    if(!fixtureOutput.isEmpty()){
        QDir().mkpath(fixtureOutput);
        for(auto input:QStringList{srcA,srcB,tmp.filePath("alpha.wav"),unused}){
            const auto out=QDir(fixtureOutput).filePath(QFileInfo(input).fileName());QFile::remove(out);
            require(QFile::copy(input,out),"synthetic actual source capture failed");
        }
    }
    MediaEngine engine;const auto root=tmp.filePath("studio");auto controller=std::make_unique<Studio>(root,&engine);auto &studio=*controller;Store db(root);Endpoint ep;
    require(studio.saveConnection({{"id","read-loopback"},{"name","synthetic scope inquiry"},{"kind","api"},{"model","model-alpha"},{"vision",true},{"visionModel","model-alpha"},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("read evidence fixture");studio.importUrls({QUrl::fromLocalFile(srcA),QUrl::fromLocalFile(srcB),QUrl::fromLocalFile(unused)});
    spin([&]{return studio.timelineClips().size()>=2&&db.get("documents",studio.projectId())["assets"].toArray().size()==3;});
    auto initial=db.get("documents",studio.projectId());const auto pid=initial["id"].toString();
    QJsonArray videoRows;QString aidA,aidB,aidUnused;
    for(auto v:initial["assets"].toArray()){
        const auto a=v.toObject();if(a["kind"]=="audio")aidUnused=a["id"].toString();
        else if(a["name"].toString().contains("alpha"))aidA=a["id"].toString();else if(a["name"].toString().contains("beta"))aidB=a["id"].toString();
    }
    require(!aidA.isEmpty()&&!aidB.isEmpty()&&!aidUnused.isEmpty(),"fixture actual import identity");
    for(auto id:{aidA,aidB})for(auto v:initial["clips"].toArray()){
        auto c=v.toObject();if(c["assetId"]==id&&c["track"]=="video"){c["startMs"]=videoRows.size()*6000;c["durationMs"]=6000;c["inMs"]=0;c["sourceDurationMs"]=6000;videoRows.append(c);}
    }
    require(videoRows.size()==2,"actual video timeline pair");
    // A persisted user-authored caption deliberately differs from source.
    const auto captionId=newId();
    videoRows.append(QJsonObject{{"id",captionId},{"track","subtitle"},{"text","EDITOR LABEL 55"},{"startMs",0},{"durationMs",6000}});
    initial["clips"]=videoRows;db.saveDocument(initial);studio.openProject(pid);studio.setActiveConnectionId("read-loopback");
    const auto before=db.get("documents",pid);const auto beforeHash=ScopeEvidence::snapshotHash(before);
    QJsonArray evidence;
    const auto countWhisper=[](){
        const auto log=qEnvironmentVariable("ANTCUT_TEST_WHISPER_CALLS");if(log.isEmpty())return -1;
        QFile f(log);if(!f.open(QIODevice::ReadOnly))return 0;return int(f.readAll().count('\n'));
    };
    QElapsedTimer elapsed;int callsBefore=0,postsBefore=0;
    const auto send=[&](QString prompt,QString project=QString{}){
        if(project.isEmpty())project=pid;
        callsBefore=countWhisper();postsBefore=ep.models.size();elapsed.start();
        QSet<QString> old;for(auto v:db.list("jobs"))old.insert(v.toObject()["id"].toString());
        require(studio.send(prompt),studio.error());QString id;
        spin([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["projectId"]==project&&j["prompt"]==prompt&&!old.contains(j["id"].toString()))id=j["id"].toString();}return !id.isEmpty();});
        spin([&]{return ep.pending||terminal(db.get("jobs",id));});
        require(ep.pending,QString("Actual request did not reach provider: ")+prompt+" / "+json(db.get("jobs",id)));
        return id;
    };
    const auto complete=[&](const QString&id,const QJsonObject&answer,bool allowMalformedRetry=false){
        const auto payload=ep.lastPlan;const auto current=db.get("documents",pid);const auto hashes=ScopeEvidence::snapshotHash(current);
        ep.answer(10,0,json(answer));int attempts=1;
        spin([&]{
            if(terminal(db.get("jobs",id)))return true;
            if(ep.pending){require(allowMalformedRetry&&attempts<3,"unexpected or unbounded model retry");++attempts;ep.answer(10,0,json(answer));}
            return false;
        });
        const auto j=db.get("jobs",id);require(ScopeEvidence::snapshotHash(db.get("documents",pid))==hashes,"read-only request changed original draft");
        const auto project=j["projectId"].toString();int replies=0;
        for(auto v:db.list("chat/"+project)){const auto m=v.toObject();if(m["role"]=="assistant"&&m["jobId"]==id)++replies;}
        require((j["status"]=="completed"||j["status"]=="awaiting_input"?replies==1:replies<=1&&!j["error"].toString().isEmpty())&&
            j["outputPath"].toString().isEmpty(),"actual terminal response duplicate/export: "+json(j));
        const int calls=countWhisper();const auto actualCalls=callsBefore<0?-1:calls-callsBefore;
        if(callsBefore>=0&&j["readEvidenceScope"].toObject()["modes"].toObject()["speech"].toBool()==false)
            require(actualCalls==0,"metadata/visual-only actually started Whisper");
        QJsonArray actualSources;int newFrames=0,cachedFrames=0;
        for(auto v:j["analysis"].toArray()){
            const auto ref=v.toObject();
            const auto data=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
            if(ref["cached"].toBool())cachedFrames+=ref["activityFrames"].toInt();else newFrames+=ref["activityFrames"].toInt();
            actualSources.append(QJsonObject{{"assetId",ref["assetId"]},{"sourceRanges",ref["sourceRanges"]},{"data",data}});
        }
        evidence.append(QJsonObject{{"payload",payload},{"reply",j["reply"]},{"status",j["status"]},{"analysis",j["analysis"]},{"prompt",j["prompt"]},
            {"sourceRecords",actualSources},{"freshFrameRows",newFrames},{"cachedFrameRows",cachedFrames},{"asrProcesses",actualCalls},{"providerPosts",ep.models.size()-postsBefore},{"wallMs",elapsed.elapsed()}});
        std::cerr<<" actual ASR="<<actualCalls<<" providerPosts="<<ep.models.size()-postsBefore<<" wallMs="<<elapsed.elapsed()<<" ";
        std::cerr<<"ACTUAL_READ "<<j["status"].toString().toStdString()<<" "<<j["reply"].toString().toStdString()<<"\n";
        return j;
    };
    const auto catalog=[&](const QString&name){
        const auto body=json(ep.lastPlan);
        require(ep.lastPlan["creativeStudyOnly"].toBool()&&ep.lastPlan["readEvidence"].isObject()&&ep.imageCount==0,
            "missing minimal actual observation request: "+name+" "+body);
        for(auto field:QStringList{"path","sourceDescriptors","observedFrameSha256","sourceProof","history","conversation","memories","sourceKey","recordHash","referenceAssetHash"})
            require(!body.contains("\""+field+"\""),"private or irrelevant provider field: "+field);
        const auto projected=ep.lastPlan["readEvidence"].toObject();
        std::cerr<<"PROJECTED "<<name.toStdString()<<" "<<json(projected).toStdString()<<"\n";
        if(projected["observations"].toArray().isEmpty()){
            for(auto v:db.list("jobs")){const auto job=v.toObject();if(job["status"]!="running")continue;
                for(auto ref:job["analysis"].toArray()){const auto record=ref.toObject();
                    const auto source=db.get(SourceAnalysis::dataSpace,record["ref"].toString());std::cerr<<"ACTUAL_SOURCE "<<json(source).toStdString()<<"\n";}
            }
        }
        return projected["observations"].toArray();
    };
    const auto find=[&](const QJsonArray&rows,QString modality,QString text={}){
        for(auto v:rows){const auto r=v.toObject();if(r["modality"].toString().startsWith(modality)&&
            (text.isEmpty()||r["literal"].toString().contains(text,Qt::CaseInsensitive)))return r;}
        return QJsonObject{};
    };
    const auto observed=[&](const QJsonObject&j,QString asset,bool vision,bool audio){
        const auto refs=j["analysis"].toArray();require(refs.size()==1&&refs.first().toObject()["assetId"]==asset,"unexpected actual source count/scope");
        const auto ref=refs.first().toObject();const auto data=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
        require(!data.isEmpty(),"actual evidence record missing");
        require((ref["activityFrames"].toInt()>0)==vision,"visual sampling count inconsistent with scope");
        if(audio)require(!data["audio"].toObject()["speech"].toArray().isEmpty()&&SpeechEvidence::current(data["audio"].toObject()),"actual local ASR transcript absent");
        if(!audio)require(data["audio"].toObject()["speech"].toArray().isEmpty(),"visual-only request ran or included unrelated ASR");
        if(!vision)require(data["readSpeechOnly"].toBool()&&data["segments"].toArray().isEmpty(),"speech-only route ran visual worker");
        return data;
    };

    // Pure metadata: no source observation, real provider status.
    int posts=ep.models.size();auto id=send("现在时间线上第一行字幕是什么？");
    require(!ep.lastPlan.contains("readEvidence")&&!ep.lastPlan["sourceStudy"].toBool()&&ep.imageCount==0,"metadata decoded source");
    auto typed=ep.lastPlan["typedIntentContract"].toObject();
    QJsonObject binding=typed["binding"].toObject();
    QJsonObject proposal{{"schema_version",1},{"binding",binding},{"kind","query"},{"objective","现在时间线上第一行字幕是什么？"},
        {"target_ids",QJsonArray{}},{"commands",QJsonArray{}},{"postconditions",QJsonArray{}},{"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}};
    // Actual proposal protocol is versioned; use current schema rather than a
    // fabricated source answer. This metadata case is independent of ASR.
    QJsonObject metadataReply{{"reply","EDITOR LABEL 55"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}};
    if(!typed.isEmpty()){
        const auto schema=typed["proposalSchema"].toObject();Q_UNUSED(schema);
        metadataReply.remove("readOnlyDisposition");metadataReply["intentSpec"]=proposal;metadataReply["intentEvidence"]=QJsonArray{};
    }
    const auto metadata=complete(id,metadataReply);
    require(metadata["status"]=="completed"&&metadata["reply"].toString().startsWith("EDITOR LABEL 55")&&metadata["analysis"].toArray().isEmpty()&&ep.models.size()==posts+1,"metadata did not produce exact answer/no-source: "+json(metadata));

    posts=ep.models.size();id=send("先不看现有字幕，只听第一个视频的原话，说的是什么？");
    auto rows=catalog("speech-only");const auto speech=find(rows,"speech","Alpha");
    require(!speech.isEmpty()&&find(rows,"visual").isEmpty()&&find(rows,"editor_caption").isEmpty(),"actual speech modality lost");
    auto j=complete(id,response({choose(speech)}));observed(j,aidA,false,true);
    require(callsBefore<0||countWhisper()-callsBefore>=2,"independent primary and secondary actual recognizers not observed");
    require(j["status"]=="completed"&&j["reply"].toString().contains(speech["literal"].toString().left(72))&&
        !j["reply"].toString().contains("EDITOR LABEL")&&ep.models.size()==posts+1,"actual speech answer or terminal failed");

    // Visual-only with fresh source B: no earlier ASR cache.
    posts=ep.models.size();id=send("第二个视频画面上的字卡写了什么？");
    rows=catalog("visual-only");const auto visualB=find(rows,"visual","BETA");
    require(!visualB.isEmpty()&&find(rows,"speech").isEmpty(),"actual OCR modality lost");
    j=complete(id,response({choose(visualB)}));observed(j,aidB,true,false);
    require(j["reply"].toString().contains("BETA")&&ep.models.size()==posts+1,"actual OCR answer failed");

    posts=ep.models.size();id=send("第一个视频画面写着什么，原声说了什么，两者一致吗？");
    rows=catalog("dual");const auto v=find(rows,"visual","ALPHA"),a=find(rows,"speech","Alpha");
    require(!v.isEmpty()&&!a.isEmpty(),"actual dual evidence missing "+json(ep.lastPlan));
    j=complete(id,response({choose(v),choose(a)}));observed(j,aidA,true,true);
    require(j["reply"].toString().contains("ALPHA")&&j["reply"].toString().contains("原声转录")&&
        !j["reply"].toString().contains("BETA")&&ep.models.size()==posts+1,"one dual modality lost");
    require(callsBefore<0||countWhisper()==callsBefore,"dual request repeated exact authorized source speech");
    // B's only prior observation was visual-only; a dual request must now
    // actually run both independent local ASR models, while reusing OCR.
    posts=ep.models.size();id=send("第二个视频画面写了什么，原声说了什么，两者一致吗？");
    rows=catalog("fresh dual audio");const auto vb=find(rows,"visual","BETA"),ab=find(rows,"speech","Beta");
    require(!vb.isEmpty()&&!ab.isEmpty(),"fresh dual source observations missing");
    j=complete(id,response({choose(vb),choose(ab)}));observed(j,aidB,true,true);
    require((callsBefore<0||countWhisper()-callsBefore>=2)&&ep.models.size()==posts+1&&j["reply"].toString().contains("BETA"),"fresh dual raw ASR not observed");

    id=send("第二个视频前2秒画面上写了什么？");
    rows=catalog("actual bounded source interval");
    QJsonArray intervalSelection;
    for(auto value:rows){const auto row=value.toObject();
        require(row["startMs"].toInteger()>=0&&row["endMs"].toInteger()<2000,"observation escaped exact requested source interval");
        if(intervalSelection.isEmpty())intervalSelection.append(choose(row));
    }
    j=complete(id,response(intervalSelection));
    const auto boundedRefs=j["analysis"].toArray();
    require(boundedRefs.size()==1&&boundedRefs.first().toObject()["assetId"]==aidB&&
        boundedRefs.first().toObject()["sourceRanges"].toArray()==QJsonArray{QJsonObject{{"startMs",0},{"endMs",2000}}}&&
        (callsBefore<0||countWhisper()==callsBefore),"actual source interval was expanded or ASR was called");

    id=send("第一个视频现有字幕内容和原声说的话一致吗？");
    rows=catalog("caption versus source");const auto editor=find(rows,"editor_caption"),spoken=find(rows,"speech","Alpha");
    require(!editor.isEmpty()&&!spoken.isEmpty()&&find(rows,"visual").isEmpty(),"actual source vs editor caption scope");
    j=complete(id,response({choose(editor),choose(spoken)}));observed(j,aidA,false,true);
    require(j["reply"].toString().contains("EDITOR LABEL 55")&&j["reply"].toString().contains("原声转录")&&
        j["reply"].toString().contains("现有字幕（非原声）"),"actual caption compare mislabeled");

    id=send("第一个视频画面写着什么，原声说了什么，两者一致吗？");
    rows=catalog("forged selector");auto fake=choose(find(rows,"visual","ALPHA"));fake["literal"]="FABRICATED TEXT";
    j=complete(id,response({fake,choose(find(rows,"speech","Alpha"))}));
    require(j["status"]=="awaiting_input"&&!j["reply"].toString().contains("FABRICATED"),"fabricated actual evidence accepted");

    id=send("第一个视频画面写着什么，原声说了什么，两者一致吗？");
    rows=catalog("missing modality");j=complete(id,response({choose(find(rows,"speech","Alpha"))}));
    require(j["status"]=="awaiting_input"&&j["reply"].toString().contains("原声转录")&&j["reply"].toString().contains("画面"),"missing modality falsely complete");

    // Same project original is protected even if a provider emits commands.
    id=send("第一个视频画面上写了什么？");rows=catalog("malicious reply");
    auto evil=response({choose(find(rows,"visual","ALPHA"))});
    evil["commands"]=QJsonArray{QJsonObject{{"type","removeClip"},{"clipId",videoRows.first().toObject()["id"]}}};
    j=complete(id,evil);require(j["status"]!="completed","illegal read-only command succeeded");
    id=send("第一个视频画面上写了什么？");rows=catalog("malicious manager lookup");
    auto lookup=response({choose(find(rows,"visual","ALPHA"))});lookup["managerLookups"]=QJsonArray{QJsonObject{{"kind","memories"}}};
    j=complete(id,lookup);require(j["status"]!="completed"&&ep.models.size()==postsBefore+1,"read-only evidence selector followed unrelated manager lookup");

    // Native repeated/conflicting visual observations: a model may not
    // silently select only one plausible label and assert the entire source.
    for(bool held:{false,true}){
        const auto video=renderTextSequence(tmp,held);
        if(!fixtureOutput.isEmpty()){const auto out=QDir(fixtureOutput).filePath(QFileInfo(video).fileName());QFile::remove(out);require(QFile::copy(video,out),"capture text fixture");}
        studio.newProject(held?"held visual proof":"conflicting visual proof");studio.importUrls({QUrl::fromLocalFile(video)});
        const auto textProject=studio.projectId();
        spin([&]{return db.get("documents",textProject)["assets"].toArray().size()==1&&studio.timelineClips().size()==1;});
        studio.setActiveConnectionId("read-loopback");
        const auto doc=db.get("documents",textProject);const auto textHash=ScopeEvidence::snapshotHash(doc);
        const auto aid=doc["assets"].toArray().first().toObject()["id"].toString();
        id=send("视频画面上写了什么？",textProject);rows=catalog(held?"held frame":"conflicting frames");
        const auto one=find(rows,"visual","BLUE BOX"),two=find(rows,"visual","BLUE BOY");
        if(held){
            require(find(rows,"visual_low").isEmpty(),"held pixel observation falsely became distinct repeated low OCR");
            j=complete(id,response(one.isEmpty()?QJsonArray{}:QJsonArray{choose(one)}));
            if(one.isEmpty())require(j["status"]=="awaiting_input","held low OCR missing evidence falsely confirmed");
        }else{
            require(!one.isEmpty()&&!two.isEmpty(),"real independent conflicting observations were not both measured");
            j=complete(id,response({choose(one)}));
            require(j["status"]=="awaiting_input"&&j["reply"].toString().contains("BLUE BOX")&&j["reply"].toString().contains("BLUE BOY"),
                "provider omission concealed a measured conflicting label");
        }
        observed(j,aid,true,false);
        require(ScopeEvidence::snapshotHash(db.get("documents",textProject))==textHash,"actual visual control changed original");
        if(held){
            QSet<QString> old;for(auto value:db.list("jobs"))old.insert(value.toObject()["id"].toString());
            const auto beforePosts=ep.models.size();const auto beforeAsr=countWhisper();
            require(studio.send("这个视频的原话是什么？"),studio.error());QString absentId;
            spin([&]{for(auto value:db.list("jobs")){const auto row=value.toObject();if(row["scope"]==textProject&&!old.contains(row["id"].toString()))absentId=row["id"].toString();}
                return !absentId.isEmpty()&&terminal(db.get("jobs",absentId));});
            require(db.get("jobs",absentId)["status"]=="awaiting_input"&&ep.models.size()==beforePosts&&countWhisper()==beforeAsr&&
                ScopeEvidence::snapshotHash(db.get("documents",textProject))==textHash,
                "nonexistent audio routed to a generic model or decoded material");
            evidence.append(QJsonObject{{"absentAudioNoProvider",true}});
        }
    }

    // This isolated audio-only project uses a true imported WAV, not the
    // unplaced library record of the above project.
    studio.newProject("audio-only fixture");studio.importUrls({QUrl::fromLocalFile(unused)});
    const auto audioProject=studio.projectId();
    spin([&]{return db.get("documents",audioProject)["assets"].toArray().size()==1;});
    auto audioDoc=db.get("documents",audioProject);
    auto audioClips=audioDoc["clips"].toArray();const auto audioAid=audioDoc["assets"].toArray().first().toObject()["id"].toString();
    if(audioClips.isEmpty()){
        audioClips.append(QJsonObject{{"id",newId()},{"assetId",audioAid},{"track","audio"},{"startMs",0},{"inMs",0},{"durationMs",6000},{"sourceDurationMs",6000}});
        audioDoc["clips"]=audioClips;db.saveDocument(audioDoc);studio.openProject(audioProject);
    }
    studio.setActiveConnectionId("read-loopback");const auto audioBefore=ScopeEvidence::snapshotHash(db.get("documents",audioProject));
    id=send("音频里的原话是什么？",audioProject);rows=catalog("audio-only");const auto audio=find(rows,"speech","Beta");
    require(!audio.isEmpty()&&find(rows,"visual").isEmpty(),"actual audio-only source missing");
    j=complete(id,response({choose(audio)}));observed(j,audioAid,false,true);
    require(j["status"]=="completed"&&ScopeEvidence::snapshotHash(db.get("documents",audioProject))==audioBefore,"actual audio-only false completion/write");
    require(ScopeEvidence::snapshotHash(db.get("documents",pid))==beforeHash,"read-only scope changed unrelated project");

    // Late answer after a manual draft change must not become a source fact.
    studio.openProject(pid);studio.setActiveConnectionId("read-loopback");
    id=send("第一个视频原声说了什么？");rows=catalog("late manual change");
    const auto delayed=response({choose(find(rows,"speech","Alpha"))});
    auto manual=db.get("documents",pid);auto manualClips=manual["clips"].toArray();auto changed=manualClips.at(0).toObject();
    changed["volume"]=.81;manualClips[0]=changed;manual["clips"]=manualClips;manual["revision"]=manual["revision"].toInt()+1;db.saveDocument(manual);
    const auto manualHash=ScopeEvidence::snapshotHash(db.get("documents",pid));
    j=complete(id,delayed);require(j["status"]!="completed"&&!j["reply"].toString().contains("Alpha")&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==manualHash,"late evidence published over changed original");

    // A changed source cannot use the earlier observation even when the
    // document itself has not changed. Only the isolated generated source is
    // mutated; use the actually imported asset rather than a path guess.
    studio.openProject(pid);studio.setActiveConnectionId("read-loopback");
    id=send("第一个视频原声说了什么？");rows=catalog("late source change");
    const auto sourceDelayed=response({choose(find(rows,"speech","Alpha"))});
    const auto sourcePath=ReadEvidence::findAsset(db.get("documents",pid),aidA)["path"].toString();
    require(QFileInfo(sourcePath).canonicalFilePath().startsWith(QFileInfo(tmp.path()).canonicalFilePath()+"/"),"source fixture must remain isolated");
    QFile synthetic(sourcePath);require(synthetic.open(QIODevice::ReadWrite)&&synthetic.size()>64&&synthetic.seek(synthetic.size()-16),"synthetic source change unavailable");
    const auto savedTime=synthetic.fileTime(QFileDevice::FileModificationTime);const auto old=synthetic.read(1);
    require(old.size()==1&&synthetic.seek(synthetic.size()-16)&&synthetic.write(QByteArray(1,char(uchar(old.at(0))^1)))==1&&synthetic.flush(),"synthetic source change failed");
    synthetic.setFileTime(savedTime,QFileDevice::FileModificationTime);synthetic.close();
    j=complete(id,sourceDelayed);require(j["status"]!="completed"&&!j["reply"].toString().contains("Alpha")&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==manualHash,"late evidence accepted after real source bytes changed");
    // Cancel a pending answer, then destroy and cold reopen the controller.
    studio.openProject(pid);studio.setActiveConnectionId("read-loopback");
    id=send("第二个视频画面写了什么？");rows=catalog("cancel");
    const auto pendingId=id;
    studio.cancelJob(id);ep.pending=nullptr;spin([&]{return terminal(db.get("jobs",id));});
    const auto cancelled=db.get("jobs",pendingId);
    require(cancelled["status"]=="cancelled"&&ScopeEvidence::snapshotHash(db.get("documents",pid))==manualHash,"read-only cancellation changed draft");
    const auto postsAtClose=ep.models.size();
    controller.reset();QCoreApplication::processEvents();
    MediaEngine coldEngine;Studio cold(root,&coldEngine);cold.openProject(pid);
    QElapsedTimer coldWait;coldWait.start();while(coldWait.elapsed()<250){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(5);}
    require(db.get("jobs",pendingId)["status"]=="cancelled"&&ep.models.size()==postsAtClose&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==manualHash,"cold reopen replayed cancelled read");
    evidence.append(QJsonObject{{"lateManualNoWrite",true},{"changedSourceNoAnswer",true},{"cancelColdNoReplay",true}});
    const auto dest=qEnvironmentVariable("ANTCUT_READ_EVIDENCE_CAPTURE");
    if(!dest.isEmpty()){QDir().mkpath(dest);QFile f(QDir(dest).filePath("native-results.json"));require(f.open(QIODevice::WriteOnly),"capture unavailable");f.write(QJsonDocument(evidence).toJson(QJsonDocument::Indented));}
    std::cerr<<"REAL_READ_EVIDENCE gate complete: actual local speech, OCR, selection, explicit source scope, no write\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","1");
    try{
        unit();
        if(app.arguments().contains("--actual")){
            if(!QFileInfo(qEnvironmentVariable("ANT_WHISPER_CLI")).isExecutable()||
                !QFileInfo(qEnvironmentVariable("ANT_SOURCE_WHISPER_MODEL",qEnvironmentVariable("ANT_WHISPER_MODEL"))).isFile()){
                std::cerr<<"actual real ASR runtime required; no substitute\n";return 77;}
#ifdef Q_OS_WIN
            if(!QFileInfo(qEnvironmentVariable("ANTCUT_READ_WAV_A")).isFile()||
                !QFileInfo(qEnvironmentVariable("ANTCUT_READ_WAV_B")).isFile()){
                std::cerr<<"actual cross-platform synthetic speech fixtures required; no substitute\n";return 77;}
#endif
            actual();
        }
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
