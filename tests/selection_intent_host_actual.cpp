// Actual native Studio scope/loopback process. This does not qualify
// recognition, online AI, creative quality, native writing or export.
#define main selection_intent_original_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "selectionintentproposal.h"

namespace P=SelectionIntentProposal;namespace W=SelectionIntentWire;
namespace {
QString createAudio(const QTemporaryDir&d){
    const auto path=d.filePath("private-selected-sound.wav");
    require(QProcess::execute(AudioTiming::executable("ffmpeg"),
        {"-nostdin","-v","error","-f","lavfi","-i","sine=frequency=660:sample_rate=48000:duration=4","-ac","1","-c:a","pcm_s16le",path})==0,"actual synthetic audio");
    return QFileInfo(path).canonicalFilePath();
}
QString createText(const QTemporaryDir&d){
    const auto path=d.filePath("private-selected-cues.srt");QFile f(path);
    const QByteArray contents="1\n00:00:00,200 --> 00:00:01,500\nSynthetic caption.\n\n";
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(contents)==contents.size(),"actual authored text");
    f.close();return QFileInfo(path).canonicalFilePath();
}
QVariantList select(const QVariantMap&preview,bool caption){
    QVariantList chosen;
    for(auto v:preview.value("rows").toList()){
        const auto row=v.toMap();const auto k=row.value("kind").toString();
        if((k=="video"&&row.value("name").toString().contains("chosen"))||k=="audio"||(caption&&k=="subtitle"))chosen.append(row.value("token"));
    }
    require(chosen.size()==(caption?3:2),"actual selected native UI rows");return chosen;
}
QJsonObject wire(Endpoint&ep,const QJsonObject&doc,const QString&raw,const QStringList&paths,int expected){
    require(ep.pending,"actual provider request");
    const auto wrapper=QJsonDocument::fromJson(ep.lastRaw).object();const auto messages=wrapper.value("messages").toArray();
    std::cerr<<QJsonDocument(QJsonObject{{"stage","actual-wire"},{"body",QString::fromUtf8(ep.lastRaw)}}).toJson(QJsonDocument::Compact).constData()<<"\n";
    require(messages.size()==2&&wrapper.value("stream")==false&&messages.at(1).toObject().value("content").isString()&&ep.imageCount==0,"actual two scalar messages");
    auto payload=QJsonDocument::fromJson(messages.at(1).toObject().value("content").toString().toUtf8()).object();
    require(bool(W::inspect(payload))&&payload.value("intentText")==raw&&payload.value("sources").toArray().size()==expected,"actual bounded selected projection");
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();
        for(auto k:{"id","name","path","contentId"})require(row.value(k).toString().isEmpty()||!ep.lastRaw.contains(row.value(k).toString().toUtf8()),"private asset marker leaked");
    }
    for(auto path:paths)require(!ep.lastRaw.contains(path.toUtf8()),"private physical path leaked");
    require(!ep.lastRaw.contains(doc.value("id").toString().toUtf8()),"private project id leaked");
    return payload;
}
QJsonObject response(const QJsonObject&projection,bool mixed,bool malicious){
    const auto shape=W::inspect(projection);QSet<QString> used;QJsonArray rows,unknowns;
    const QJsonValue null(QJsonValue::Null);
    for(auto ref:shape.sourceByRef.keys()){
        const auto source=shape.sourceByRef.value(ref),kind=shape.kinds.value(source);if(used.contains(source))continue;used.insert(source);
        if(kind=="subtitle"){
            require(mixed&&shape.durations.value(source)==0,"SRT unqualified duration");
            rows.append(QJsonObject{{"ref",ref},{"source",source},{"role","subtitle"},{"sourceStartMs",null},{"sourceEndMs",null},{"timelineMs",0},{"eventRef",null}});
            unknowns.append(QJsonObject{{"ref",ref},{"field","sourceRange"}});
        }else rows.append(QJsonObject{{"ref",ref},{"source",source},{"role",kind=="video"?"video":"voice"},
            {"sourceStartMs",0},{"sourceEndMs",1000},{"timelineMs",0},{"eventRef",null}});
    }
    QJsonObject reply{{"version",1},{"turn",shape.turn},{"kind",mixed?"clarify":"proposed"},{"occurrences",rows},{"unknowns",unknowns}};
    if(malicious)reply["commands"]=QJsonArray{QJsonObject{{"type","export"}}};
    return reply;
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        const auto mode=argc==2?QString::fromUtf8(argv[1]):QString{};
        require(QStringList{"positive","mixed","malicious","cancel","preview-aba","cold"}.contains(mode),"known mode");
        QTemporaryDir d;require(d.isValid(),"isolated fixture");
        const auto a=makeVideo(d,"private-chosen-image","red"),b=makeVideo(d,"private-omitted-image","blue"),w=createAudio(d),cap=createText(d);
        const QStringList paths{a,b,w,cap},hashes{sha(a),sha(b),sha(w),sha(cap)};
        const auto root=d.filePath("library");Endpoint ep;QString pid,peer,jid;QJsonObject original,peerOriginal;
        const QString raw=mode=="mixed"?QStringLiteral("帮我把画面、声音和字幕安排得自然些"):QStringLiteral("帮我把画面和声音安排得自然些");
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            require(s.saveConnection({{"id","selection-local-fixture"},{"name","selection-local-fixture"},{"kind","api"},
                {"model","edit-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),s.error());
            s.newProject("Private peer fixture");peer=s.projectId();s.newProject("Private current fixture");pid=s.projectId();s.setActiveConnectionId("selection-local-fixture");
            s.importBinUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b),QUrl::fromLocalFile(w),QUrl::fromLocalFile(cap)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==4&&!s.busy();},"actual imported source kinds",30000);
            original=db.get("documents",pid);peerOriginal=db.get("documents",peer);
            qunsetenv("ANTCUT_READONLY_INTENT_PROPOSAL_ENABLE");
            require(s.prepareReadOnlyIntentProposalUi(raw).value("state").toString()!="consent_required"&&ep.models.isEmpty(),"actual default off");
            qputenv("ANTCUT_READONLY_INTENT_PROPOSAL_ENABLE","1");
            const auto preview=s.prepareReadOnlyIntentProposalUi(raw);
            require(preview.value("state").toString()=="consent_required"&&preview.value("rows").toList().size()==4&&!preview.value("writeAuthority").toBool(),"actual scope preview");
            const auto generation=preview.value("generation").toLongLong();const auto tokens=select(preview,mode=="mixed");
            if(mode=="preview-aba"){
                s.openProject(peer);s.openProject(pid);
                require(s.confirmReadOnlyIntentProposalUi(raw,generation,tokens).value("state").toString()=="stale"&&ep.models.isEmpty(),"actual ABA invalidates selection");
                const auto current=db.get("documents",pid);require(ScopeEvidence::semanticHash(current)==ScopeEvidence::semanticHash(original)&&current.value("revision")==original.value("revision"),"original scope no content change");
                std::cout<<"SELECTION_INTENT_HOST_ACTUAL preview ABA no POST\n";for(qsizetype i=0;i<paths.size();++i)require(sha(paths[i])==hashes[i],"actual source bytes protected");
                return 0;
            }
            const auto before=jobIds(db);
            require(s.confirmReadOnlyIntentProposalUi(raw,generation,tokens).value("state").toString()=="submitted","actual explicit native consent");
            require(s.confirmReadOnlyIntentProposalUi(raw,generation,tokens).value("state").toString()=="stale","actual consumed UI correlation");
            wait([&]{for(auto v:db.list("jobs")){auto j=v.toObject();if(!before.contains(j.value("id").toString())&&j.value("authorityMode")==P::mode){jid=j.value("id").toString();return true;}}return false;},
                "actual native proposal job",15000);
            wait([&]{return ep.pending!=nullptr||terminal(db.get("jobs",jid));},"actual provider or honest terminal",30000);
            require(ep.models.size()==1,"exact single native POST");
            const auto payload=wire(ep,original,raw,paths,mode=="mixed"?3:2);
            if(mode=="cold"){
                require(db.get("jobs",jid).value("status")=="running"&&db.get("documents",pid)==original,"held process before cold close");
            }else{
                if(mode=="cancel")s.cancelJob(jid);
                else ep.answer(1,0,QString::fromUtf8(QJsonDocument(response(payload,mode=="mixed",mode=="malicious")).toJson(QJsonDocument::Compact)));
                wait([&]{return terminal(db.get("jobs",jid));},"actual terminal",30000);
                QElapsedTimer quiet;quiet.start();while(quiet.elapsed()<1000){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
                const auto job=db.get("jobs",jid);const auto receipt=db.get(P::space,"terminal/"+jid);
                std::cerr<<QJsonDocument(QJsonObject{{"stage","actual-terminal"},{"job",job},{"receipt",receipt}}).toJson(QJsonDocument::Compact).constData()<<"\n";
                if(mode=="cancel"||mode=="malicious")require(job.value("status")==(mode=="cancel"?"cancelled":"failed")&&receipt.isEmpty(),"no late/invalid receipt");
                else require(job.value("status")==(mode=="mixed"?"awaiting_input":"completed")&&job.value("readonlyIntentNoWrite")==true&&
                    receipt.value("writeAuthority")==false&&receipt.value("sourceEvidence")=="not_qualified"&&receipt.value("noRound")==true,
                    "actual no-effect proposal terminal distinct from edit completion");
                require(job.value("outcomeVerified")!=true&&job.value("savedTimelineEdit")!=true&&db.get("documents",pid)==original&&
                    db.get("documents",peer)==peerOriginal&&!db.hasRoundEdits(pid,jid)&&ep.models.size()==1,"actual no writes and no replay");
            }
        }
        if(mode=="cold"){
            MediaEngine media;Studio s(root,&media);Store db(root);s.resumeAfterOpen();
            wait([&]{return terminal(db.get("jobs",jid));},"actual cold no replay",15000);
            const auto job=db.get("jobs",jid);
            require(job.value("status")=="failed"&&db.get(P::space,"terminal/"+jid).isEmpty()&&ep.models.size()==1&&
                !db.hasRoundEdits(pid,jid)&&db.get("documents",pid)==original&&db.get("documents",peer)==peerOriginal,"cold held proposal no replay or effects");
        }
        for(qsizetype i=0;i<paths.size();++i)require(sha(paths[i])==hashes[i],"actual source bytes protected");
        std::cout<<"SELECTION_INTENT_HOST_ACTUAL "<<mode.toStdString()<<" no timeline write\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
