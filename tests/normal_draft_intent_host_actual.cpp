// Native normal Send -> explicit all-scope local disclosure -> real helper
// -> local candidate approval only. No actual recognition, edit, export,
// online model or creative-quality proof.
#define main original_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "normaldraftintentdispatch.h"
#include "providerwholescope.h"
namespace P=SelectionIntentProposal;
namespace W=NormalDraftIntentWire;
namespace {
QString audio(const QTemporaryDir&d,QString name,int hz){
    auto path=d.filePath(name+".wav");
    require(QProcess::execute(AudioTiming::executable("ffmpeg"),
        {"-nostdin","-v","error","-f","lavfi","-i","sine=frequency="+QString::number(hz)+":sample_rate=16000:duration=3",
         "-ac","1","-c:a","pcm_s16le",path})==0,"actual audio fixture");
    return QFileInfo(path).canonicalFilePath();
}
QString captions(const QTemporaryDir&d){
    auto path=d.filePath("caption-native-fixture.srt");QFile f(path);
    QByteArray b="1\n00:00:00,200 --> 00:00:01,500\nActual synthetic authored cue.\n\n";
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size(),"actual caption fixture");
    f.close();return QFileInfo(path).canonicalFilePath();
}
QJsonObject response(const QJsonObject&p,bool ambiguous){
    QJsonArray pictures;QString voice,music,srt;
    for(auto v:p.value("sources").toArray()){
        const auto row=v.toObject();const auto id=row.value("source").toString(),kind=row.value("kind").toString();
        if(kind=="video")pictures.append(id);
        else if(kind=="audio"){if(voice.isEmpty())voice=id;else music=id;}
        else if(kind=="subtitle")srt=id;
    }
    const QJsonValue null(QJsonValue::Null);
    return {{"version",2},{"turn",p.value("turn")},{"kind",ambiguous?"clarify":"draft"},
        {"goal",QJsonObject{{"purpose","coherent_sequence"},{"pace","delegated"},{"visualPriority",ambiguous?null:QJsonValue("coherence")}}},
        {"picture",QJsonObject{{"policy","delegate_bounded"},{"sources",pictures}}},
        {"duration",QJsonObject{{"mode","fixed"},{"minMs",5000},{"maxMs",5000}}},
        {"voice",QJsonObject{{"state","use"},{"source",voice},{"placement","whole_at_zero"},{"gainBp",10000}}},
        {"music",QJsonObject{{"state","use"},{"source",music},{"placement","whole_at_zero"},{"gainBp",2500}}},
        {"captions",QJsonObject{{"state","use"},{"source",srt},{"placement","authored_clock_at_zero"}}},
        {"protections",QJsonObject{{"preserveVideoAudio",true},{"currentCanvas",true},{"noGenerated",true},{"noExport",true}}},
        {"unknowns",ambiguous?QJsonArray{"visualPriority"}:QJsonArray{}}};
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const QString mode=argc==2?QString::fromUtf8(argv[1]):QString{};
    const bool runningAba=mode.startsWith("running-aba-"),reviewAba=mode.startsWith("review-aba-");
    const auto abaKind=mode.section('-',2);
    const bool stopBeforeStart=mode=="stop-before-start";
    const QHash<QString,QString> routeControls{
        {"route-explicit-whole","帮我把当前已导入的素材剪成一条短片"},
        {"route-read","请告诉我怎样剪辑短片"},
        {"route-hold","先不要剪辑"},
        {"route-finite","把第一个片段的音量调整为50%"},
        {"route-legacy","删除第一个片段"},
        {"route-foreign","使用其他项目的素材剪成一条短片"},
        {"route-visual-only","帮我做成一条轻松的短片"},
        {"route-selected-style","按照选择的风格剪辑视频"},
        {"route-implicit-duration","剪一条回顾作品，全片长度在3秒。"},
        {"route-implicit-inline-time","剪一条3秒的回顾作品。"},
        {"route-implicit-count","剪一条回顾作品，共2个镜头。"},
        {"route-implicit-order","剪一条回顾作品，按素材导入顺序。"},
        {"route-implicit-forbid","剪一条回顾作品，不添加字幕。"},
        {"route-implicit-sequence","剪一条回顾作品，先用第2个素材，再用第1个素材。"},
        {"route-implicit-protection","剪一条回顾作品，保留原声。"},
        {"route-implicit-no-export","剪一条回顾作品，不导出。"}};
    const bool routeControl=routeControls.contains(mode);
    const bool deniedTransport=mode=="route-denied-transport";

    const bool revokedMode=runningAba||reviewAba||stopBeforeStart||mode=="cancel";
    try{
        require(QStringList{"chinese","english","vague","chinese-alt","english-alt","cancel","foreign","ambiguous","cold-review","scope-aba"}.contains(mode)||routeControl||deniedTransport||stopBeforeStart||((runningAba||reviewAba)&&QStringList{"connection","model","endpoint","credential"}.contains(abaKind)),"known actual mode");
        qputenv("ANTCUT_NORMAL_DRAFT_INTENT_V2_ENABLE","1");qunsetenv("ANTCUT_READONLY_INTENT_PROPOSAL_ENABLE");
        QTemporaryDir d;require(d.isValid(),"isolated actual fixture");
        const auto a=makeVideo(d,"native-red-fixture","red"),b=makeVideo(d,"native-blue-fixture","blue"),
            wav=audio(d,"native-voice-fixture",643),music=audio(d,"native-music-fixture",987),srt=captions(d);
        const QStringList paths{a,b,wav,music,srt},hashes{sha(a),sha(b),sha(wav),sha(music),sha(srt)};
        Endpoint ep,alternate;QString pid,peer,jid;int expectedPosts=0;
        QJsonObject initial,peerInitial;
        const auto root=d.filePath("library");
        const QString raw=mode=="english"?QStringLiteral("Please make a coherent editable short sequence."):
            mode=="english-alt"?QStringLiteral("Create a brief editable montage."):
            mode=="chinese-alt"?QStringLiteral("帮我做成一条轻松的短片"):
            mode=="vague"?QStringLiteral("帮我剪一个自然的小片"):QStringLiteral("帮我剪一个有节奏的短片");
        if(routeControl){
            // Real native synchronous acceptance comparison. Do not process
            // timers after Send or pretend this is a later provider/runtime
            // outcome. Each flag mode uses its own fresh Store/project.
            const auto run=[&](bool enabled){
                qputenv("ANTCUT_NORMAL_DRAFT_INTENT_V2_ENABLE",enabled?"1":"0");
                Endpoint local;MediaEngine media;const auto scopeRoot=d.filePath(enabled?"control-on":"control-off");
                Studio studio(scopeRoot,&media);Store store(scopeRoot);
                require(studio.saveConnection({{"id","route-local-fixture"},{"name","route-local-fixture"},{"kind","api"},
                    {"model","edit-model"},{"visionAuto",false},{"endpoint",local.url().section('?',0,0)}}),studio.error());
                studio.newProject("Native arbitration control");const auto project=studio.projectId();studio.setActiveConnectionId("route-local-fixture");
                const auto input=mode=="route-visual-only"?QStringList{a,b}:paths;
                QVariantList urls;for(auto path:input)urls.append(QUrl::fromLocalFile(path));studio.importBinUrls(urls);
                wait([&]{return store.get("documents",project).value("assets").toArray().size()==input.size()&&!studio.busy();},
                    "actual arbitration imports",30000);
                const auto beforeDoc=store.get("documents",project);
                if(mode=="route-explicit-whole"){
                    const auto ast=ProviderWholeScope::purpose(routeControls.value(mode));
                    require(ast.valid()&&ast.source==ProviderWholeScope::Source::CurrentImported,"actual explicit whole AST control");
                }
                if(mode.startsWith("route-implicit-")){
                    const auto ast=ProviderWholeScope::purpose(routeControls.value(mode));
                    require(ast.valid()&&ast.source==ProviderWholeScope::Source::Implicit,
                        "actual valid implicit AST required, not vacuous route control");
                    const auto c=ast.constraints;
                    const auto hasPart=[&](const QString&kind){
                        for(auto v:ast.parts)if(v.toObject().value("kind")==kind)return true;
                        return false;
                    };
                    if(mode=="route-implicit-duration"||mode=="route-implicit-inline-time")
                        require(hasPart("duration")&&c.value("totalDuration").toObject().value("minMs")==3000&&
                            c.value("totalDuration").toObject().value("maxMs")==3000,"actual parsed fixed total");
                    else if(mode=="route-implicit-count")
                        require(hasPart("count")&&c.value("shotCount").toObject().value("min")==2&&
                            c.value("shotCount").toObject().value("max")==2,"actual parsed shot count");
                    else if(mode=="route-implicit-order")
                        require(hasPart("order")&&c.value("orderPolicy")=="imported","actual parsed import order");
                    else if(mode=="route-implicit-forbid")
                        require(hasPart("forbid")&&c.value("noAdditions").toArray().contains("forbidNewCaption"),"actual parsed no additions");
                    else if(mode=="route-implicit-sequence")
                        require(hasPart("sequence")&&c.value("sourceOrdinals")==QJsonArray{2,1},"actual parsed exact source ordinal sequence");
                    else if(mode=="route-implicit-protection")
                        require(hasPart("protection"),"actual parsed explicit source protection node");
                    else if(mode=="route-implicit-no-export")
                        require(hasPart("noExport")&&c.value("noExport")==true,"actual explicit no-export node, not default");
                    else require(false,"unknown implicit constraint control");
                }

                const auto ok=studio.send(routeControls.value(mode));const auto disclosure=studio.takeNormalDraftIntentScopePrompt();
                require(disclosure.isEmpty()&&local.models.isEmpty()&&store.get("documents",project)==beforeDoc,
                    "old route not replaced by a normal proposal or synchronous write");
                QJsonArray chat,jobs;
                const auto shape=[](const QJsonObject&row){
                    return QJsonObject{{"role",row.value("role")},{"status",row.value("status")},{"stage",row.value("stage")},
                        {"requiresEdit",row.value("requiresTimelineEdit")},{"whole",row.contains("providerWholeScopeAtSend")},
                        {"wholeClarify",row.contains("providerWholeClarification")},{"typed",row.contains("typedIntentKey")},
                        {"creative",row.contains("creativeIntentKey")},{"finite",row.contains("finiteTimingAtSend")||row.contains("finiteArtifactAtSend")},
                        {"scope",row.contains("scopeAtSend")},{"readonly",row.contains(P::claimKey)},{"commands",row.value("commands").toArray().size()}};
                };
                for(auto v:store.list("chat/"+project))chat.append(shape(v.toObject()));
                for(auto v:store.list("jobs"))jobs.append(shape(v.toObject()));
                // Stable ordering independent of new GUIDs and timestamp ties.
                const auto canonical=[](const QJsonArray&rows){
                    QStringList sorted;for(auto v:rows)sorted.append(QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact)));
                    sorted.sort();return QJsonArray::fromStringList(sorted);
                };
                return QJsonObject{{"sendAccepted",ok},{"chat",canonical(chat)},{"jobs",canonical(jobs)}};
            };
            const auto off=run(false);const auto on=run(true);
            require(off==on,"ordinary arbitration preserves prior native synchronous route shape");
            for(qsizetype i=0;i<paths.size();++i)require(sha(paths[i])==hashes[i],"actual source protected");
            std::cout<<"NORMAL_DRAFT_ARBITRATION_CONTROL_ACTUAL "<<mode.toStdString()<<"\n";return 0;
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            require(s.saveConnection({{"id","native-intent-fixture"},{"name","native-intent-fixture"},{"kind","api"},
                {"model","edit-model"},{"visionAuto",false},{"endpoint",deniedTransport?
                    QString(ep.url().section('?',0,0)).replace("127.0.0.1","localhost"):ep.url().section('?',0,0)}}),s.error());
            s.newProject("Private peer fixture");peer=s.projectId();s.newProject("Private current fixture");pid=s.projectId();s.setActiveConnectionId("native-intent-fixture");
            QVariantList urls;for(auto p:paths)urls.append(QUrl::fromLocalFile(p));s.importBinUrls(urls);
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==5&&!s.busy();},"all real imported kinds",30000);
            initial=db.get("documents",pid);peerInitial=db.get("documents",peer);const auto before=jobIds(db);
            const auto beforeChat=db.list("chat/"+pid);
            require(s.send(raw),s.error());
            const auto preview=s.takeNormalDraftIntentScopePrompt();
            if(deniedTransport){
                require(preview.isEmpty()&&ep.models.isEmpty(),"nonliteral local transport declined");
                int declined=0;
                for(auto v:db.list("jobs")){
                    const auto row=v.toObject();const auto id=row.value("id").toString();
                    if(before.contains(id))continue;
                    require(row.value("status")=="awaiting_input"&&row.value("stage")=="awaiting_input"&&
                        row.value("wantsExport")==false&&row.value("commands").toArray().isEmpty()&&!db.hasRoundEdits(pid,id)&&
                        !row.value("needsInputQuestion").toString().isEmpty(),"claimed local route produces only actionable clarification");
                    ++declined;
                }
                require(declined==1,"exactly one local clarification");
                QElapsedTimer quiet;quiet.start();wait([&]{return quiet.elapsed()>=1300;},"declined local route quiet",5000);
                require(ep.models.isEmpty()&&db.get("documents",pid)==initial&&db.get("documents",peer)==peerInitial&&s.exportTasks().isEmpty(),
                    "claimed but declined route never reaches generic provider or write");
                for(qsizetype i=0;i<paths.size();++i)require(sha(paths[i])==hashes[i],"actual source protected");
                std::cout<<"NORMAL_DRAFT_ARBITRATION_DECLINED_ACTUAL\n";return 0;
            }
            require(preview.value("normal").toBool()&&preview.value("state").toString()=="consent_required"&&
                preview.value("projectedText").toString()==raw&&preview.value("rows").toList().size()==5&&ep.models.isEmpty()&&
                jobIds(db)==before&&db.get("documents",pid)==initial,"ordinary Send shows exact local disclosure before any POST/write");
            require(db.list("chat/"+pid)==beforeChat,"normal intent disclosure before any durable owner submission");

            QVariantList tokens;for(auto v:preview.value("rows").toList())tokens.append(v.toMap().value("token"));
            const auto gen=preview.value("generation").toLongLong();
            const auto changeAuthority=[&]{
                if(abaKind=="connection"){
                    require(s.saveConnection({{"id","native-alt-fixture"},{"name","native-alt-fixture"},{"kind","api"},
                        {"model","edit-model"},{"visionAuto",false},{"endpoint",alternate.url().section('?',0,0)}}),s.error());
                    s.setActiveConnectionId("native-alt-fixture");s.setActiveConnectionId("native-intent-fixture");
                }else if(abaKind=="model"){
                    require(s.selectChatModel("native-intent-fixture","changed-model",false),s.error());
                    require(s.selectChatModel("native-intent-fixture","edit-model",false),s.error());
                }else if(abaKind=="endpoint"){
                    require(s.saveConnection({{"id","native-intent-fixture"},{"endpoint",alternate.url().section('?',0,0)},{"visionAuto",false}}),s.error());
                    require(s.saveConnection({{"id","native-intent-fixture"},{"endpoint",ep.url().section('?',0,0)},{"visionAuto",false}}),s.error());
                }else if(abaKind=="credential"){
                    require(s.saveConnection({{"id","native-intent-fixture"},{"apiKey","SYNTHETIC-LOCAL-TEST-ONLY"},{"visionAuto",false}}),s.error());
                    s.deleteConnection("native-intent-fixture");
                    require(s.saveConnection({{"id","native-intent-fixture"},{"name","native-intent-fixture"},{"kind","api"},{"model","edit-model"},
                        {"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),s.error());
                    s.setActiveConnectionId("native-intent-fixture");
                }
            };
            const auto quiet=[&]{
                QElapsedTimer timer;timer.start();
                wait([&]{return timer.elapsed()>=1300;},"quiet after actual revoke",5000);
                require(ep.models.size()==expectedPosts&&alternate.models.isEmpty(),"no additional actual POST after revoke");
            };
            if(mode=="scope-aba"){s.openProject(peer);s.openProject(pid);
                require(s.confirmReadOnlyIntentProposalUi(raw,gen,tokens).value("state").toString()=="stale"&&ep.models.isEmpty(),"project ABA no POST");}
            else if(mode=="foreign"){
                tokens.removeLast();tokens.append("not-current-source");
                require(s.confirmReadOnlyIntentProposalUi(raw,gen,tokens).value("state").toString()!="submitted"&&ep.models.isEmpty(),"foreign native selection no POST");
            }else{
                require(s.confirmReadOnlyIntentProposalUi(raw,gen,tokens).value("state").toString()=="submitted","actual explicit whole scope/text approval");
                require(s.confirmReadOnlyIntentProposalUi(raw,gen,tokens).value("state").toString()=="stale","one-shot approval");
                wait([&]{for(auto v:db.list("jobs")){auto j=v.toObject();if(!before.contains(j.value("id").toString())&&j.value(P::claimKey).toObject().value("version")==2){jid=j.value("id").toString();return true;}}return false;},"actual new normal job",15000);
                if(stopBeforeStart){
                    require(db.get("jobs",jid).value("status")=="queued"&&ep.models.isEmpty()&&db.get(P::space,"attempt/"+jid).isEmpty(),"before native dispatch fixture");
                    s.stopTask();
                    require(db.get("jobs",jid).value("status")=="cancelled","queued Stop terminal");
                }else{
                wait([&]{return ep.pending!=nullptr||terminal(db.get("jobs",jid));},"actual helper dispatch",30000);
                expectedPosts=1;
                require(ep.pending&&ep.models.size()==1&&ep.imageCount==0,"exact one text-only request");
                const auto msg=QJsonDocument::fromJson(ep.lastRaw).object().value("messages").toArray();
                const auto payload=QJsonDocument::fromJson(msg.last().toObject().value("content").toString().toUtf8()).object();
                require(W::inspect(payload)&&payload.value("intentText")==raw&&payload.value("sources").toArray().size()==5,"exact actual opaque v2 scope");
                for(auto v:initial.value("assets").toArray()){auto a=v.toObject();for(auto k:{"id","name","path","contentId"})
                    require(a.value(k).toString().isEmpty()||!ep.lastRaw.contains(a.value(k).toString().toUtf8()),"private source leak");}
                if(mode=="cancel"||runningAba){
                    if(mode=="cancel")s.stopTask();else changeAuthority();
                    wait([&]{return db.get("jobs",jid).value("status")=="cancelled";},"actual cancellation");
                    // Existing loopback socket stays held. No response is needed to
                    // prove closure; capture true native socket state explicitly.
                    wait([&]{return ep.pending->state()==QAbstractSocket::UnconnectedState;},"actual held transport closed",10000);
                }
                else{
                    ep.answer(1,0,QString::fromUtf8(QJsonDocument(response(payload,mode=="ambiguous")).toJson(QJsonDocument::Compact)));
                    wait([&]{return terminal(db.get("jobs",jid));},"actual read-only candidate review",30000);
                    const auto local=s.normalDraftIntentReview(jid);
                    if(mode=="ambiguous")require(local.isEmpty()&&db.get("jobs",jid).value("status")=="awaiting_input"&&
                        db.get(P::space,"terminal/"+jid).value("kind")=="clarify","ambiguous cannot confirm or edit");
                    else{
                        require(local.value("requiresExplicitConfirmation").toBool()&&!local.value("writeAuthority").toBool(),"actual local review, no write");
                        if(reviewAba){
                            const auto t=local.value("confirmation").toString(),h=local.value("candidateHash").toString();
                            changeAuthority();
                            require(!s.confirmNormalDraftIntentReview(jid,t,h)&&s.normalDraftIntentReview(jid).isEmpty()&&
                                db.get("jobs",jid).value("status")=="cancelled","same-event authority ABA retires actual review");
                        } else if(mode!="cold-review"){
                            const auto t=local.value("confirmation").toString(),h=local.value("candidateHash").toString();
                            require(s.confirmNormalDraftIntentReview(jid,t,h)&&!s.confirmNormalDraftIntentReview(jid,t,h),"actual one-shot candidate approval");
                            const auto receipt=db.get(P::space,"terminal/"+jid);
                            require(receipt.value("kind")=="confirmed_intent_only"&&receipt.value("writeAuthority")==false&&receipt.value("noRound")==true&&
                                receipt.value("sourceEvidence")=="not_qualified","pre-recognition receipt no write");
                        }
                    }
                }
                }
                if(revokedMode){
                    require(db.get(P::space,"terminal/"+jid).isEmpty(),"no positive receipt after revoke");
                    s.retryJob(jid);
                    quiet();
                    require(db.get("jobs",jid).value("status")=="cancelled","no generic retry after revoke");
                }
                require(!db.hasRoundEdits(pid,jid)&&db.get("documents",pid)==initial&&db.get("documents",peer)==peerInitial&&ep.models.size()==expectedPosts,
                    "actual no writes/retries/peer effects");
                const auto j=db.get("jobs",jid);require(j.value("outcomeVerified")!=true&&j.value("savedTimelineEdit")!=true&&s.exportTasks().isEmpty(),"no fake complete/export");
            }
        }
        if(revokedMode){
            MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
            QElapsedTimer timer;timer.start();wait([&]{return timer.elapsed()>=1300;},"actual cold quiet",5000);
            require(db.get("jobs",jid).value("status")=="cancelled"&&db.get(P::space,"terminal/"+jid).isEmpty()&&
                ep.models.size()==expectedPosts&&alternate.models.isEmpty()&&!db.hasRoundEdits(pid,jid)&&db.get("documents",pid)==initial&&
                db.get("documents",peer)==peerInitial,"actual cold revoked no replay/no write");
        }
        if(mode=="cold-review"){
            MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
            require(db.get("jobs",jid).value("status")=="failed"&&s.normalDraftIntentReview(jid).isEmpty()&&ep.models.size()==1&&
                !db.hasRoundEdits(pid,jid)&&db.get("documents",pid)==initial,"cold potential write not restored");
        }
        for(qsizetype i=0;i<paths.size();++i)require(sha(paths[i])==hashes[i],"actual source protected");
        std::cout<<"NORMAL_DRAFT_INTENT_HOST_READONLY_ACTUAL "<<mode.toStdString()<<"\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
