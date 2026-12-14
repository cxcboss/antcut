#include "studio.h"
#include "common.h"
#include "sourceunderstandingrecognitionview.h"

// W62C presentation bridge. QML is the bundled app's event presenter, not
// a second grant factory. Random cycles correlate only the same real popup
// lifecycle; real authority is the sealed B2 local Session/Run and source
// consent. Never persist a cycle, token, display text or native capability.
namespace {
QString safeLabel(QString s){
    // Display filename only, including when old imported metadata used a
    // path. Remove bidi/control characters; QML renders this as PlainText.
    s.replace(u'\\',u'/');s=s.section(u'/',-1);
    s.remove(QRegularExpression("[\\p{Cc}\\p{Cf}]"));
    s=s.simplified();
    if(s.isEmpty())return QStringLiteral("未命名");
    // A consent display must not silently abbreviate its approved label.
    return s.size()<=512?s:QString{};
}
QString millis(qint64 n){
    return n<0?QString{}:QString::number(n)+QStringLiteral(" ms");
}
QString modelLabel(const QJsonValue&v){
    const auto s=v.toString();
    static const QRegularExpression safe("^[A-Za-z0-9._:/-]{1,128}$");
    return safe.match(s).hasMatch()?s:QString{};
}
QString endpointLabel(const QJsonValue&v){
    const QUrl url(v.toString(),QUrl::StrictMode);
    if(!url.isValid()||url.scheme()!="http"||url.host()!="127.0.0.1"||url.port()<=0||
       !url.userInfo().isEmpty()||url.hasQuery()||url.hasFragment())return {};
    return url.host()+u':'+QString::number(url.port());
}
}

bool Studio::normalRoleUiOwnsPending()const{
    return normalRoleUi.phase!=NormalRoleUiPhase::None&&normalRoleUi.phase!=NormalRoleUiPhase::Review&&
        !normalRoleUi.job.isEmpty()&&normalRoleUi.job==normalRoleJob&&sourceComposeContinuation.value("job")==normalRoleJob;
}

bool Studio::normalRoleRecognitionCycleCurrent(const QString&cycle)const{
    return !cycle.isEmpty()&&cycle==normalRoleUi.recognition&&normalRoleUiOwnsPending()&&
        (normalRoleUi.phase==NormalRoleUiPhase::Recognition||normalRoleUi.phase==NormalRoleUiPhase::Confirming);
}

bool Studio::normalRolePhysicalPreviewMatches(const QJsonObject&snapshot,const QJsonObject&stamps)const{
    namespace V=SourceRecognitionView;
    if(snapshot!=normalRoleUi.recognitionSnapshot||normalRoleUi.project!=scope()||
       normalRoleUi.sourceKinds.isEmpty()||normalRoleUi.descriptors.keys()!=normalRoleUi.sourceKinds.keys()||
       stamps.keys()!=normalRoleUi.sourceKinds.keys())return false;
    const auto doc=db.get("documents",normalRoleUi.project);
    if(V::descriptors(doc)!=normalRoleUi.descriptors||!V::stampsValid(doc,stamps))return false;
    QJsonObject kinds;
    for(auto value:doc.value("assets").toArray()){
        const auto row=value.toObject();const auto id=row.value("id").toString();
        if(!stamps.contains(id))continue;
        if(kinds.contains(id))return false;
        const auto stamp=stamps.value(id).toObject();
        if(stamp.value("stamp").toString().isEmpty()||stamp.value("signature").toString().isEmpty())return false;
        kinds[id]=row.value("kind");
    }
    return kinds==normalRoleUi.sourceKinds;
}

QVariantMap Studio::prepareNormalRoleCreateUi(const QString&job){
    if(!normalRoleUiEnabled()||normalRoleUi.phase!=NormalRoleUiPhase::None||job.isEmpty()||
       !sourceRecognitionPrepared.isEmpty())return {};
    const auto view=QJsonObject::fromVariantMap(prepareNormalRoleCreate(job,true));
    const auto snapshot=sourceRecognitionRequestSnapshot({}),route=snapshot.value("route").toObject();
    const auto c=view.value("candidate").toObject(),policy=view.value("policy").toObject(),total=policy.value("total").toObject();
    const auto names=view.value("sourceLabels").toObject(),durations=view.value("durations").toObject(),aliasIds=view.value("assetIds").toObject();
    const auto project=view.value("project").toString(),token=view.value("createToken").toString();
    const auto provider=endpointLabel(route.value("endpoint")),planner=modelLabel(route.value("selectedModel")),vision=modelLabel(route.value("visionModel"));
    if(project.isEmpty()||project!=scope()||token.isEmpty()||names.isEmpty()||names.size()>8||
       provider.isEmpty()||planner.isEmpty()||vision.isEmpty())return {};
    const auto byGoal=QHash<QString,QString>{{"prioritize visible movement","动作"},{"prioritize visible wide environments","全景"},
        {"prioritize visible close details","细节"},{"prioritize visible human activities","人物"},
        {"prioritize contrasting scenes","场景对比"},{"prefer coherent visual sequence","连贯画面"}};
    const auto byTaste=QHash<QString,QString>{{"calm","平静"},{"neutral","自然"},{"energetic","明快"}};
    const auto goal=byGoal.value(policy.value("goal").toString()),taste=byTaste.value(policy.value("taste").toString());
    const auto min=policy.value("minSlots").toInt(),max=policy.value("maxSlots").toInt();
    const auto vox=c.value("voice").toObject();
    const auto totalMs=total.value("mode")=="fixed"?total.value("ms").toInteger(-1):
        total.value("mode")=="voice_end"?durations.value(vox.value("source").toString()).toInteger(-1):-1;
    if(goal.isEmpty()||taste.isEmpty()||min<=0||max<min||totalMs<=0)return {};
    const auto canvas=view.value("canvas").toObject();
    if(canvas.value("width").toInt()<=0||canvas.value("height").toInt()<=0||canvas.value("fps").toDouble()<=0)return {};
    QVariantList rows{
        QStringLiteral("时长：%1%2").arg(millis(totalMs),total.value("mode")=="voice_end"?QStringLiteral("（随旁白）"):QString{}),
        QStringLiteral("画面：%1–%2 段 · %3 · %4").arg(min).arg(max).arg(goal,taste)};
    QVariantList sources;
    const auto doc=db.get("documents",project);
    const auto descriptors=SourceRecognitionView::descriptors(doc);
    QJsonObject sourceKinds;
    QSet<QString> used;int ordinal=0;
    const auto add=[&](const QJsonValue&v,const QString&labelKind,const QString&physicalKind,const QString&placement,bool duration){
        const auto alias=v.toString();
        const auto id=aliasIds.value(alias).toString();
        if(alias.isEmpty()||!names.contains(alias)||used.contains(alias)||id.isEmpty()||!descriptors.contains(id)||sourceKinds.contains(id))return false;
        bool exact=false;
        for(auto v:doc.value("assets").toArray()){
            const auto row=v.toObject();
            if(row.value("id")==id){
                if(exact||row.value("kind")!=physicalKind||row.value("path")!=descriptors.value(id))return false;
                exact=true;
            }
        }
        if(!exact)return false;
        sourceKinds[id]=physicalKind;
        const auto n=durations.value(alias).toInteger(-1);
        if(duration&&n<=0)return false;
        used.insert(alias);
        const auto label=safeLabel(names.value(alias).toString());if(label.isEmpty())return false;
        const auto line=QStringLiteral("%1. %2：%3").arg(++ordinal).arg(labelKind,label);
        sources.append(line);
        rows.append(line+(duration?QStringLiteral(" · ")+millis(n):QString{})+
            (placement.isEmpty()?QString{}:QStringLiteral(" · ")+placement));
        return true;
    };
    for(auto v:c.value("picture").toObject().value("sources").toArray())
        if(!add(v,QStringLiteral("画面"),QStringLiteral("video"),{},true))return {};
    for(const auto&role:QStringList{"voice","music","captions"}){
        const auto x=c.value(role).toObject();
        if(x.value("state")=="none")continue;
        const auto kind=role=="voice"?QStringLiteral("旁白"):role=="music"?QStringLiteral("配乐"):QStringLiteral("字幕");
        const auto gain=x.value("gainBp").toInteger(-1);
        if(x.value("state")!="use"||(role!="captions"&&gain<0))return {};
        const auto placement=role=="captions"?QStringLiteral("原时码"):
            QStringLiteral("全长 / 0 ms · %1%").arg(double(gain)/100.,0,'g',5);
        if(!add(x.value("source"),kind,role=="captions"?QStringLiteral("subtitle"):QStringLiteral("audio"),placement,role!="captions"))return {};
    }
    if(used.size()!=names.size()||sourceKinds.keys()!=descriptors.keys()||!normalRoleCreateNativeCurrent(job,token))return {};
    rows.append(QStringLiteral("画布：%1 × %2 · %3 fps").arg(canvas.value("width").toInt()).arg(canvas.value("height").toInt()).arg(canvas.value("fps").toDouble()));
    rows.append(QStringLiteral("保留原声 · 不生成 · 不导出"));
    rows.append(QStringLiteral("编排模型：%1 · %2").arg(planner,provider));
    normalRoleUi.phase=NormalRoleUiPhase::Review;normalRoleUi.job=job;normalRoleUi.project=project;
    normalRoleUi.review=newId();normalRoleUi.nativeCreate=token;normalRoleUi.recognitionSnapshot=snapshot;
    normalRoleUi.displaySources=sources;normalRoleUi.sourceKinds=sourceKinds;normalRoleUi.descriptors=descriptors;
    const auto cycle=normalRoleUi.review;
    QTimer::singleShot(120000,this,[this,cycle]{
        if(normalRoleUi.phase==NormalRoleUiPhase::Review&&normalRoleUi.review==cycle)retireNormalRoleCreateUi(cycle);
    });
    return {{"cycle",cycle},{"rows",rows}};
}
bool Studio::normalRoleCreateUiCurrent(const QString&cycle)const{
    return normalRoleUiEnabled()&&!cycle.isEmpty()&&normalRoleUi.phase==NormalRoleUiPhase::Review&&normalRoleUi.review==cycle&&
        normalRoleUi.project==scope()&&sourceRecognitionPrepared.isEmpty()&&
        sourceRecognitionRequestSnapshot({})==normalRoleUi.recognitionSnapshot&&normalRoleCreateNativeCurrent(normalRoleUi.job,normalRoleUi.nativeCreate);
}
void Studio::retireNormalRoleCreateUi(const QString&cycle){
    if(cycle.isEmpty()||normalRoleUi.phase!=NormalRoleUiPhase::Review||normalRoleUi.review!=cycle)return;
    const auto job=normalRoleUi.job,token=normalRoleUi.nativeCreate;
    normalRoleUi={};retireNormalRoleCreateToken(job,token);
}
bool Studio::approveNormalRoleCreateUi(const QString&cycle){
    if(!normalRoleCreateUiCurrent(cycle)){retireNormalRoleCreateUi(cycle);return false;}
    const auto job=normalRoleUi.job,token=normalRoleUi.nativeCreate;
    normalRoleUi.phase=NormalRoleUiPhase::Creating;normalRoleUi.nativeCreate.clear();
    if(!approveNormalRoleCreate(job,token)||normalRoleUi.review!=cycle||normalRoleUi.phase!=NormalRoleUiPhase::Creating||
       !normalRolePendingCurrent()){discardNormalRoleUi(cycle);return false;}
    normalRoleUi.phase=NormalRoleUiPhase::AwaitReviewClosed;
    return true;
}
QString Studio::normalRoleReviewPopupClosed(const QString&cycle){
    if(!normalRoleUiEnabled()||cycle.isEmpty()||normalRoleUi.review!=cycle||
       normalRoleUi.phase!=NormalRoleUiPhase::AwaitReviewClosed||normalRoleUi.project!=scope()||
       !normalRolePendingCurrent()||!sourceRecognitionPrepared.isEmpty()){
        discardNormalRoleUi(cycle);return {};
    }
    normalRoleUi.phase=NormalRoleUiPhase::AwaitRecognitionOpened;
    normalRoleUi.review.clear(); // Earlier popup cannot subsequently confirm or cancel this cycle.
    normalRoleUi.recognition=newId();
    return normalRoleUi.recognition;
}
bool Studio::normalRoleRecognitionPopupOpened(const QString&cycle){
    if(!normalRoleUiEnabled()||cycle.isEmpty()||normalRoleUi.recognition!=cycle||
       normalRoleUi.phase!=NormalRoleUiPhase::AwaitRecognitionOpened||scope()!=normalRoleUi.project||!normalRolePendingCurrent()){
        discardNormalRoleUi(cycle);return false;
    }
    normalRoleUi.phase=NormalRoleUiPhase::Recognition;
    if(!beginNormalRoleRecognition(normalRoleUi.job,false)||normalRoleUi.recognition!=cycle||
       !normalRolePendingCurrent()){discardNormalRoleUi(cycle);return false;}
    return true;
}
QVariantMap Studio::normalRoleRecognitionUi(const QString&cycle)const{
    if(!normalRoleUiEnabled()||cycle.isEmpty()||cycle!=normalRoleUi.recognition||normalRoleUi.project!=scope()||
       normalRoleUi.job.isEmpty()||normalRoleUi.job!=normalRoleJob)return {{"state","stale"}};
    if(normalRoleUi.phase==NormalRoleUiPhase::Confirming&&!normalRolePending&&
       !db.get("normalDraftRoleHandoff/v1/role",normalRoleUi.job).isEmpty())return {{"state","handoff"}};
    if(!normalRolePendingCurrent())return {{"state","stale"}};
    if(normalRoleUi.phase==NormalRoleUiPhase::AwaitRecognitionOpened)return {{"state","opening"}};
    if(normalRoleUi.phase==NormalRoleUiPhase::Confirming){
        if(sourceComposeContinuation.contains("child"))return {{"state","running"}};
        return {{"state","confirming"}};
    }
    if(normalRoleUi.phase!=NormalRoleUiPhase::Recognition)return {{"state","stale"}};
    const auto state=sourceRecognitionPrepared.value("state");
    if(state=="preparing")return {{"state","preparing"}};
    const auto snapshot=sourceRecognitionPrepared.value("snapshot").toObject(),stamps=sourceRecognitionPrepared.value("sources").toObject();
    if(state!="ready"||sourceRecognitionPrepared.value("action")!="compose"||!normalRolePhysicalPreviewMatches(snapshot,stamps))
        return {{"state","stale"}};
    const auto route=snapshot.value("route").toObject(),budget=snapshot.value("consent").toObject().value("budget").toObject();
    const auto host=endpointLabel(route.value("endpoint")),model=modelLabel(route.value("visionModel"));
    const int frames=budget.value("frames").toInt(),posts=budget.value("remotePosts").toInt();
    if(host.isEmpty()||model.isEmpty()||frames<=0||posts<=0)return {{"state","stale"}};
    int videos=0,audio=0,subtitles=0;
    for(auto k:normalRoleUi.sourceKinds){videos+=k=="video";audio+=k=="audio";subtitles+=k=="subtitle";}
    if(videos<=0||videos+audio+subtitles!=stamps.size())return {{"state","stale"}};
    return {{"state","ready"},{"providerHost",host},{"model",model},{"sourceCount",int(stamps.size())},{"videoCount",videos},
        {"audioCount",audio},{"subtitleCount",subtitles},{"frameCap",frames},{"postCap",posts},{"sources",normalRoleUi.displaySources}};
}
bool Studio::confirmNormalRoleRecognitionUi(const QString&cycle){
    if(!normalRoleUiEnabled()||cycle.isEmpty()||normalRoleUi.recognition!=cycle||normalRoleUi.phase!=NormalRoleUiPhase::Recognition||
       scope()!=normalRoleUi.project||normalRoleRecognitionUi(cycle).value("state").toString()!="ready")return false;
    const auto token=sourceRecognitionPrepared.value("token").toString();
    if(token.isEmpty())return false;
    normalRoleUi.phase=NormalRoleUiPhase::Confirming;
    confirmSourceRecognitionImpl(token);
    return normalRoleUi.recognition==cycle&&normalRoleUiOwnsPending()&&sourceRecognitionPrepared.value("state")=="confirming";
}
bool Studio::retireNormalRoleRecognitionUi(const QString&cycle){
    if(normalRoleRecognitionUi(cycle).value("state").toString()!="handoff")return false;
    normalRoleUi={};return true;
}
void Studio::discardNormalRoleUi(const QString&cycle){
    if(cycle.isEmpty()||(cycle!=normalRoleUi.review&&cycle!=normalRoleUi.recognition))return;
    const auto job=normalRoleUi.job;
    const auto phase=normalRoleUi.phase;
    normalRoleUi={};
    if(!job.isEmpty()&&job==normalRoleJob)revokeNormalRole();
    else if(phase==NormalRoleUiPhase::Review||phase==NormalRoleUiPhase::Creating)discardNormalDraftIntentReview(job);
    emit sourceRecognitionChanged();
}
