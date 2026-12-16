// Independent local fixture: real Store, Studio, native helper and loopback.
// No external provider, personal data, or preexisting captured inputs.
#define main projectroute_prior_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "projectroute.h"
#include "filmboard.h"

namespace {
void parserCases(){
    using S=ProjectRoute::State;
    const QJsonArray dir{QJsonObject{{"id","a"},{"name","春日序章"}},
        QJsonObject{{"id","b"},{"name","星港夏旅"}},QJsonObject{{"id","c"},{"name","星港夏旅加长"}},
        QJsonObject{{"id","d"},{"name","下线草稿"},{"trashedAt","x"}}};
    auto check=[&](QString p,S state,QString target={},QString effective={}){
        const auto r=ProjectRoute::resolve(p,"a",dir);
        require(r.state==state&&(target.isEmpty()||r.target==target)&&(effective.isEmpty()||r.effective==effective),
            "project route mismatch: "+p+" => "+QString::number(int(r.state))+" "+r.target+" "+r.effective);
    };
    check("当前项目别动，项目《星港夏旅》里的第二段视频音量调低到20%。",S::Switch,"b","第二段视频音量调低到20%");
    check("在星港夏旅项目的第二段视频静音，当前项目不要修改。",S::Switch,"b","第二段视频静音");
    check("切换到项目『星港夏旅』，把第一个视频静音。",S::Switch,"b","把第一个视频静音");
    check("返回「星港夏旅」，把第一个视频静音。",S::Switch,"b","把第一个视频静音");
    check("回到星港夏旅加长，把第一个视频静音。",S::Switch,"c","把第一个视频静音");
    check("返回「不存在的项目」，把第一个视频静音。",S::Clarify);
    check("返回「星港夏旅」。",S::Clarify);
    check("在《星港夏旅》这个项目里把第一个视频静音。",S::Switch,"b","把第一个视频静音");
    check("请在名为《星港夏旅》的项目中把第一个视频静音。",S::Switch,"b","把第一个视频静音");
    check("把第一段视频在项目《星港夏旅》里静音。",S::Clarify);
    check("明天回到《星港夏旅》，把第一段视频静音。",S::Clarify);
    check("字幕改为《项目星港夏旅第二段静音》。",S::Active,"a");
    check("项目星港夏旅加长的第一段视频静音，当前项目不要改。",S::Switch,"c");
    check("把当前项目第一段视频静音，项目《星港夏旅》不要动。",S::Active,"a");
    check("字幕写成“项目星港夏旅第二段静音”。",S::Active,"a");
    check("请把第一个视频静音。",S::Active,"a");
    check("清空其他项目时间线，用全部原片重新剪成一部短片。",S::Clarify);
    check("项目《不存在的项目》里的第一段静音。",S::Clarify);
    check("项目星港夏旅第二段静音并修改春日序章项目第一段音量。",S::Clarify);
    check("项目《下线草稿》第一段视频静音。",S::Clarify);
    check("当前项目别动，把第一个视频静音。",S::Clarify);
    // Multi-paragraph pasted copy must not compete with the project locator.
    const auto copy=QString("门店草稿\n")+QString("来看看今天的新菜，").repeated(24)+"只要10秒。";
    const auto brief=QString("这些是门店素材，请剪成一个短视频，时长在30s左右。\n下面是初步文案，需要配音。\n\n")+copy;
    const auto parts=FilmBoard::splitScript(brief);
    require(parts.first.contains("需要配音")&&parts.second==copy&&FilmBoard::script(brief).isEmpty(),"editable multiline brief");
    require(FilmBoard::targetMs(brief,15)==30000&&FilmBoard::targetMs("12.5 S",0)==12500&&
        FilmBoard::targetMs("3secs",0)==3000&&FilmBoard::targetMs("文案：倒数10秒",20)==20000,"instruction duration");
    require(FilmBoard::targetMs("在第3秒添加字幕，成片剪到12秒，转场时长在0.3秒左右",0)==12000&&
        FilmBoard::targetMs("时长在30s左右，第3秒加0.3秒转场",0)==30000&&
        FilmBoard::targetMs("从2秒到6秒，转场改为0.4秒，每段2秒",15)==15000&&
        FilmBoard::targetMs("剪成20秒，成片改为8秒",0)==8000,"区分成片时长、素材范围和局部效果");
    require(FilmBoard::script("按初稿逐字照读，文案：“原句。”，不要导出")=="原句。","verbatim copy wins");
    check(parts.first,S::Active,"a");
    check(FilmBoard::splitScript("切换到项目《未知》，剪成短片，文案："+copy).first,S::Clarify);
    for(int stride:{500,1500,3000}){
        for(int span:{1,499,2503,5002,30690,7200000}){
            const QJsonArray ranges{QJsonObject{{"startMs",112},{"endMs",112+span}}};
            const auto frames=FilmBoard::samples(ranges,stride);
            require(!frames.isEmpty()&&frames.size()<=1200,"bounded film samples");
            int next=112;
            for(auto v:frames){
                const auto f=v.toObject();
                const auto lo=f["startMs"].toInt(),hi=f["endMs"].toInt(),at=f["sampleMs"].toInt();
                require(lo==next&&lo<=at&&at<hi&&hi-lo>=qMin(span,200),"contiguous decodable frame windows");
                next=hi;
            }
            require(next==112+span,"cover exact retained interval");
        }
    }
    auto duplicate=dir;duplicate.append(QJsonObject{{"id","dup"},{"name","星港夏旅"}});
    require(ProjectRoute::resolve("项目《星港夏旅》第二段静音。","a",duplicate).state==S::Clarify,"duplicate title ambiguity");
}
void actualProjectRoute(){
    QTemporaryDir tmp;require(tmp.isValid(),"isolated project route store");
    const auto originPath=video(tmp,"ORIGIN_PRIVATE_FUCHSIA.mp4","red");
    const auto targetPath=video(tmp,"TARGET_PRIVATE_AZURE.mp4","blue");
    MediaEngine media;Studio studio(tmp.filePath("store"),&media);Store db(tmp.filePath("store"));Loopback ep;
    require(studio.saveConnection({{"id","route-loopback"},{"name","isolated"},{"kind","api"},{"model","model-alpha"},
        {"vision",false},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("星港夏旅");const auto target=studio.projectId();
    studio.setActiveConnectionId("route-loopback"); // B has its own explicitly configured route
    studio.importUrls({QUrl::fromLocalFile(targetPath)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();},"target native import");
    studio.setDraft("target unsent composer");
    studio.newProject("春日序章");const auto origin=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(originPath)});
    waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();},"origin native import");
    studio.setDraft("origin pending composer");studio.setActiveConnectionId("route-loopback");
    const auto a=db.get("documents",origin),b=db.get("documents",target);
    const auto ac=a["clips"].toArray().first().toObject()["id"].toString();
    const auto aa=a["assets"].toArray().first().toObject()["id"].toString();
    const auto bc=b["clips"].toArray().first().toObject()["id"].toString();
    const auto ba=b["assets"].toArray().first().toObject()["id"].toString();
    require(!ac.isEmpty()&&!aa.isEmpty()&&!bc.isEmpty()&&!ba.isEmpty()&&ac!=bc&&aa!=ba,"distinct actual native IDs");
    studio.setSelectedClipId(ac);media.seek(777);
    db.put("chat/"+origin,"private-origin-context",{{"id","private-origin-context"},{"role","user"},{"text","ORIGIN_HISTORY_CANARY"},{"status","done"}});
    const auto owner=QStringLiteral("当前项目别动，在项目《星港夏旅》里把第一个视频静音。");
    const auto effective=QStringLiteral("把第一个视频静音");
    int plans=0;
    ep.received=[&](const Capture&c,QTcpSocket*s){
        const auto wire=c.rawBody;
        for(const auto&v:QStringList{origin,ac,aa,"ORIGIN_PRIVATE_FUCHSIA","ORIGIN_HISTORY_CANARY","ownerProjectRoute","projectRouteRawText",tmp.path()})
            require(!wire.contains(v.toUtf8()),"foreign project wire leaked a host identifier");
        require(c.images.isEmpty(),"geometry-only switched edit sent source images");
        const auto proj=c.context["project"].toObject();
        require(c.context["prompt"]==effective&&proj["id"]==target&&!c.context.contains("playheadMs")&&
            !c.context.contains("selectedClipId")&&!c.context.contains("selectedClipIds"),"remote scope or selection mismatch");
        require(proj["clips"].toArray().size()==1&&proj["clips"].toArray().first().toObject()["id"]==bc&&
            proj["assets"].toArray().size()==1&&proj["assets"].toArray().first().toObject()["id"]==ba,
            "B-only projected topology differs from actual B");
        ++plans;
        Loopback::answer(s,{{"reply","已静音"},{"commands",QJsonArray{QJsonObject{{"type","volume"},{"clipId",bc},{"volume",0}}}}});
    };
    const auto posts=ep.posts.size();
    require(studio.send(owner),studio.error());
    waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,target,effective));},"target project switch terminal");
    require(ep.error.isEmpty(),ep.error);
    const auto job=jobFor(db,target,effective);const auto turn=job["messageId"].toString();
    const auto user=db.get("chat/"+target,turn);
    require(studio.projectId()==target&&job["status"]=="completed"&&job["scope"]==target&&job["projectId"]==target&&
        plans>=1&&ep.posts.size()>posts&&ProjectRoute::jobValid(db,job)&&user["projectRouteRawText"]==owner&&user["text"]==effective,
        "actual target switch/owner binding failed: "+encoded(job));
    require(db.hasRoundEdits(target,job["id"].toString())&&!db.hasRoundEdits(origin,job["id"].toString())&&
        ScopeEvidence::referenceRow(db.get("documents",target),bc)["volume"]==0&&db.get("documents",origin)==a,
        "native cross project edit did not preserve entire origin document");
    int originalBubbles=0;
    for(auto v:studio.messages())if(v.toMap().value("role")=="user"&&v.toMap().value("text").toString()==owner)++originalBubbles;
    require(originalBubbles==1&&db.get("chat/"+origin,turn).isEmpty(), "owner bubble not unique in target scope");
    require(studio.draft()=="target unsent composer","target's unsent composer discarded");
    require(db.get("draftText",origin).isEmpty(),"submitted origin composer left behind");
    // Local host-owned selection and saved segment exports must still
    // render actual MP4s via their own export scope without a model post.
    studio.setOutputDirectory(tmp.path());
    const auto exportPosts=ep.posts.size();
    auto exportCount=[&]{int count=0;for(auto v:studio.exportTasks())if(v.toMap()["status"]=="completed")++count;return count;};
    studio.exportSelection({{"inMs",200},{"outMs",800}});
    waitFor([&]{return exportCount()==1;},"actual selected native export");
    studio.perform("addExportSegment",{{"inMs",900},{"outMs",1600}});
    studio.exportSavedSegments();
    waitFor([&]{return exportCount()==2;},"actual saved segment native export");
    require(studio.sessionExports().size()==2 && studio.sessionBatches().isEmpty(),"session export or non-batch filter");
    require(ep.posts.size()==exportPosts,"manual segment export sent provider POST");
    QList<qint64> durations;
    for(auto v:studio.exportTasks()){
        const auto row=v.toMap();
        if(row["status"]=="completed"){
            require(row["projectId"]==target&&QFileInfo(row["path"].toString()).size()>0,"native target export missing");
            durations<<MediaEngine::probe(row["path"].toString())["durationMs"].toInteger();
        }
    }
    std::sort(durations.begin(),durations.end());
    require(durations.size()==2&&qAbs(durations[0]-600)<=90&&qAbs(durations[1]-700)<=90,"native selected/saved export ranges");
    studio.openProject(origin);
    auto negative=[&](const QString&p){
        const auto beforeA=db.get("documents",origin),beforeB=db.get("documents",target);
        const auto count=ep.posts.size();
        require(studio.send(p),studio.error());
        waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,origin,p));},"ambiguous project locally terminal");
        require(ep.error.isEmpty(),ep.error);
        require(ep.posts.size()==count&&studio.projectId()==origin&&db.get("documents",origin)==beforeA&&
            db.get("documents",target)==beforeB&&jobFor(db,origin,p)["status"]=="awaiting_input",
            "an ambiguous project selected a default remote context or edited locally");
    };
    negative("当前项目不要修改，把另一个项目的第一段静音。");
    negative("项目《星港夏旅》第一段静音，同时春日序章项目第一段音量调低。");
    negative("项目《失踪项目》第一段视频静音。");
    studio.newProject("星港夏旅");studio.openProject(origin);
    negative("项目《星港夏旅》第一段视频静音。");
    require(ProjectRoute::resolve(owner,origin,db.list("projects")).state==ProjectRoute::State::Clarify,"duplicated project is not durable authority");
    require(!ProjectRoute::jobValid(db,job),"stale target name uniqueness did not revoke old job");
    std::cerr<<"PROJECT_ROUTE_NATIVE target-only request+native receipt+single owner bubble+origin unchanged; local ambiguity no POST\n";
}
void actualLocalProjectManagement(){
    QTemporaryDir tmp;require(tmp.isValid(),"local project management fixture");
    MediaEngine media;Studio studio(tmp.filePath("store"),&media);Store db(tmp.filePath("store"));Loopback ep;
    require(studio.saveConnection({{"id","restore-loopback"},{"name","restore fixture"},{"kind","api"},{"model","model-alpha"},
        {"vision",false},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("闲置素材档");const auto target=studio.projectId();
    auto deleted=db.get("documents",target);deleted["trashedAt"]=nowISO();deleted["revision"]=deleted["revision"].toInteger()+1;db.saveDocument(deleted);
    studio.newProject("受保护当前项目");const auto origin=studio.projectId();studio.setActiveConnectionId("restore-loopback");
    const auto before=db.get("documents",origin);
    const QString prompt="从最近删除恢复：闲置素材档";
    ep.received=[&](const Capture&,QTcpSocket*s){
        Loopback::answer(s,{{"reply","fixture no remote management"},{"commands",QJsonArray{}}});
    };
    require(studio.send(prompt),studio.error());
    waitFor([&]{return !ep.error.isEmpty()||terminal(jobFor(db,origin,prompt));},"remote-selected project management terminal");
    const auto denied=jobFor(db,origin,prompt);
    require(ep.error.isEmpty()&&ep.posts.isEmpty()&&denied["status"]=="awaiting_input"&&
        denied["reply"]=="请切换本机助手再操作。"&&db.get("documents",origin)==before&&db.get("documents",target)==deleted,
        "remote-selected restore must remain local and disclose no origin metadata");
    studio.setActiveConnectionId("local");
    require(studio.send(prompt),studio.error());
    waitFor([&]{
        const auto j=jobFor(db,origin,prompt);
        return j["id"]!=denied["id"]&&terminal(j);
    },"authorized original local restore terminal");
    const auto restored=jobFor(db,origin,prompt),targetDoc=db.get("documents",target);
    require(restored["status"]=="completed"&&ep.posts.isEmpty()&&targetDoc["trashedAt"].toString().isEmpty()&&
        targetDoc["revision"].toInteger()==deleted["revision"].toInteger()+1&&db.get("documents",origin)==before,
        "original local restore lost its native authorization: "+encoded(restored));
    require(LocalProjectReceipt::inspect(db,restored)==LocalProjectReceipt::State::Saved,
        "local restore lacks native receipt");
    std::cerr<<"PROJECT_ROUTE_LOCAL_MANAGEMENT remote_selected_no_POST=1 local_restore_receipt=1 origin_unchanged=1\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","0");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","0");
    qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","0");
    try{parserCases();if(!QCoreApplication::arguments().contains("--parser-only")){actualProjectRoute();actualLocalProjectManagement();}
        return 0;}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
