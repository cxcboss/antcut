// Independent pixel audit for measured-tone native actual. The existing
// measured_tone_flow.cpp and its original OCR-hash assertion remain unchanged.
// This audit proves distinct actual pixels with an independent decoder; OCR
// candidate hashes are optional and unrelated to measured frame color.
#define main previous_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "sourcescopecertificate.h"
#include "core/nativevisualevidence.h"
#include <QCryptographicHash>

namespace {
QJsonArray toneRange(qint64 start,qint64 end){return {QJsonObject{{"startMs",start},{"endMs",end}}};}
QJsonObject pickTone(const QJsonObject&r){QJsonObject s;for(auto k:{"id","modality","startMs","endMs","literal"})s[k]=r.value(k);return s;}
QJsonObject selectedTone(const QJsonArray&s){return {{"readEvidenceSelections",s}};}
QJsonObject specimen(QString aid,QString tone,QString next={},bool native=true){
    const auto r=toneRange(0,6000);
    QJsonArray frames{QJsonObject{{"startMs",0},{"endMs",3000},{"sampleMs",0},{"tone",tone},{"description","画面中有水面。"}},
        QJsonObject{{"startMs",3000},{"endMs",6000},{"sampleMs",3000},{"tone",next.isEmpty()?tone:next},{"description","未核实物体"}}};
    QJsonObject data{{"source","Apple Vision · 本地抽帧"},{"nativeVisualEvidenceVersion",native?1:0},{"nativeVisualRanges",r},
        {"segments",frames},{"readScopedLocalVisual",true}};
    // The actual version marker checked by VisualTextEvidence must be
    // copied from its own public contract, not fabricated in production.
    data["visualTextEvidenceVersion"]=VisualTextEvidence::version;
    return {{"assetId",aid},{"ref","local-"+aid},{"signature","synthetic-signature"},{"contentId",QString(64,'a')},
        {"sourceRanges",r},{"analysis",data}};
}
void unitTone(){
    using namespace ObservationNeed;
    require(measuredToneOnly("第二个视频的画面是什么颜色？"),"bounded explicit overall color predicate");
    require(measuredToneOnly("第一个镜头的画面整体色调是哪种？"),"overall measured tone grammar");
    for(auto s:{"第二个视频的车是什么颜色？","画面里水是什么颜色？","画面上写了些什么字？","画面的字体颜色是什么？",
                "第一个镜头的画面是什么颜色，人物是谁？","画面和原声描述的颜色一致吗？","请把第二段改成蓝色"})
        require(!measuredToneOnly(s),"object/content/edit cannot become measured tone: "+QString::fromUtf8(s));
    const auto p=inspectPurpose("第二个视频的画面是什么颜色？","第二个视频的画面是什么颜色？");
    require(p.visualTone&&!p.visualScene&&!p.speech&&!p.visualText,"tone-only purpose");
    const auto mode=ReadEvidence::purposeModes(p);
    const auto r=toneRange(0,6000);
    QJsonObject doc{{"id","synthetic-doc"},{"revision",0},{"assets",QJsonArray{
        QJsonObject{{"id","one"},{"kind","video"}},QJsonObject{{"id","two"},{"kind","video"}}}}};
    auto scopeFor=[&](bool two){
        auto requirement=mode;requirement["assets"]=two?QJsonArray{"one","two"}:QJsonArray{"one"};
        QJsonObject ranges{{"one",r}},modes{{"one",mode}};
        if(two){ranges["two"]=r;modes["two"]=mode;}
        return QJsonObject{{"strict",true},{"modes",mode},{"ranges",ranges},{"assetModes",modes},{"requirements",QJsonArray{requirement}}};
    };
    const auto cat=[&](QJsonArray refs,bool two=false){return ReadEvidence::catalog(scopeFor(two),refs,doc,"turn");};
    const auto rows=[](const QJsonObject&c){return c.value("rows").toArray();};
    const auto answer=[](const QJsonObject&c,QJsonArray v){return ReadEvidence::answer(c,selectedTone(v));};
    auto c=cat({specimen("one","蓝色"),specimen("two","暖红色")});
    require(rows(c).size()==1,"only authorized asset catalog");
    const auto blue=rows(c).first().toObject();
    require(blue.value("modality")=="visual_tone"&&!blue.value("uncertain").toBool()&&
        blue.value("literal").toString().contains("蓝色")&&!blue.value("literal").toString().contains("水面"),"native tone separate from semantics");
    auto response=answer(c,{pickTone(blue)});
    require(!response.value("needsInput").toBool()&&response.value("reply").toString().contains("仅指抽取的样本"),"bounded certain sample answer");
    auto fake=pickTone(blue);fake["literal"]="虚构绿色";
    require(answer(c,{fake}).value("needsInput").toBool(),"forged tone selection");
    c=cat({specimen("one","蓝色","暖红色")});
    require(rows(c).size()==1&&rows(c).first().toObject().value("uncertain").toBool()&&
        answer(c,{pickTone(rows(c).first().toObject())}).value("needsInput").toBool(),"mixed within-source tones");
    c=cat({specimen("one","蓝色"),specimen("one","暖红色")});
    require(rows(c).isEmpty()&&answer(c,{}).value("needsInput").toBool(),"duplicate source proof may not select a preferred color");
    auto remote=specimen("one","蓝色");auto remoteData=remote.value("analysis").toObject();
    auto frames=remoteData.value("segments").toArray();auto frame=frames.first().toObject();frame["visualProvider"]="untrusted-provider";
    frames[0]=frame;remoteData["segments"]=frames;remote["analysis"]=remoteData;c=cat({remote});
    require(rows(c).isEmpty(),"remote-enriched native frame cannot become measured tone");
    c=cat({specimen("one","蓝色",{},false)});
    require(rows(c).isEmpty()&&answer(c,{}).value("needsInput").toBool(),"missing native provenance not promoted");
    c=cat({specimen("one","蓝色"),specimen("two","暖红色")},true);
    require(rows(c).size()==2&&answer(c,{pickTone(rows(c).first().toObject())}).value("needsInput").toBool(),"omitted second source cannot complete");
    response=answer(c,{pickTone(rows(c).first().toObject()),pickTone(rows(c).last().toObject())});
    require(response.value("needsInput").toBool()&&response.value("reply").toString().contains("不一致"),"different source colors stay separate");
    c=cat({specimen("one","蓝色"),specimen("two","蓝色")},true);
    require(rows(c).size()==2&&!answer(c,{pickTone(rows(c).first().toObject()),pickTone(rows(c).last().toObject())}).value("needsInput").toBool(),"all-authorized-source agreeing measured tones");
    c=cat({specimen("one","蓝色")},true);
    require(answer(c,{pickTone(rows(c).first().toObject())}).value("needsInput").toBool(),"missing authorized source not promoted");
    qunsetenv("ANTCUT_MEASURED_TONE_ENABLE");
    const auto legacy=inspectPurpose("第二个视频的画面是什么颜色？","第二个视频的画面是什么颜色？");
    require(legacy.visualScene&&!legacy.visualTone&&!ReadEvidence::purposeModes(legacy).contains("visualTone"),"default-off exact old shape");
    qputenv("ANTCUT_MEASURED_TONE_ENABLE","1");
    std::cerr<<"MEASURED_TONE_UNIT PASS\n";
}
QString generatedTone(const QTemporaryDir&tmp,QString name,QString color,bool mixed=false){
    const auto path=tmp.filePath(name+".mp4");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-f","lavfi","-i","color="+color+":s=320x180:r=25:d=6"};
    if(mixed||color=="blue")args<<QStringList{"-vf",QString("drawbox=x=0:y=0:w=iw:h=ih:color=%1:t=fill:enable='gte(t,3)'").arg(mixed?"red":"0x0000c8")};
    args<<QStringList{"-an","-c:v",encoder,"-pix_fmt","yuv420p","-t","6",path};
    require(QProcess::execute("ffmpeg",args)==0,"generated tone card native encoding");
    return path;
}
void actualTone(){
    QTemporaryDir tmp;require(tmp.isValid(),"tone scratch");
    const auto blue=generatedTone(tmp,"PRIVACY_BLUE","blue"),mixed=generatedTone(tmp,"PRIVACY_MIXED","blue",true),
        hidden=generatedTone(tmp,"PRIVACY_UNUSED","green");
    const auto root=tmp.filePath("store");MediaEngine media;Studio studio(root,&media);Store db(root);Loopback wire;
    QTcpSocket*pending=nullptr;wire.received=[&](const Capture&,QTcpSocket*s){pending=s;};
    require(studio.saveConnection({{"id","tone-loopback"},{"kind","api"},{"name","isolated fixture"},{"model","model-alpha"},{"vision",false},{"endpoint",wire.url()}}),studio.error());
    studio.newProject("measured color test");studio.importUrls({QUrl::fromLocalFile(blue),QUrl::fromLocalFile(mixed),QUrl::fromLocalFile(hidden)});
    waitFor([&]{return studio.timelineClips().size()==3;},"actual import",120000);
    auto draft=db.get("documents",studio.projectId());const auto seedRows=draft.value("clips").toArray();
    const auto a=seedRows.at(0).toObject().value("assetId").toString(),b=seedRows.at(1).toObject().value("assetId").toString(),
        excluded=seedRows.at(2).toObject().value("assetId").toString();
    draft["id"]=newId();draft["revision"]=0;draft["clips"]=QJsonArray{seedRows.at(0),seedRows.at(1)};
    db.saveDocument(draft);const auto pid=draft.value("id").toString();studio.openProject(pid);studio.setActiveConnectionId("tone-loopback");
    const auto before=db.get("documents",pid);
    auto turn=[&](QString prompt,QString aid,QString path,QString modality,QString expected,bool forged=false){
        const auto posts=wire.posts.size();QSet<QString> prior;for(auto v:db.list("jobs"))prior.insert(v.toObject().value("id").toString());
        require(studio.send(prompt),studio.error());QString id;
        waitFor([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("scope")==pid&&j.value("prompt")==prompt&&!prior.contains(j.value("id").toString()))id=j.value("id").toString();}return !id.isEmpty();},"actual tone job");
        waitFor([&]{return pending||terminal(db.get("jobs",id));},"actual tone request",120000);
        require(pending&&wire.posts.size()==posts+1&&wire.error.isEmpty(),"exact one actual provider request");
        const auto job=db.get("jobs",id),cert=job.value("sourceScopeCertificate").toObject(),contract=job.value("turnExecutionContract").toObject();
        const auto owner=db.get("chat/"+pid,job.value("messageId").toString());
        require(cert.value("ranges")==QJsonObject{{aid,toneRange(0,6000)}}&&SourceScope::readCurrent(cert,contract,job,owner,before),"actual scoped source/time proof");
        const auto refs=job.value("analysis").toArray();require(refs.size()==1,"wrong number of analyzed sources");
        const auto ref=refs.first().toObject(),source=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
        require(ref.value("assetId")==aid&&ref.value("sourceRanges")==toneRange(0,6000)&&ref.value("activityFrames").toInt()>0&&
            source.value("audio").toObject().value("speech").toArray().isEmpty(),"actual visual-only scoped decode");
        const auto catalog=job.value("readEvidenceCatalog").toObject();const auto proofs=catalog.value("proofs").toArray();
        require(proofs.size()==1,"exact one native catalog proof");
        const auto proof=proofs.first().toObject();QFile f(path);QCryptographicHash sha(QCryptographicHash::Sha256);
        require(f.open(QIODevice::ReadOnly)&&sha.addData(&f)&&proof.value("sourceDigest").toString()==QString::fromLatin1(sha.result().toHex())&&
            proof.value("recordHash")==ScopeEvidence::snapshotHash(source)&&proof.value("sourceRanges")==toneRange(0,6000),"native persisted record bound to exact source bytes");
        const auto capture=wire.posts.last();const auto ctx=capture.context,read=ctx.value("readEvidence").toObject();const auto observations=read.value("observations").toArray();
        require(ctx.size()==6&&ctx.contains("prompt")&&ctx.contains("project")&&ctx.contains("creativeAuthority")&&ctx.contains("creativeStudyOnly")&&ctx.contains("sourceStudy")&&ctx.contains("readEvidence")&&
            ctx.value("project").toObject().size()==2&&!containsPrivate(ctx)&&!encoded(ctx).contains(excluded)&&capture.images.isEmpty(),"minimal actual provider projection");
        QJsonObject row;
        for(auto v:observations){const auto o=v.toObject();if(o.value("modality")==modality&&row.isEmpty())row=o;
            require(!o.contains("assetId")&&!o.value("literal").toString().contains("PRIVACY_"),"private observation projection");}
        if(modality=="visual_tone"){
            require(observations.size()==1&&!row.isEmpty()&&read.value("modes").toObject().value("visualTone").toBool(),"one actual sample measurement");
#ifdef Q_OS_WIN
            require(source.value("source")=="FFmpeg + SqueezeNet + Tesseract","actual Windows native observer");
#else
            require(source.value("source")=="Apple Vision · 本地抽帧","actual Apple native observer");
#endif
            QSet<qint64> times;QSet<QString> colors,frameHashes;
            require(source.value("nativeVisualEvidenceVersion")==1&&source.value("nativeVisualRanges")==toneRange(0,6000)&&source.value("readScopedLocalVisual").toBool(),"actual native provenance");
            for(auto fv:source.value("segments").toArray()){
                const auto frame=fv.toObject();const auto at=frame.value("sampleMs").toInteger(-1);
                require(at>=0&&at<6000&&frame.value("visualProvider").toString().isEmpty(),"actual native frame range");times.insert(at);colors.insert(frame.value("tone").toString());frameHashes.insert(frame.value("observedFrameSha256").toString());
            }
            // Independent FFmpeg decode from the exact SHA-bound synthetic original.
            // Unlike OCR candidate dedup, native tone uses sampling time.
            QSet<QByteArray> actualDecodedHashes;
            std::cerr<<"TONE_DIAG sourceSHA="<<proof.value("sourceDigest").toString().toStdString()
                <<" sourceNative="<<source.value("source").toString().toStdString()<<" selected="<<encoded(row).toStdString()<<"\n";
            for(auto fv:source.value("segments").toArray()){
                const auto frame=fv.toObject();const auto at=frame.value("sampleMs").toInteger(-1);
                QProcess decode;
                decode.start("ffmpeg",{"-nostdin","-v","error","-threads","1","-ss",QString::number(double(at)/1000.0,'f',3),"-i",path,
                    "-an","-frames:v","1","-f","rawvideo","-pix_fmt","rgb24","pipe:1"});
                require(decode.waitForStarted(5000)&&decode.waitForFinished(20000)&&decode.exitStatus()==QProcess::NormalExit&&decode.exitCode()==0,
                    "TONE_DIAG independent pixel decode failed");
                const auto rgb=decode.readAllStandardOutput();
                require(rgb.size()==320*180*3,"TONE_DIAG raw frame geometry mismatch");
                quint64 sums[3]={0,0,0};for(qsizetype i=0;i<rgb.size();++i)sums[i%3]+=static_cast<unsigned char>(rgb.at(i));
                const auto pixels=rgb.size()/3;
                const auto decodedHash=QCryptographicHash::hash(rgb,QCryptographicHash::Sha256);
                actualDecodedHashes.insert(decodedHash);
                const auto r=double(sums[0])/pixels,g=double(sums[1])/pixels,b=double(sums[2])/pixels;
                // Independent strong synthetic ground truth: RGB channel
                // separation, not the native classifier's threshold formula.
                const bool expectedRed=path==mixed&&at>=3000;
                require(expectedRed?(r>g+100&&r>b+100&&frame.value("tone")=="暖红色"):
                    (b>g+100&&b>r+100&&frame.value("tone")=="蓝色"),
                    "native measured tone disagrees with independently decoded actual sample");
                std::cerr<<"TONE_DIAG sampleMs="<<at<<" nativeTone="<<frame.value("tone").toString().toStdString()
                    <<" ocrHash="<<frame.value("observedFrameSha256").toString().toStdString()
                    <<" ocrCandidates="<<frame.value("ocrCandidates").toArray().size()
                    <<" actualDecodedPixelsSHA="<<QCryptographicHash::hash(rgb,QCryptographicHash::Sha256).toHex().constData()
                    <<" meanRGB="<<double(sums[0])/pixels<<","<<double(sums[1])/pixels<<","<<double(sums[2])/pixels<<"\n";
            }
            require(times.size()>=2&&actualDecodedHashes.size()>=2&&colors.contains("蓝色")&&(path==mixed?colors.contains("暖红色")&&colors.size()==2:colors.size()==1),"independent generated card sample colors");
            require(row.value("uncertain").toBool()==(path==mixed)&&!row.value("literal").toString().contains("水面"),"do not adopt classifier meaning");
        }
        if(modality.isEmpty())require(observations.isEmpty(),"blank source invented OCR evidence");
        else require(!row.isEmpty(),"expected actual modality missing");
        if(modality=="visual_scene")require(row.value("uncertain").toBool()&&!read.value("modes").toObject().value("visualTone").toBool(),"object must remain uncertain, not color measurement");
        auto s=pickTone(row);if(forged)s["literal"]="虚构物体颜色";
        const auto selection=modality.isEmpty()?QJsonArray{}:QJsonArray{s};
        Loopback::answer(pending,{{"reply","FABRICATED_PROVIDER_CERTAINTY"},{"commands",QJsonArray{}},{"readOnlyDisposition",selection.isEmpty()?"clarify":"answer"},{"readEvidenceSelections",selection}});
        pending=nullptr;waitFor([&]{return terminal(db.get("jobs",id));},"actual tone terminal");
        const auto done=db.get("jobs",id);const auto reply=done.value("reply").toString();
        require(done.value("status")==expected&&done.value("readEvidenceHostAnswer").toBool()&&db.applied("dialogue-terminal/"+id)&&
            !reply.contains("FABRICATED_PROVIDER_CERTAINTY")&&!reply.contains("虚构物体颜色")&&db.get("documents",pid)==before&&!db.hasRoundEdits(pid,id)&&
            !done.value("savedTimelineEdit").toBool()&&!done.value("wantsExport").toBool()&&done.value("commands").toArray().isEmpty()&&wire.posts.size()==posts+1,"actual truthful read-only terminal: "+reply);
        if(expected=="completed")require(reply.contains("蓝色")&&reply.contains("仅指抽取的样本")&&!reply.contains("水面"),"actual bounded color answer");
    };
    turn("第一个视频的画面是什么颜色？",a,blue,"visual_tone","completed");
    turn("第二个视频的画面是什么颜色？",b,mixed,"visual_tone","awaiting_input");
    turn("第一个视频的画面是什么颜色？",a,blue,"visual_tone","awaiting_input",true);
    turn("第一个视频的画面是什么物体？",a,blue,"visual_scene","awaiting_input");
    turn("第一个视频的画面上写着什么？",a,blue,"","awaiting_input");
    // Collection is explicit and authorized by the existing range resolver,
    // never by a provider expanding the single-source questions above.
    const QString collection="全部视频的画面是什么颜色？";
    const auto posts=wire.posts.size();QSet<QString> prior;
    for(auto v:db.list("jobs"))prior.insert(v.toObject().value("id").toString());
    require(studio.send(collection),studio.error());QString id;
    waitFor([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("scope")==pid&&j.value("prompt")==collection&&!prior.contains(j.value("id").toString()))id=j.value("id").toString();}return !id.isEmpty();},"collection job");
    waitFor([&]{return pending||terminal(db.get("jobs",id));},"collection request",120000);
    require(pending&&wire.posts.size()==posts+1&&wire.error.isEmpty(),"collection actual request");
    const auto job=db.get("jobs",id),cert=job.value("sourceScopeCertificate").toObject();
    const auto owner=db.get("chat/"+pid,job.value("messageId").toString());
    require(SourceScope::readCurrent(cert,job.value("turnExecutionContract").toObject(),job,owner,before)&&
        cert.value("ranges")==QJsonObject{{a,toneRange(0,6000)},{b,toneRange(0,6000)}}&&job.value("analysis").toArray().size()==2,"collection excludes hidden asset");
    const auto capture=wire.posts.last();const auto all=capture.context.value("readEvidence").toObject().value("observations").toArray();
    require(all.size()==2&&!containsPrivate(capture.context)&&capture.images.isEmpty()&&!encoded(capture.context).contains(excluded),"collection minimal per-source observations");
    QJsonObject onlyCertain;for(auto v:all){const auto o=v.toObject();require(o.value("modality")=="visual_tone","collection unrelated modality");if(!o.value("uncertain").toBool())onlyCertain=o;}
    require(!onlyCertain.isEmpty(),"collection expected one certain and one conflicting source");
    Loopback::answer(pending,{{"reply","FABRICATED_PROVIDER_CERTAINTY"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",QJsonArray{pickTone(onlyCertain)}}});pending=nullptr;
    waitFor([&]{return terminal(db.get("jobs",id));},"collection terminal");
    const auto done=db.get("jobs",id);
    require(done.value("status")=="awaiting_input"&&done.value("readEvidenceHostAnswer").toBool()&&
        !done.value("reply").toString().contains("FABRICATED_PROVIDER_CERTAINTY")&&db.get("documents",pid)==before&&!db.hasRoundEdits(pid,id),"collection omission cannot claim success");
    std::cerr<<"MEASURED_TONE_PIXEL_AUDIT_ACTUAL PASS\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","1");qputenv("ANTCUT_OBSERVATION_NECESSITY_ENABLE","1");qputenv("ANTCUT_MEASURED_TONE_ENABLE","1");
    try{unitTone();if(app.arguments().contains("--actual"))actualTone();return 0;}
    catch(const std::exception&e){std::cerr<<"measured tone: "<<e.what()<<"\n";return 1;}
}
