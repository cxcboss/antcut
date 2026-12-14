// Real native ordinary source composition, derived-command guards, and
// independent actual visual/local-fact review. Only synthetic fixtures.
#define main previous_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include <QPainter>
#include <QFont>
namespace {
bool capabilityProbe(const Capture&c,QTcpSocket*s){
    if(c.system!="Answer in plain English.")return false;
    require(c.images.size()==1&&c.images.first().size()==QSize(120,60),"actual helper capability probe");
    QStringList colors;auto image=c.images.first();
    for(int k=0;k<3;++k){const auto x=image.pixelColor(20+k*40,30);
        if(x.red()>150&&x.green()>150&&x.blue()<70)colors<<"yellow";
        else if(x.red()>x.green()+40&&x.red()>x.blue()+40)colors<<"red";
        else if(x.green()>x.red()+40&&x.green()>x.blue()+40)colors<<"green";
        else if(x.blue()>x.red()+40&&x.blue()>x.green()+40)colors<<"blue";
        else require(false,"actual probe pixel");}
    require(QSet<QString>(colors.begin(),colors.end()).size()==3,"actual probe bands differ");
    Loopback::replyObject(s,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content",colors.join(", ")}}}}}}});return true;
}
QString color(const QImage&img){
    if(colorFraction(img,true)>.65)return "OBSERVED_BLUE";
    if(colorFraction(img,false)>.65)return "OBSERVED_RED";
    throw std::runtime_error("not an actual authorized original color");
}
QString wireEvidenceHash(const Capture&c){
    QJsonObject evidence{{"timeline",c.context.value("timeline")},{"available",c.context.value("availableSourceObservations")},
        {"frameTimesMs",c.context.value("frameTimesMs")},{"factReview",c.context.value("factReview")},
        {"wholeSlotReview",c.context.value("wholeSlotReview")}};
    QJsonArray hashes;const auto body=QJsonDocument::fromJson(c.rawBody).object();
    for(auto v:body.value("messages").toArray()){
        const auto m=v.toObject();if(m.value("role")!="user")continue;
        for(auto x:m.value("content").toArray()){
            const auto part=x.toObject();if(part.value("type")!="image_url")continue;
            const auto url=part.value("image_url").toObject().value("url").toString().toLatin1();
            const auto bytes=QByteArray::fromBase64(url.mid(url.indexOf(',')+1));
            if(!bytes.isEmpty())hashes.append(QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()));
        }
    }
    if(!hashes.isEmpty())evidence["imageHashes"]=hashes;return ScopeEvidence::snapshotHash(evidence);
}
void saveCapture(const QString&name,const QByteArray&bytes){
    const auto root=qEnvironmentVariable("ANTCUT_WHOLE_AST_CAPTURE");if(root.isEmpty())return;
    QDir().mkpath(root);QFile f(QDir(root).filePath(name));require(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size(),"synthetic capture");
}
QString fileSha(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"actual source bytes");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"actual source SHA");return QString::fromLatin1(h.result().toHex());}
void checkOrderedMp4(const QString&path,bool redFirst,int minPixels=220){
    QProcess p;p.start("ffmpeg",{"-nostdin","-v","error","-i",path,"-vf","scale=16:16,format=rgb24","-f","rawvideo","-threads","1","-"});
    require(p.waitForFinished(30000)&&p.exitCode()==0,"native ordered MP4 decode");
    const auto data=p.readAllStandardOutput();constexpr int bytes=16*16*3;
    const int frames=int(data.size()/bytes);require(frames>=73&&frames<=77&&data.size()%bytes==0,"actual 3s video length");
    for(int k:{10,55}){
        int red=0,blue=0;const auto begin=k*bytes;
        for(int i=begin;i<begin+bytes;i+=3){const auto r=uchar(data[i]),g=uchar(data[i+1]),b=uchar(data[i+2]);
            if(r>g+35&&r>b+45)++red;if(b>g+35&&b>r+45)++blue;}
        require((k==10?redFirst:!redFirst)?red>minPixels:blue>minPixels,"actual rendered source order differs");
    }
    std::cerr<<"WHOLE_AST_MP4 frames="<<frames<<" actual_expected_order=1\n";
}
void run(bool visual,bool negatives){
    QTemporaryDir tmp;require(tmp.isValid(),"private actual fixture");
    const auto red=video(tmp,"PRIVACY_RED.mp4","red"),blue=video(tmp,"PRIVACY_BLUE.mp4","blue"),peer=video(tmp,"PRIVACY_PEER.mp4","green");
    MediaEngine media;Studio studio(tmp.filePath("store"),&media);Store db(tmp.filePath("store"));Loopback endpoint;
    QVariantMap connection{{"id","ast-provider"},{"name","synthetic"},{"kind","api"},{"model",visual?"mimo-fixture":"mimo-text-fixture"},
        {"vision",visual},{"visionAuto",visual},{"endpoint",endpoint.url()}};
    connection["visionModel"]=visual?QString("mimo-fixture"):QString();
    require(studio.saveConnection(connection),studio.error());
    if(!visual){const auto stored=db.get("connections","ast-provider");
        require(stored.value("vision")==false&&stored.value("visionAuto")==false&&stored.value("visionModel").toString().isEmpty(),
            "actual saved text-only connection disables automatic capability upgrade");}
    studio.newProject("PRIVACY_PEER_PROJECT");const auto peerPid=studio.projectId();studio.importUrls({QUrl::fromLocalFile(peer)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();},"actual peer import");
    const auto peerDoc=db.get("documents",peerPid);
    const auto peerAsset=peerDoc.value("assets").toArray().first().toObject().value("id").toString();
    studio.newProject("Current synthetic whole AST");const auto pid=studio.projectId();studio.setActiveConnectionId("ast-provider");
    studio.importBinUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
    waitFor([&]{return studio.assets().size()==2&&!studio.busy();},"actual current originals");
    const auto baseline=db.get("documents",pid);
    require(baseline.value("clips").toArray().isEmpty(),"fixture must not implicitly clear current timeline");
    QJsonObject files;QJsonArray order;
    for(auto v:baseline.value("assets").toArray()){const auto a=v.toObject();const auto id=a.value("id").toString();
        files[id]=QFileInfo(a.value("path").toString()).canonicalFilePath();order.append(id);}
    bool redFirst=files.value(order.first().toString()).toString()==QFileInfo(red).canonicalFilePath();
    QJsonObject fileHashes;for(auto it=files.constBegin();it!=files.constEnd();++it)fileHashes[it.key()]=fileSha(it.value().toString());
    const auto intact=[&]{
        require(ScopeEvidence::snapshotHash(db.get("documents",peerPid))==ScopeEvidence::snapshotHash(peerDoc),"peer project unchanged");
        for(auto it=files.constBegin();it!=files.constEnd();++it)require(fileHashes.value(it.key())==fileSha(it.value().toString()),"source SHA unchanged");
    };
    auto task=[&](QString artifact,QString wrong={},bool appearance=false){
        const QString owner="把这些素材里最清楚的片段剪成一条3秒的"+artifact+"，每个素材选一段，每段1.5秒，按素材导入顺序排列，不加字幕，配乐、转场，"+
            (appearance?QString("统一色调，"):QString())+"完成后保存草稿。";
        require(ProviderWholeScope::purpose(owner).valid(),"independent compound current purpose");
        const auto before=db.get("documents",pid);const auto hash=ScopeEvidence::snapshotHash(before);
        int plan=0,verify=0,reviews=0,sourceImages=0;QString actualReviewHash;
        const auto capturePrefix=QString(visual?"visual-":"facts-")+artifact;
        endpoint.error.clear();
        endpoint.received=[&](const Capture&c,QTcpSocket*s){
            if(c.system=="Answer in plain English."){require(visual,"text-only connection must not probe external images");if(capabilityProbe(c,s))return;}
            saveCapture(capturePrefix+"-post-"+QString::number(endpoint.posts.size())+".json",c.rawBody);
            require(!containsPrivate(c.context)&&!encoded(c.context).contains("providerWholeScopeAtSend"),"raw unrelated source context");
            if(c.context.value("prompt").isString()){
                require(c.context.value("prompt")==owner&&c.context.value("project").toObject().value("id")==pid,"actual current owner/project");
                if(c.context.value("executionMode")=="verify"){
                    ++verify;Loopback::answer(s,{{"reply","已核对实际成片"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","实际成片时序已核对"}}}});return;
                }
                if(wrong=="semantic-reject"&&c.context.value("reviewRevision").isObject()){
                    Loopback::answer(s,{{"reply","实际观察不足，请补充可核对的片段？"},{"commands",QJsonArray{}}});return;
                }
                ++plan;const auto targets=c.context.value("editingTargets").toObject();
                require(targets.value("sourceOrder")==order&&targets.value("requiredSources")==order&&targets.value("draftOnly")==true&&
                    targets.value("shotDuration").toObject().value("minMs")==1500&&targets.value("shotDuration").toObject().value("maxMs")==1500&&
                    targets.value("minimumPictureMs")==3000&&targets.value("maximumPictureMs")==3000&&
                    targets.value("perSourceCount").toObject().value("min")==1,"actual provider lacked host typed constraints");
                const auto refs=c.context.value("analysis").toArray();require(refs.size()==2,"only actual current originals observed");
                QJsonArray segments;
                for(auto id:order){
                    qint64 at=-1;
                    for(auto v:refs){
                        const auto r=v.toObject();if(r.value("assetId")!=id)continue;
                        require(r.value("sourceRanges")==QJsonArray{QJsonObject{{"startMs",0},{"endMs",3000}}},"actual authorized interval");
                        const auto a=r.value("analysis").toObject();
                        for(auto f:a.value("segments").toArray()){
                            const auto frame=f.toObject();
                            if(visual?!frame.value("description").toString().isEmpty():!ProviderRequest::wholeFrameFact(frame,a).isEmpty()){
                                at=frame.value("sampleMs").toInteger(-1);break;}
                        }
                    }
                    require(at>=0,"no actual native source sample for selected source");
                    const auto in=qBound<qint64>(qint64(0),at-750,qint64(1500));
                    segments.append(QJsonObject{{"assetId",id},{"inMs",in},{"durationMs",1500}});
                }
                if(wrong=="short"){auto a=segments.first().toObject(),b=segments.last().toObject();a["durationMs"]=1000;b["durationMs"]=2000;a["inMs"]=0;b["inMs"]=0;segments=QJsonArray{a,b};}
                if(wrong=="order")segments=QJsonArray{segments.last(),segments.first()};
                if(wrong=="source"){auto b=segments.last().toObject();b["assetId"]=peerAsset;segments[1]=b;}
                if(wrong=="count"){auto a=segments.first().toObject();a["inMs"]=0;a["durationMs"]=3000;segments=QJsonArray{a};}
                QJsonArray commands{QJsonObject{{"type","assembleVideo"},{"segments",segments}}};
                if(wrong=="caption")commands.append(QJsonObject{{"type","subtitle"},{"text","forbidden"},{"startMs",0},{"durationMs",800}});
                if(wrong=="derived")commands.append(QJsonObject{{"type","alignMusicBeats"}});
                Loopback::answer(s,{{"reply","按实际源和明确约束剪辑"},{"commands",commands}});return;
            }
            if(c.context.value("timeline").isObject()&&c.context.value("technicalReview").isObject()){
                ++reviews;
                const auto clips=c.context.value("timeline").toObject().value("timeline").toArray();
                require(clips.size()==2,"independent review needs actual two selected native clips");
                for(int k=0;k<2;++k){
                    const auto row=clips.at(k).toObject();
                    require(row.value("assetId")==order.at(k)&&row.value("durationMs")==1500,"actual review selection/order/time differs");
                    if(!visual)require(!row.value("sourceDescription").toString().isEmpty()&&!row.value("sourceSampleTimesMs").toArray().isEmpty(),
                        "text review lacks bounded actual local observation");
                }
                require(visual?!c.images.isEmpty():c.images.isEmpty(),"actual independent review modality");
                if(!visual){
                    const auto contract=c.context.value("factReview").toObject();
                    require(contract.value("version")==1&&contract.value("kind")=="currentSelectedSourceFacts"&&
                        contract.value("selectedClipIds").toArray().size()==2&&c.system.contains("事实不足"),
                        "text reviewer must actually receive versioned factual semantic boundary");
                }
                actualReviewHash=wireEvidenceHash(c);
                const bool approved=wrong!="semantic-reject";
                Loopback::answer(s,{{"approved",approved},{"summary",approved?"实际选段和顺序符合要求":"实际选材不符合语义要求"},
                    {"fix",approved?"":"请补充能核对实际选材的当前原片观察"}});return;
            }
            require(visual&&!c.images.isEmpty(),"text-only connection must not upload actual source frames");
            QJsonArray d;for(const auto&img:c.images){d.append(color(img));++sourceImages;}
            Loopback::answer(s,{{"descriptions",d}});
        };
        require(studio.send(owner),studio.error());
        waitFor([&]{return !endpoint.error.isEmpty()||terminal(jobFor(db,pid,owner));},"actual whole AST terminal",120000);
        require(endpoint.error.isEmpty(),endpoint.error);
        const auto job=jobFor(db,pid,owner),actual=db.get("documents",pid);
        saveCapture(capturePrefix+"-job.json",QJsonDocument(job).toJson(QJsonDocument::Indented));
        intact();
        if(!wrong.isEmpty()&&wrong!="semantic-reject"){
            require(job.value("status")!="completed"&&ScopeEvidence::snapshotHash(actual)==hash&&!db.hasRoundEdits(pid,job.value("id").toString()),
                "invalid actual candidate modified the public draft");
            std::cerr<<"WHOLE_AST_NEG "<<wrong.toStdString()<<" plan="<<plan<<" public_unchanged=1\n";return;
        }
        if(wrong=="semantic-reject"){
            require(job.value("status")!="completed"&&reviews>=1&&!job.value("providerWholeReviewReceipt").isObject()&&
                job.value("outcomeNotVerified").toBool()&&job.value("outcomePartial").toBool()&&
                db.hasRoundEdits(pid,job.value("id").toString())&&!job.value("wantsExport").toBool(),"actual rejected review must not complete/export");
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"rejected semantic round can be undone");
            intact();std::cerr<<"WHOLE_AST_SEMANTIC_REJECT actual_partial_not_completed=1 round_undo=1\n";return;
        }
        require(job.value("status")=="completed",QString("actual whole AST failed: ")+job.value("error").toString());
        require(plan==1&&verify>=1&&reviews>=1&&job.value("providerWholeScopeAtSend").isObject()&&!job.value("timelineRebuildTarget").isString(),"actual ordinary whole execution/verify/review");
        const auto receipt=job.value("providerWholeReviewReceipt").toObject();
        require(receipt.value("mode")==QString(visual?"visual":"facts")&&receipt.value("snapshotHash")==ScopeEvidence::snapshotHash(actual)&&
            receipt.value("evidenceHash").toString().size()==64&&receipt.value("evidenceHash")==actualReviewHash,
            "independent current review receipt must match actual provider wire evidence");
        require(db.hasRoundEdits(pid,job.value("id").toString()),"actual durable current native round");
        for(auto v:job.value("analysis").toArray()){const auto ref=v.toObject();const auto aid=ref.value("assetId").toString();
            require(files.contains(aid)&&ref.value("contentId")==fileSha(files.value(aid).toString()),"actual source SHA");}
        if(appearance){bool seen=false;for(auto v:job.value("commands").toArray())seen|=v.toObject().value("type")=="unifyPicture";
            require(seen,"explicit native appearance command not preserved");}
        const auto path=tmp.filePath(artifact+".mp4");studio.exportTo(QUrl::fromLocalFile(path));
        waitFor([&]{return QFileInfo(path).size()>0&&!media.exporting();},"actual MP4");checkOrderedMp4(path,redFirst);
        const auto capture=qEnvironmentVariable("ANTCUT_WHOLE_AST_CAPTURE");
        if(!capture.isEmpty())require(QFile::copy(path,QDir(capture).filePath(capturePrefix+".mp4")),"actual MP4 evidence capture");
        studio.undoRound();const auto restored=db.get("documents",pid);
        require(ScopeEvidence::semanticHash(restored)==ScopeEvidence::semanticHash(before),"one actual native round undo restores complete editing-relevant document");
        intact();saveCapture(capturePrefix+"-restored.json",QJsonDocument(restored).toJson(QJsonDocument::Indented));
        std::cerr<<"WHOLE_AST_ACTUAL "<<(visual?"visual":"facts")<<" source_images="<<sourceImages<<" plan="<<plan<<" verify="<<verify<<" review="<<reviews<<" appearance="<<appearance<<" undo=1\n";
    };
    task("活动纪念",{},visual);
    if(negatives){
        task("生活回顾","short");task("日常记录","order");task("出行纪念","source");
        task("聚会回顾","count");task("活动作品","caption");task("素材记录","derived");
        const QString invalid="把这些素材剪成一条活动纪念，每段3到1秒。";
        const auto before=ScopeEvidence::snapshotHash(db.get("documents",pid));const auto posts=endpoint.posts.size();
        endpoint.received=[&](const Capture&,QTcpSocket*s){Loopback::answer(s,{{"reply","不应发送"},{"commands",QJsonArray{}}});};
        require(studio.send(invalid),studio.error());waitFor([&]{return terminal(jobFor(db,pid,invalid));},"actual conflicting constraint");
        require(jobFor(db,pid,invalid).value("status")=="awaiting_input"&&endpoint.posts.size()==posts&&
            ScopeEvidence::snapshotHash(db.get("documents",pid))==before,"actual malformed whole must clarify locally");
        std::cerr<<"WHOLE_AST_MALFORMED provider_posts=0 public_unchanged=1\n";
    }else task("真实片段回顾","semantic-reject");
}
QString slotColor(const QImage&img){
    require(!img.isNull(),"actual slot image");
    if(colorFraction(img,true)>.6)return "蓝";
    if(colorFraction(img,false)>.6)return "红";
    int green=0,total=0;
    for(int y=3;y<img.height();y+=6)for(int x=3;x<img.width();x+=6){const auto c=img.pixelColor(x,y);++total;if(c.green()>c.red()+35&&c.green()>c.blue()+35)++green;}
    require(total>0&&double(green)/total>.6,"actual slot source color not observed");return "绿";
}
QString textSlotVideo(const QTemporaryDir&tmp,const QString&name,const QString&label,const QColor&bg){
    QImage card(320,180,QImage::Format_RGB32);card.fill(bg);
    QPainter p(&card);QFont font("Arial");font.setBold(true);font.setPixelSize(56);p.setFont(font);
    // OCR must come from real readable pixels, not a provider assertion.
    // A high-contrast sign occupies less than a third of the actual color
    // field; the native measured dominant color must still be observable.
    const QRect sign(12,57,296,66);p.fillRect(sign,Qt::white);p.setPen(Qt::black);
    p.drawText(sign,Qt::AlignCenter,label);p.end();
    const auto png=tmp.filePath(name+".png"),out=tmp.filePath(name+".mp4");require(card.save(png),"synthetic OCR frame");
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-loop","1","-i",png,"-r","25","-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",out})==0,"synthetic OCR source video");
    return out;
}
void runSlots(bool visual,bool missingText=false,bool highOCR=false){
    const bool toneOnly=!visual&&!missingText&&!highOCR;
    QTemporaryDir tmp;require(tmp.isValid(),"slot fixture directory");
    const auto red=(visual||!highOCR)?video(tmp,"PRIVACY_SLOT_A.mp4","red"):textSlotVideo(tmp,"PRIVACY_SLOT_A","ALPHA",QColor("#b40000"));
    const auto blue=(visual||!highOCR)?video(tmp,"PRIVACY_SLOT_B.mp4","blue"):textSlotVideo(tmp,"PRIVACY_SLOT_B","BRAVO",QColor("#0000b4"));
    const auto green=(visual||!highOCR)?video(tmp,"PRIVACY_SLOT_C.mp4","green"):textSlotVideo(tmp,"PRIVACY_SLOT_C","CHARLIE",QColor("#006000"));
    const auto peer=video(tmp,"PRIVACY_SLOT_PEER.mp4","yellow");
    MediaEngine media;Studio studio(tmp.filePath("store"),&media);Store db(tmp.filePath("store"));Loopback endpoint;
    require(studio.saveConnection({{"id","slot-provider"},{"name","synthetic"},{"kind","api"},{"model",visual?"slot-vision":"slot-text"},
        {"vision",visual},{"visionAuto",false},{"visionModel",visual?"slot-vision":""},{"endpoint",endpoint.url()}}),studio.error());
    studio.newProject("PRIVACY_SLOT_PEER_PROJECT");const auto peerPid=studio.projectId();studio.importUrls({QUrl::fromLocalFile(peer)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();},"slot peer import");const auto peerDoc=db.get("documents",peerPid);
    const auto peerAsset=peerDoc.value("assets").toArray().first().toObject().value("id").toString();
    studio.newProject("Current synthetic slots");const auto pid=studio.projectId();studio.setActiveConnectionId("slot-provider");
    studio.importBinUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green)});
    waitFor([&]{return studio.assets().size()==3&&!studio.busy();},"slot current originals");const auto baseline=db.get("documents",pid);
    QJsonObject files,sha;for(auto v:baseline.value("assets").toArray()){const auto a=v.toObject();const auto id=a.value("id").toString(),path=a.value("path").toString();files[id]=path;sha[id]=fileSha(path);}
    const auto intact=[&]{
        require(ScopeEvidence::snapshotHash(db.get("documents",peerPid))==ScopeEvidence::snapshotHash(peerDoc),"slot peer unchanged");
        for(auto it=files.constBegin();it!=files.constEnd();++it)require(sha.value(it.key())==fileSha(it.value().toString()),"slot source SHA unchanged");
    };
    auto task=[&](QString name,QString mode={},bool openSemantic=false,bool ambiguous=false){
        const QString first=(visual||toneOnly)?(openSemantic&&visual?"红色背景":"红"):QString("ALPHA"),
            second=(visual||toneOnly)?(openSemantic&&visual?"蓝色背景":"蓝"):QString("BRAVO");
        const QString property=(visual&&!openSemantic)||toneOnly?"主色":"画面内容";
        const QString owner="根据本项目素材的"+property+"重新剪成一条"+name+"，选取"+first+"和"+second+"各1.5秒，"+
            (ambiguous?QString():second+QString("前")+first+QString("后，"))+"不加字幕、配乐和转场，完成。";
        const auto parsed=ProviderWholeScope::purpose(owner);
        require(parsed.valid()&&parsed.constraints.value("semanticSlots").toArray().size()==2&&
            !parsed.constraints.contains("coverage"),"slot actual independent owner structure");
        const auto before=db.get("documents",pid);int plan=0,review=0,sourceImages=0;QString reviewHash;QJsonArray matched;
        endpoint.error.clear();
        const auto sourceSubject=[&](QString text)->QString{
            if(visual){if(text=="红")return first;if(text=="蓝")return second;if(text=="绿")return "绿";}
            else if(toneOnly){
                if(text=="暖红色"||text.contains("本机测得画面主色调：暖红色"))return first;
                if(text=="蓝色"||text.contains("本机测得画面主色调：蓝色"))return second;
                if(text=="绿色"||text.contains("本机测得画面主色调：绿色"))return "绿";
            }else{if(text.contains("ALPHA"))return first;if(text.contains("BRAVO"))return second;if(text.contains("CHARLIE"))return "CHARLIE";}
            return {};
        };
        endpoint.received=[&](const Capture&c,QTcpSocket*s){
            saveCapture((visual?"slot-visual-":"slot-facts-")+name+"-post-"+QString::number(endpoint.posts.size())+".json",c.rawBody);
            require(!containsPrivate(c.context)&&!encoded(c.context).contains(peerAsset),"slot cross-project/path/private outbound");
            if(c.context.value("prompt").isString()){
                require(c.context.value("prompt")==owner,"slot actual current owner");
                if(c.context.value("executionMode")=="verify"){
                    Loopback::answer(s,{{"reply","已核对实际成片"},{"commands",QJsonArray{}},{"completionCheck",QJsonObject{{"status","passed"},{"summary","实际时序已核对"}}}});return;}
                if(c.context.value("reviewRevision").isObject()){
                    Loopback::answer(s,{{"reply","真实选材待核对，请补充实际观察？"},{"commands",QJsonArray{}}});return;}
                ++plan;const auto target=c.context.value("editingTargets").toObject();
                require(target.value("semanticSlots")==parsed.constraints.value("semanticSlots")&&target.value("shotCount").toObject().value("min")==2&&
                    target.value("sourceDuration").toObject().value("minMs")==1500&&!target.contains("requiredSources")&&
                    target.value("draftOnly").toBool(),"slot native purpose on actual provider wire");
                require(ambiguous?!target.contains("slotOrder"):target.value("slotOrder")==QJsonArray{"slot-2","slot-1"},"slot graph outbound");
                const auto refs=c.context.value("analysis").toArray();require(refs.size()==3,"current actual three original observations only");
                QMap<QString,QJsonObject> observed;
                for(auto v:refs){const auto r=v.toObject(),a=r.value("analysis").toObject();
                    require(files.contains(r.value("assetId").toString())&&r.value("sourceRanges")==QJsonArray{QJsonObject{{"startMs",0},{"endMs",3000}}},"actual slot source authorized range");
                    for(auto z:a.value("segments").toArray()){
                        const auto f=z.toObject();QString subject;
                        if(visual)subject=sourceSubject(f.value("description").toString());
                        else if(toneOnly){
                            require(f.value("ocr").toArray().isEmpty(),"tone-only fixture must not claim OCR");
                            subject=sourceSubject(f.value("tone").toString());
                        }else{
                            for(auto word:f.value("ocr").toArray()){subject=sourceSubject(word.toString());if(!subject.isEmpty())break;}
                            if(missingText){
                                require(subject.isEmpty()&&f.value("ocr").toArray().isEmpty(),"missing-text source unexpectedly has OCR");
                                if(f.value("tone")=="暖红色")subject="UNOBSERVED_RED";
                                if(f.value("tone")=="蓝色")subject="UNOBSERVED_BLUE";
                                if(f.value("tone")=="绿色")subject="UNOBSERVED_GREEN";
                            }
                        }
                        if(subject.isEmpty())continue;const auto at=f.value("sampleMs").toInteger(-1);
                        if(at<0)continue;observed[subject]=QJsonObject{{"assetId",r.value("assetId")},
                            {"inMs",qBound<qint64>(qint64(0),at-750,qint64(1500))},{"durationMs",1500}};break;
                    }
                }
                const auto distractor=(visual||toneOnly)?QString("绿"):QString("CHARLIE");
                require(missingText?(!observed.contains(first)&&!observed.contains(second)&&
                    observed.contains("UNOBSERVED_RED")&&observed.contains("UNOBSERVED_BLUE")&&observed.contains("UNOBSERVED_GREEN")):
                    observed.contains(first)&&observed.contains(second)&&observed.contains(distractor),
                    "actual observed three distinct subjects or clear missing text");
                // Deliberately wrong model candidate for missing literal:
                // it selects real color-only sources, despite absent OCR.
                QJsonArray segments{observed.value(missingText?QString("UNOBSERVED_BLUE"):second),
                    observed.value(missingText?QString("UNOBSERVED_RED"):first)};
                if(mode=="count")segments.append(observed.value(distractor));
                if(mode=="duration"){auto x=segments.first().toObject(),y=segments.last().toObject();x["durationMs"]=1000;y["durationMs"]=2000;x["inMs"]=0;y["inMs"]=0;segments=QJsonArray{x,y};}
                if(mode=="order"||mode=="openOrder")segments=QJsonArray{segments.last(),segments.first()};
                if(mode=="green"||mode=="openGreen")segments[0]=observed.value(distractor);
                if(mode=="foreign"){auto x=segments.first().toObject();x["assetId"]=peerAsset;segments[0]=x;}
                QJsonArray commands{QJsonObject{{"type","assembleVideo"},{"segments",segments}}};
                if(mode=="track")commands.append(QJsonObject{{"type","setTrackEnabled"},{"track","video"},{"enabled",false}});
                if(mode=="caption")commands.append(QJsonObject{{"type","subtitle"},{"text","forbidden"},{"durationMs",900},{"startMs",0}});
                Loopback::answer(s,{{"reply","按实际观察选取指定两项"},{"commands",commands}});return;
            }
            if(c.context.value("technicalReview").isObject()){
                ++review;const auto contract=c.context.value("wholeSlotReview").toObject();
                require(contract.value("version")==1&&contract.value("slots")==parsed.constraints.value("semanticSlots")&&
                    c.system.contains("逐项")&&contract.value("selectedClipIds").toArray().size()==2,"actual independent slot reviewer contract");
                const auto ids=contract.value("selectedClipIds").toArray(),rows=c.context.value("timeline").toObject().value("timeline").toArray();
                const auto times=c.context.value("frameTimesMs").toArray();QMap<QString,QString> actual;
                for(auto id:ids){
                    QJsonObject row;for(auto v:rows)if(v.toObject().value("id")==id)row=v.toObject();
                    require(!row.isEmpty()&&row.value("durationMs")==1500,"actual slot review row/time");
                    QString subject;
                    if(visual){
                        require(!c.images.isEmpty()&&!times.isEmpty(),"actual visual slot samples");
                        const auto sheet=c.images.first();const auto cols=times.size()>=4?4:times.size();
                        for(qsizetype k=0;k<times.size();++k){
                            const auto at=times.at(k).toInteger(),start=row.value("startMs").toInteger();
                            if(at<start||at>=start+1500)continue;
                            const auto x=int(k%cols)*304+152,y=int(k/cols)*286+132;
                            require(x<sheet.width()&&y<sheet.height(),"actual storyboard cell");
                            QImage block=sheet.copy(x-30,y-30,60,60);const auto label=sourceSubject(slotColor(block));
                            require(subject.isEmpty()||subject==label,"slot storyboard subject varies");subject=label;
                        }
                    }else{
                        require(c.images.isEmpty()&&c.context.value("factReview").isObject()&&!row.value("sourceSampleTimesMs").toArray().isEmpty(),"text slot fact samples, no pictures");
                        const auto facts=row.value("sourceDescription").toString();
                        require(facts.contains("本机测得画面主色调："),"actual selected factual review lacks measured tone");
                        if(missingText){
                            require(!facts.contains("画面文字：")&&!facts.contains(first)&&!facts.contains(second),
                                "missing OCR was fabricated");
                            subject=facts.contains("暖红色")?"UNOBSERVED_RED":facts.contains("蓝色")?"UNOBSERVED_BLUE":"UNOBSERVED";
                        }else if(toneOnly){
                            require(!facts.contains("画面文字："),"tone-only evidence must not claim OCR");
                            subject=sourceSubject(facts);
                        }else{
                            require(facts.contains("画面文字："),"actual selected factual review lacks real OCR");
                            subject=sourceSubject(facts);
                        }
                    }
                    require(!subject.isEmpty(),"actual review evidence lacks semantic subject");actual[id.toString()]=subject;
                }
                matched={};bool approved=true;
                const auto host=contract.value("hostAssignments").toArray();
                if(!ambiguous){
                    require(host.size()==2,"unique owner order must host bind actual row IDs");
                    for(auto v:host){const auto a=v.toObject();const auto wanted=a.value("slotId")=="slot-1"?first:second;
                        approved&=actual.value(a.value("clipId").toString())==wanted;}
                    matched=host;
                }else{
                    require(host.isEmpty(),"no fabricated host semantic assignment");
                    for(auto id:ids){const auto subject=actual.value(id.toString());
                        if(subject==first||subject==second)matched.append(QJsonObject{{"slotId",subject==first?"slot-1":"slot-2"},{"clipId",id}});}
                    approved=matched.size()==2;
                }
                reviewHash=wireEvidenceHash(c);
                QJsonObject answer{{"approved",approved},{"summary",approved?"实际选段逐项内容符合要求":"实际选段内容或顺序不符"},
                    {"fix",approved?"":"重选实际符合相应内容的原片"}};
                if(approved&&ambiguous)answer["slotAssignments"]=mode=="mapping"?QJsonArray{matched.first(),matched.first()}:matched;
                Loopback::answer(s,answer);return;
            }
            require(visual&&!c.images.isEmpty(),"text-only slot must not upload source frames");
            QJsonArray descriptions;for(const auto&img:c.images){descriptions.append(slotColor(img));++sourceImages;}
            Loopback::answer(s,{{"descriptions",descriptions}});
        };
        require(studio.send(owner),studio.error());
        waitFor([&]{return !endpoint.error.isEmpty()||terminal(jobFor(db,pid,owner));},"actual slot terminal",120000);
        require(endpoint.error.isEmpty(),endpoint.error);
        const auto job=jobFor(db,pid,owner),after=db.get("documents",pid);
        saveCapture((visual?"slot-visual-":"slot-facts-")+name+"-job.json",QJsonDocument(job).toJson(QJsonDocument::Indented));
        intact();
        const bool semanticFail=mode=="openOrder"||mode=="openGreen"||mode=="mapping"||mode=="missingFact";
        if(!mode.isEmpty()&&!semanticFail){
            require(job.value("status")!="completed"&&ScopeEvidence::snapshotHash(after)==ScopeEvidence::snapshotHash(before)&&
                !db.hasRoundEdits(pid,job.value("id").toString())&&review==0&&plan>=1,"deterministic invalid slot candidate changed public draft or lacked an actual attempted plan");
            std::cerr<<"SLOT_ACTUAL_NEG "<<mode.toStdString()<<" public_unchanged=1 plan="<<plan<<"\n";return;
        }
        if(semanticFail){
            require(job.value("status")!="completed"&&job.value("outcomePartial").toBool()&&job.value("outcomeNotVerified").toBool()&&
                db.hasRoundEdits(pid,job.value("id").toString())&&!job.value("providerWholeReviewReceipt").isObject()&&!job.value("wantsExport").toBool()&&review>=1,
                "unproved open slot content must remain truthful partial");
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"partial slot full native round undo");
            intact();std::cerr<<"SLOT_ACTUAL_REVIEW_REJECT "<<mode.toStdString()<<" partial=1 undo=1\n";return;
        }
        require(job.value("status")=="completed",QString("actual slot failed: ")+job.value("error").toString());
        const auto receipt=job.value("providerWholeReviewReceipt").toObject();
        require(receipt.value("evidenceHash")==reviewHash&&receipt.value("slotAssignments").toArray()==matched&&
            WholePurpose::verifySlotAssignments(parsed.constraints,after,matched)&&receipt.value("snapshotHash")==ScopeEvidence::snapshotHash(after)&&
            receipt.value("mode")==QString(visual?"visual":"facts"),"actual slot review receipt/host mapping bound to wire");
        require(db.hasRoundEdits(pid,job.value("id").toString())&&plan==1&&review==1,"actual selected current native round");
        const auto path=tmp.filePath(name+".mp4");studio.exportTo(QUrl::fromLocalFile(path));
        waitFor([&]{return QFileInfo(path).size()>0&&!media.exporting();},"actual slot MP4");
        checkOrderedMp4(path,false,highOCR?150:220);
        const auto capture=qEnvironmentVariable("ANTCUT_WHOLE_AST_CAPTURE");
        if(!capture.isEmpty())require(QFile::copy(path,QDir(capture).filePath((visual?"slot-visual-":"slot-facts-")+name+".mp4")),"slot MP4 evidence");
        studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"actual slot editing document fully restored");
        intact();std::cerr<<"SLOT_ACTUAL "<<(visual?"visual":"facts")<<" current_sources=3 selected=2 source_images="<<sourceImages<<" host_unique="<<!ambiguous<<" review=1 undo=1\n";
    };
    if(missingText){task("证据不足","missingFact");return;}
    task("主体观察");
    if(visual){
        task("数量观察","count");task("时长观察","duration");task("先后观察","order");task("干扰观察","green");
        task("异地观察","foreign");task("可见观察","track");task("附项回顾","caption");
        task("内容观察","openOrder",true);task("实际干扰","openGreen",true);
        task("开放结构",{},true,true);task("匹配结构","mapping",true,true);
    }else task(toneOnly?"色调匹配":"文字观察",{},highOCR,true);
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE"})qputenv(k,"0");
    try{
        // Separate unqualified high-OCR probe retained with the original
        // all-three actual accepted-label oracle and no threshold change.
        if(app.arguments().contains("--high-ocr-fixture")){runSlots(false,false,true);return 0;}
        run(true,true);run(false,false);runSlots(true);runSlots(false);runSlots(false,true);return 0;
    }catch(const std::exception&e){std::cerr<<"provider whole AST actual: "<<e.what()<<"\n";return 1;}
}
