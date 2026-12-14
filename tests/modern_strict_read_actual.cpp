// Independent modern wire contract: persisted native evidence and immutable
// public draft must prove each projected observation and terminal state.
// Legacy inquiry/OCR/status regression tests remain unchanged.
#ifdef ANTCUT_MODERN_IMMUTABLE_WIRE
#define main earlier_provider_rebuild_main
#include "provider_rebuild_actual.cpp"
#undef main
#else
#define main earlier_chat_routing_main
#include "chat_routing.cpp"
#undef main
#endif
#include "sourcescopecertificate.h"
#include "media/speechevidence.h"
#include <QCryptographicHash>
#include <iostream>

namespace {
#ifndef ANTCUT_MODERN_IMMUTABLE_WIRE
QString encoded(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
bool terminal(const QJsonObject&j){return QStringList{"completed","awaiting_input","failed","cancelled","paused"}.contains(j["status"].toString());}
#else
// Independent read-only HTTP capture; unlike the older Endpoint, all
// envelope parsing uses const QJsonObject::value() before snapshots.
// Keep its original diagnostic test compiled separately and unchanged.
class Endpoint {
public:
    Loopback wire;QStringList models;QJsonObject lastPlan;int imageCount=0;
    QTcpSocket*pending=nullptr;
    Endpoint(){
        wire.received=[this](const Capture&c,QTcpSocket*s){
            pending=s;models.append("actual-post");lastPlan=c.context;imageCount=c.images.size();
            const auto dir=qEnvironmentVariable("ANTCUT_MODERN_WIRE_CAPTURE");
            require(!dir.isEmpty()&&QDir().mkpath(dir),"immutable wire audit capture directory required");
            const auto prefix=QDir(dir).filePath(QString("post-%1").arg(models.size()));
            QFile raw(prefix+"-raw-http.json"),parsed(prefix+"-context.json");
            const auto context=QJsonDocument(c.context).toJson(QJsonDocument::Indented);
            require(raw.open(QIODevice::WriteOnly)&&raw.write(c.rawBody)==c.rawBody.size()&&
                parsed.open(QIODevice::WriteOnly)&&parsed.write(context)==context.size(),"raw wire capture failed before assertion");
            raw.close();parsed.close();
            const auto keys=c.context.keys();
            const auto value=c.context.value("analysis");
            std::cerr<<"MODERN_IMMUTABLE_WIRE post="<<models.size()<<" keys="<<keys.join(",").toStdString()
                <<" analysis_present="<<c.context.contains("analysis")<<" analysis_null="<<value.isNull()
                <<" analysis_array="<<value.isArray()<<" analysis_rows="<<value.toArray().size()
                <<" raw_sha256="<<QCryptographicHash::hash(c.rawBody,QCryptographicHash::Sha256).toHex().toStdString()<<"\n";
        };
    }
    QString url()const{return wire.url();}
    QJsonObject immutableContext()const{return wire.posts.last().context;}
    void answer(int,int,const QString&response){
        require(pending&&wire.error.isEmpty(),"raw capture failed: "+wire.error);
        Loopback::answer(pending,QJsonDocument::fromJson(response.toUtf8()).object());pending=nullptr;
    }
};
QString firstForbiddenKey(const QJsonValue&v,const QSet<QString>&keys,QString path={}){
    if(v.isObject()){
        const auto o=v.toObject();
        for(auto i=o.constBegin();i!=o.constEnd();++i){
            auto at=path+"/"+i.key();
            if(keys.contains(i.key()))return at;
            const auto sub=firstForbiddenKey(i.value(),keys,at);if(!sub.isEmpty())return sub;
        }
    }else if(v.isArray()){
        const auto a=v.toArray();
        for(qsizetype i=0;i<a.size();++i){
            const auto sub=firstForbiddenKey(a.at(i),keys,path+"/"+QString::number(i));if(!sub.isEmpty())return sub;
        }
    }
    return {};
}
#endif
QJsonArray range(qint64 a,qint64 b){return {QJsonObject{{"startMs",a},{"endMs",b}}};}
void spin(const std::function<bool()>&ready){
    QElapsedTimer t;t.start();
    while(!ready()){
        require(t.elapsed()<120000,"modern strict read actual timeout");
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);
    }
}
QString pinned(const char*pathKey,const char*hashKey){
    const auto path=qEnvironmentVariable(pathKey),expected=qEnvironmentVariable(hashKey).toLower();
    QFile f(path);QCryptographicHash sha(QCryptographicHash::Sha256);
    require(expected.size()==64&&f.open(QIODevice::ReadOnly)&&sha.addData(&f)&&
        QString::fromLatin1(sha.result().toHex())==expected,"hash-pinned generated spoken fixture required: "+QString::fromLatin1(pathKey));
    return path;
}
QString card(const QTemporaryDir&dir,QString name,QString color,QString wav={}){
    const auto out=dir.filePath(name+".mp4");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    QStringList a{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=320x180:r=25:d=6").arg(color)};
    if(!wav.isEmpty())a<<QStringList{"-i",wav,"-map","0:v:0","-map","1:a:0","-c:a","aac"};else a<<"-an";
    a<<QStringList{"-c:v",encoder,"-pix_fmt","yuv420p","-t","6",out};
    require(QProcess::execute("ffmpeg",a)==0,"actual synthetic card encoding failed");
    return out;
}
QJsonObject select(const QJsonObject&r){
    QJsonObject out;for(auto k:{"id","modality","startMs","endMs","literal"})out[k]=r[k];return out;
}
QJsonObject find(const QJsonArray&rows,const QString&modality,bool certain=false){
    for(auto v:rows){const auto r=v.toObject();if(r["modality"]==modality&&(!certain||!r["uncertain"].toBool()))return r;}
    return {};
}
bool matchesCue(const QJsonObject&observation,const QJsonObject&cue){
    return observation["literal"]==cue["text"]&&observation["startMs"]==cue["startMs"]&&observation["endMs"]==cue["endMs"]&&
        !cue["soundLabel"].toBool();
}
struct Pending {QJsonObject job,source;QJsonArray rows;QString pid,id;int beforePosts=0;};
void runModernRead(){
    const auto openingWav=pinned("ANTCUT_READ_QUALITY_SYNTHETIC_WAV","ANTCUT_READ_QUALITY_WAV_SHA256");
    const auto candidateWav=pinned("ANTCUT_READ_WAV_B","ANTCUT_MODERN_UNCERTAIN_WAV_SHA256");
    require(openingWav!=candidateWav,"certain and uncertain fixtures must be independently generated");
    QTemporaryDir scratch;require(scratch.isValid(),"temporary fixture directory unavailable");
    const auto first=card(scratch,"PRIVATE_MODERN_FIRST","yellow",openingWav);
    const auto second=card(scratch,"PRIVATE_MODERN_COLOR_ONLY","blue");
    const auto unused=card(scratch,"PRIVATE_MODERN_UNPLACED","magenta");
    const auto root=scratch.filePath("store");MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
    require(studio.saveConnection({{"id","modern-loopback"},{"kind","api"},{"name","isolated fixture"},
        {"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("actual minimal observation wire");
    studio.importUrls({QUrl::fromLocalFile(first),QUrl::fromLocalFile(second),QUrl::fromLocalFile(unused)});
    spin([&]{return studio.timelineClips().size()==3;});
    const auto seed=db.get("documents",studio.projectId());const auto seedRows=seed["clips"].toArray();
    const auto a=seedRows.at(0).toObject()["assetId"].toString(),b=seedRows.at(1).toObject()["assetId"].toString(),
        hidden=seedRows.at(2).toObject()["assetId"].toString();
    require(!a.isEmpty()&&!b.isEmpty()&&!hidden.isEmpty()&&a!=b&&b!=hidden&&a!=hidden,"synthetic source identities");
    const auto sameFile=[&](const QString&id,const QString&path){
        const auto imported=ReadEvidence::findAsset(seed,id)["path"].toString();
        return !QFileInfo(imported).canonicalFilePath().isEmpty()&&
            QFileInfo(imported).canonicalFilePath()==QFileInfo(path).canonicalFilePath();
    };
    require(sameFile(a,first)&&sameFile(b,second)&&sameFile(hidden,unused),"fixture source order/identity changed");
    auto draft=seed;draft["id"]=newId();draft["revision"]=0;draft["clips"]=QJsonArray{seedRows.at(0),seedRows.at(1)};
    db.saveDocument(draft);const auto pid=draft["id"].toString();studio.openProject(pid);studio.setActiveConnectionId("modern-loopback");
    const auto publicBefore=db.get("documents",pid);
    auto sourceRecord=[&](const QString&pid,const QString&prompt,const QString&aid,const QJsonArray&r,bool speech,bool visual){
        const int posts=ep.models.size();
        QSet<QString> prior;for(auto v:db.list("jobs"))prior.insert(v.toObject()["id"].toString());
        require(studio.send(prompt),studio.error());QString id;
        spin([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["scope"]==pid&&j["prompt"]==prompt&&!prior.contains(j["id"].toString()))id=j["id"].toString();}
            return !id.isEmpty();});
        spin([&]{return ep.pending||terminal(db.get("jobs",id));});
        const auto j=db.get("jobs",id),turn=j["turnExecutionContract"].toObject(),cert=j["sourceScopeCertificate"].toObject();
        require(ep.pending&&ep.models.size()==posts+1,"exactly one evidence-selection POST missing: "+j["reply"].toString()+" "+j["error"].toString());
        require(turn["kind"]=="source_read"&&cert["kind"]=="read"&&cert["ranges"]==QJsonObject{{aid,r}}&&
            !j["typedIntentKey"].isString()&&!j["scopeAtSend"].isObject()&&!j["providerWholeScopeAtSend"].isObject()&&
            j["creativeIntentKey"].isString()&&j["creativeDraft"].toBool(),"multiple or unbound authority routes");
        const auto owner=db.get("chat/"+pid,j["messageId"].toString());
        require(SourceScope::readCurrent(cert,turn,j,owner,db.get("documents",pid)),"host scope no longer equals actual owner/document");
        const auto refs=j["analysis"].toArray();require(refs.size()==1,"unauthorized material analyzed");
        const auto ref=refs.first().toObject();require(ref["assetId"]==aid&&ref["sourceRanges"]==r,"actual analyzed range escaped the certificate");
        const auto source=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
        require(!source.isEmpty(),"actual persisted analysis missing");
        require((ref["activityFrames"].toInt()>0)==visual,"actual modality decode mismatch");
        if(speech)require(SpeechEvidence::current(source["audio"].toObject()),"actual local speech evidence not current");
        else require(source["audio"].toObject()["speech"].toArray().isEmpty(),"unexpected original sound read");
        if(visual)require(source["readScopedLocalVisual"].toBool()&&!source["segments"].toArray().isEmpty()&&VisualTextEvidence::current(source),
            "actual visual evidence not current");
        else require(source["readSpeechOnly"].toBool()&&source["segments"].toArray().isEmpty(),"speech-only query decoded frames");
#ifdef ANTCUT_MODERN_IMMUTABLE_WIRE
        require(ep.wire.error.isEmpty(),"immutable wire capture failed: "+ep.wire.error);
        const auto immutable=ep.immutableContext();
        const auto catalog=j["readEvidenceCatalog"].toObject(),wire=immutable.value("readEvidence").toObject();
#else
        const auto catalog=j["readEvidenceCatalog"].toObject(),wire=ep.lastPlan["readEvidence"].toObject();
#endif
        require(catalog["version"]==1&&catalog["turnId"]==j["messageId"]&&
            catalog["scopeHash"]==ScopeEvidence::snapshotHash(cert["readScope"].toObject()),"stored evidence catalog not bound to turn");
        const auto proofs=catalog["proofs"].toArray();require(proofs.size()==1,"catalog proof count mismatch");
        const auto proof=proofs.first().toObject();
        require(proof["assetId"]==aid&&proof["sourceRanges"]==r&&proof["ref"]==ref["ref"]&&
            proof["recordHash"]==ScopeEvidence::snapshotHash(source)&&proof["sourceDigest"].toString().size()==64,
            "catalog proof not bound to actual persisted source bytes/record");
#ifdef ANTCUT_MODERN_IMMUTABLE_WIRE
        require(immutable.value("creativeStudyOnly").toBool()&&immutable.value("sourceStudy").toBool()&&wire["version"]==1&&
            wire["turnId"]==j["messageId"]&&ep.imageCount==0,"provider wire lacks read-only contract");
        const auto body=encoded(immutable);
        const QSet<QString> expectedKeys{"prompt","project","creativeAuthority","creativeStudyOnly","sourceStudy","readEvidence"};
        QSet<QString> seenKeys;for(const auto&key:immutable.keys())seenKeys.insert(key);
        const QSet<QString> forbidden{"analysis","visualTextStudy","visualTextCandidates","sourceProof","sourceDescriptors","assetId",
            "recordHash","sourceRange","sourceRanges","sourceKey","path","filePath","sourcePath","observedFrameSha256",
            "observedFrameCoarseSha256","ocrCandidates","typedIntentContract","history","conversation","memories","apiKey"};
        const auto forbiddenAt=firstForbiddenKey(immutable,forbidden);
        // Document actual key presence/type even if legacy substring
        // checker would only match a benign literal string.
        std::cerr<<"MODERN_WIRE_STRUCTURAL forbidden_key="<<forbiddenAt.toStdString()
            <<" legacy_analysis_substring="<<body.contains("\"analysis\"")<<"\n";
        require(forbiddenAt.isEmpty(),"private/raw JSON key appeared in immutable read wire: "+forbiddenAt);
        require(seenKeys==expectedKeys,"unexpected immutable top-level read wire keys: "+immutable.keys().join(","));
        require(immutable.value("prompt")==prompt&&immutable.value("creativeAuthority")==true,"actual read authority wire mismatch");
#else
        require(ep.lastPlan["creativeStudyOnly"].toBool()&&ep.lastPlan["sourceStudy"].toBool()&&wire["version"]==1&&
            wire["turnId"]==j["messageId"]&&ep.imageCount==0,"provider wire lacks read-only contract");
        const auto body=encoded(ep.lastPlan);
        for(auto key:QStringList{"analysis","visualTextStudy","visualTextCandidates","sourceProof","sourceDescriptors","assetId",
            "recordHash","sourceRange","sourceRanges","sourceKey","path","filePath","sourcePath","observedFrameSha256",
            "observedFrameCoarseSha256","ocrCandidates","typedIntentContract","history","conversation","memories","apiKey"})
            require(!body.contains("\""+key+"\""),"private/raw field appeared in read wire: "+key);
#endif
        require(!body.contains("PRIVATE_MODERN_")&&!body.contains(scratch.path())&&!body.contains(hidden),"source name/path or hidden source identity leaked");
#ifdef ANTCUT_MODERN_IMMUTABLE_WIRE
        const auto project=immutable.value("project").toObject();
#else
        const auto project=ep.lastPlan["project"].toObject();
#endif
        require(project.size()==2&&project.contains("id")&&project.contains("revision"),"read provider exposed unrequested project rows");
        auto rows=wire["observations"].toArray();const auto localRows=catalog["rows"].toArray();
        require(rows.size()==localRows.size(),"wire omitted or added observations");
        QSet<QString> seen;
        for(auto v:rows){
            const auto o=v.toObject();QJsonObject local;
            for(auto lv:localRows)if(lv.toObject()["id"]==o["id"]){require(local.isEmpty(),"duplicate host observation id");local=lv.toObject();}
            require(!local.isEmpty()&&local["assetId"]==aid&&!seen.contains(o["id"].toString()),"wire observation lost authorized source identity");
            seen.insert(o["id"].toString());local.remove("assetId");
            require(o==local,"wire observation not byte-for-field equal to persisted host catalog row");
            const auto window=r.first().toObject();require(o["startMs"].toInteger(-1)>=window["startMs"].toInteger()&&
                o["endMs"].toInteger(-1)<=window["endMs"].toInteger(),"wire observation escaped retained interval");
            const auto modality=o["modality"].toString();
            bool proved=false;
            if(modality=="speech_transcript"||modality=="speech_candidate"){
                require(speech&&!visual,"unexpected mixed modality in independently authorized test");
                const auto audio=source["audio"].toObject();
                const bool candidate=modality=="speech_candidate";
                for(auto cv:audio[candidate?"reviewCandidates":"speech"].toArray()){
                    const auto cue=cv.toObject();
                    if(matchesCue(o,cue)&&(candidate?o["uncertain"].toBool():o["uncertain"]==cue["uncertain"].toBool()))proved=true;
                }
            }else if(modality=="visual_scene"){
                require(visual&&!speech&&o["uncertain"].toBool(),"scene overreported certainty");
                for(auto fv:source["segments"].toArray()){
                    const auto frame=fv.toObject();
#ifdef ANTCUT_MODERN_IMMUTABLE_WIRE
                    // The native tone is a bounded measurement, not a
                    // classifier description or OCR. The independently
                    // generated second fixture is a solid blue card. Do
                    // not use ReadEvidence's producer/current() as oracle:
                    // reconstruct from the actual persisted frame, exact
                    // certified range and actual original source bytes.
                    require(aid==b&&r==range(0,6000),"unexpected scene fixture authority");
#ifdef Q_OS_WIN
                    require(source.value("source")=="FFmpeg + SqueezeNet + Tesseract","not the bundled local Windows observer");
#else
                    require(source.value("source")=="Apple Vision · 本地抽帧","not the local Apple observer");
#endif
                    require(source.value("readScopedLocalVisual").toBool()&&
                        source.value("nativeVisualEvidenceVersion")==1&&source.value("nativeVisualRanges")==r,
                        "scene tone lacks exact native scope provenance");
                    QFile imageSource(second); QCryptographicHash sourceSha(QCryptographicHash::Sha256);
                    require(imageSource.open(QIODevice::ReadOnly)&&sourceSha.addData(&imageSource)&&
                        QString::fromLatin1(sourceSha.result().toHex())==proof.value("sourceDigest")&&
                        proof.value("sourceDigest")==ref.value("contentId"),
                        "native scene proof did not bind the actual synthetic source bytes");
                    const auto start=frame.value("startMs").toInteger(-1),end=frame.value("endMs").toInteger(-1),
                        sample=frame.value("sampleMs").toInteger(-1);
                    require(0<=start&&start<=sample&&sample<end&&end<=6000&&
                        frame.value("visualProvider").toString().isEmpty(),
                        "native scene frame escaped authority or was provider-enriched");
                    require(frame.value("tone")==QStringLiteral("蓝色"),"native measured color disagrees with independent solid-blue fixture");
                    require(frame.value("ocr").toArray().isEmpty(),
                        "blank solid blue fixture acquired verified text");
                    const auto description=frame.value("description").toString().trimmed();
                    auto measured=QStringLiteral("本机抽帧平均色调：蓝色");
                    if(!description.isEmpty()&&description.size()<=400)
                        measured+=QStringLiteral("；画面描述（不确定）：")+description;
                    if(o.value("startMs")==sample&&o.value("endMs")==sample&&
                        o.value("literal")==measured&&o.value("uncertain")==true)proved=true;
#else
                    if(o["startMs"]==frame["sampleMs"]&&o["endMs"]==frame["sampleMs"]&&o["literal"]==frame["description"])proved=true;
#endif
                }
            }
            require(proved,"projected observation cannot be reconstructed from actual persisted native evidence");
        }
        return Pending{j,source,rows,pid,id,posts};
    };
    auto finish=[&](const Pending&p,QJsonArray selected,const QString&expected,const QJsonObject&before,
                    QString literal={},QString boundedInterval={}){
        const QJsonObject response{{"reply","FABRICATED_PROVIDER_CERTAINTY"},{"commands",QJsonArray{}},
            {"readOnlyDisposition",selected.isEmpty()?"clarify":"answer"},{"readEvidenceSelections",selected}};
        ep.answer(5,0,encoded(response));spin([&]{return terminal(db.get("jobs",p.id));});
        const auto done=db.get("jobs",p.id);const auto reply=done["reply"].toString();
        require(done["status"]==expected&&done["readEvidenceHostAnswer"].toBool()&&db.applied("dialogue-terminal/"+p.id)&&
            !reply.contains("FABRICATED_PROVIDER_CERTAINTY")&&!reply.isEmpty()&&(literal.isEmpty()||reply.contains(literal))&&
            (boundedInterval.isEmpty()||reply.contains(boundedInterval)),"host terminal did not report verified selection/uncertainty: "+reply);
        require(db.get("documents",p.pid)==before&&!db.hasRoundEdits(p.pid,p.id)&&!done["savedTimelineEdit"].toBool()&&
            !done["typedPendingProposalId"].isString()&&!done["timelineRebuildPublished"].toBool()&&
            db.get("creativePublicationReceipts",p.id).isEmpty()&&done["commands"].toArray().isEmpty()&&
            done["outputPath"].toString().isEmpty()&&!done["wantsExport"].toBool()&&ep.models.size()==p.beforePosts+1,
            "read created a write, receipt, export or second provider request");
        int messages=0;for(auto v:db.list("chat/"+p.pid))if(v.toObject()["role"]=="assistant"&&v.toObject()["jobId"]==p.id)++messages;
        require(messages==1,"actual read did not produce exactly one terminal response");
        return done;
    };

    // Natural opening: unique first source only, hidden original never
    // contributes. Fixture should be short and clear enough for a direct
    // certain utterance; a different recognition is a real quality failure.
    auto p=sourceRecord(pid,"开头几秒口播的原话是什么？",a,range(0,3000),true,false);
    auto spoken=find(p.rows,"speech_transcript",true);
    require(!spoken.isEmpty(),"no certain actual opening utterance");
    for(auto v:p.rows){
        const auto other=v.toObject();if(other["id"]==spoken["id"])continue;
        require(!(other["uncertain"].toBool()&&other["startMs"].toInteger()<spoken["endMs"].toInteger()&&
            other["endMs"].toInteger()>spoken["startMs"].toInteger()&&other["literal"]!=spoken["literal"]),
            "opening fixture has an unresolved competing actual cue; cannot claim positive completion");
    }
    finish(p,{select(spoken)},"completed",publicBefore,spoken["literal"].toString(),"0–3000 ms");
    std::cerr<<"MODERN_STRICT_OPENING actual speech-only one source certain complete\n";

    // Color-only actual frame observation is adequate to report a qualified
    // color, but cannot be reinterpreted as displayed text.
    p=sourceRecord(pid,"第二个视频的画面是什么颜色？",b,range(0,6000),false,true);
    auto scene=find(p.rows,"visual_scene");
    require(!scene.isEmpty()&&scene["literal"].toString().contains("蓝"),"actual color observation missing");
    finish(p,{select(scene)},"awaiting_input",publicBefore,scene["literal"].toString());
    p=sourceRecord(pid,"第二个视频的屏幕上写着什么？",b,range(0,6000),false,true);
    require(p.rows.isEmpty(),"color-only source generated literal evidence");
    const auto forged=QJsonObject{{"id","O999"},{"modality","visual_ocr"},{"startMs",0},{"endMs",0},{"literal","INVENTED_LABEL"}};
    const auto noText=finish(p,{forged},"awaiting_input",publicBefore);
    require(!noText["reply"].toString().contains("INVENTED_LABEL"),"color-only scene authorized invented text");
    std::cerr<<"MODERN_STRICT_COLOR_ONLY actual frame yes, text claim rejected\n";

    // Independent actual audio-only source, using the previously qualified
    // synthetic uncertain speech fixture. Select a real competing candidate,
    // not a fake record; this is useful evidence but not a certain answer.
    studio.newProject("independent actual uncertain spoken candidate");studio.importUrls({QUrl::fromLocalFile(candidateWav)});
    const auto audioPid=studio.projectId();spin([&]{return db.get("documents",audioPid)["assets"].toArray().size()==1;});
    auto audioDoc=db.get("documents",audioPid);const auto audioAsset=audioDoc["assets"].toArray().first().toObject();
    const auto audioAid=audioAsset["id"].toString();
    const auto duration=audioAsset["durationMs"].toInteger(-1);
    require(!audioAid.isEmpty()&&duration>0,"audio fixture source duration");
    if(audioDoc["clips"].toArray().isEmpty()){
        audioDoc["clips"]=QJsonArray{QJsonObject{{"id",newId()},{"assetId",audioAid},{"track","audio"},{"startMs",0},
            {"durationMs",duration},{"inMs",0},{"sourceDurationMs",duration}}};
        db.saveDocument(audioDoc);studio.openProject(audioPid);
    }
    studio.setActiveConnectionId("modern-loopback");const auto audioBefore=db.get("documents",audioPid);
    const auto audioRows=audioBefore["clips"].toArray();require(audioRows.size()==1,"audio fixture must be independently placed");
    const auto audioRow=audioRows.first().toObject();const auto in=audioRow["inMs"].toInteger(-1),span=audioRow["sourceDurationMs"].toInteger(audioRow["durationMs"].toInteger());
    require(in>=0&&span>0&&in+span<=duration,"audio fixture retained interval invalid");
    p=sourceRecord(audioPid,"这条音频里的实际台词是什么？",audioAid,range(in,in+span),true,false);
    const auto alternative=find(p.rows,"speech_candidate");
    require(!alternative.isEmpty()&&alternative["uncertain"].toBool(),"independent actual ASR candidate missing");
    const auto uncertain=finish(p,{select(alternative)},"awaiting_input",audioBefore,alternative["literal"].toString());
    require(uncertain["reply"].toString().contains("不确定")&&db.get("documents",pid)==publicBefore,"uncertain actual cue lost label or changed another project");
    std::cerr<<"MODERN_STRICT_CANDIDATE actual uncertain speech retained, not completed\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{runModernRead();return 0;}
    catch(const std::exception&e){std::cerr<<"modern strict read actual: "<<e.what()<<"\n";return 1;}
}
