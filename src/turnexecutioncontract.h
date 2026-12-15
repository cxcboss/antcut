#pragma once
#include "clausecertificate.h"
#include "derivedaudioauthority.h"
#include "ownerroute.h"
#include "ownerlocator.h"
#include "scopeevidence.h"
#include "editrequest.h"
#include "providerrebuildscope.h"
#include "core/observationneed.h"

// Immutable host interpretation of a single owner turn. This is a reduction
// of permission: it never authorizes a target, new source, native command or
// export independently of the relevant existing compiler/receipt.
namespace TurnExecutionContract {
enum class Kind { Other, Read, SourceRead, Hold, Edit, Clarify };
struct Turn {
    Kind kind=Kind::Other;
    QString currentActions;
    bool geometry=false;
    bool directionalShorten=false;
    bool selectedStyleShorten=false;
    bool selectedStyleFullSound=false;
};
inline QString name(Kind k) {
    switch(k){case Kind::Read:return "read";case Kind::SourceRead:return "source_read";
    case Kind::Hold:return "hold";case Kind::Edit:return "edit";case Kind::Clarify:return "clarify";default:return "other";}
}
// Apply the actual selected visual style to the current picture, optionally
// with a complete holistic shortening brief. This is a speech-act distinction,
// not a source or command grant. No guessed style, target or suffix.
inline const QRegularExpression& selectedStyleApplyRoot(){
    static const QRegularExpression apply(QStringLiteral(
        R"(^(?:(?:帮我|替我|给我)\s*)?(?:按照|按|依照|根据|使用|用)\s*(?:当前|现在)?(?:我)?(?:所选|已选|选定|选中|选择)(?:的)?(?:剪辑)?风格\s*(?:(?:把|将)?(?:当前|现有|本项目的)?(?:视频|主画面|时间线)\s*(?:剪辑|剪|编辑)(?:一下)?|(?:剪辑|剪|编辑)(?:一下)?(?:当前|现有|本项目的)?(?:视频|主画面|时间线))$)"));
    return apply;
}
inline bool hasSelectedStyleApplyRoot(const QString&prompt){
    const auto clauses=ClauseCertificate::classify(prompt);
    if(!clauses.complete)return false;
    for(const auto&span:clauses.spans){
        using A=ClauseCertificate::Act;
        if(span.act!=A::EditNow&&span.act!=A::Unknown)continue;
        const auto raw=ClauseCertificate::text(prompt,span);
        if(raw==ClauseCertificate::masked(prompt,span)&&
           selectedStyleApplyRoot().match(ClauseCertificate::speechHead(raw)).hasMatch())return true;
    }
    return false;
}
inline bool selectedStyleShortenSpeech(const QString&prompt,const ClauseCertificate::Turn&clauses,bool*fullSound=nullptr){
    using A=ClauseCertificate::Act;
    if(!clauses.complete||clauses.spans.isEmpty()||clauses.spans.size()>8)return false;
    const auto&apply=selectedStyleApplyRoot();
    static const QRegularExpression brief(QStringLiteral(
        R"(^(?:(?:缩短|剪短)(?:当前|现有)?(?:整片画面|主轨画面|主画面)(?:一点|一些)?|(?:让|把|将)?(?:当前|现有)?(?:整片画面|主轨画面|主画面)(?:再)?(?:缩短|剪短)(?:一点|一些)?)$)"));
    // Only exact peer holds / forbidden additions can accompany the
    // bounded selected style. They never authorize edits to their objects.
    static const QRegularExpression peerHold(QStringLiteral(
        R"(^(?:现有|已有|原有|原来的)?(?:字幕|旁白|配音|配乐|背景音乐|背景音轨|音效|贴纸)(?:保持原样|保持不变|原样保留|不动|不变|不改|不要改)$)"));
    static const QRegularExpression peerNoAdd(QStringLiteral(
        R"(^(?:不要|不用|无需|不必|禁止|别|不)(?:再)?(?:新增|添加|加上|加入|加|生成|制作|设置|下载)?(?:配乐|音乐|背景音乐|字幕|旁白|配音|音效|贴纸|转场)$)"));
    bool style=false,shorten=false,exactSound=false;
    for(const auto&span:clauses.spans){
        const auto raw=ClauseCertificate::text(prompt,span),masked=ClauseCertificate::masked(prompt,span);
        if(raw!=masked)return false; // quoted action is data
        const auto t=ClauseCertificate::speechHead(raw);
        // The fully consumed style-application grammar itself can prove
        // this affirmative action. The generic lexical classifier does
        // not treat every "编辑" noun as an edit (intentionally). An
        // Unknown primary clause qualifies only when this exact anchored
        // syntax consumes it; read, hold, future and conditional never do.
        if((span.act==A::EditNow||span.act==A::Unknown)&&!style&&!shorten&&apply.match(t).hasMatch()){
            style=true;continue;
        }
        if(span.act==A::EditNow&&style&&!shorten&&brief.match(t).hasMatch()){shorten=true;continue;}
        if(style&&(span.act==A::LocalHold||span.act==A::Unknown||span.act==A::EditNow)){
            const auto audio=DerivedAudioAuthority::visualProtection(t);
            if(audio.consumed){exactSound|=audio.fullOriginalSpan;continue;}
        }
        if(style&&(span.act==A::LocalHold||span.act==A::Unknown)&&
           (OwnerRoute::noExport(t)||peerHold.match(t).hasMatch()||peerNoAdd.match(t).hasMatch()))continue;
        return false;
    }
    // A visual selected-style request can propose a legitimate subrange
    // edit; the existing native contract still requires an actual safe trim.
    if(fullSound)*fullSound=style&&exactSound;
    return style;
}
// Explicitly changing picture length without a target/desired amount
// is an edit request that needs a local scope question, not permission
// to ask a planner about every source.
inline bool unboundLengthSpeech(const QString&prompt,const ClauseCertificate::Turn&clauses){
    if(!clauses.complete||clauses.spans.size()!=1)return false;
    const auto &span=clauses.spans.first();
    if(span.act!=ClauseCertificate::Act::EditNow)return false;
    const auto text=ClauseCertificate::speechHead(ClauseCertificate::masked(prompt,span));
    static const QRegularExpression length(QStringLiteral(
        R"(^(?:(?:帮我|替我|给我)\s*)?(?:调整|修改)(?:当前|现有)?(?:主画面|视频|画面)(?:的)?(?:时长|长度)(?:一下)?$)"));
    return length.match(text).hasMatch();
}
// An explicit present library selection has two independently visible
// pieces: a current-project bin lookup and placing a chosen video/shot on
// the current timeline. Unknown prose is never a general source permit.
inline QString librarySelectionPurpose(const QString&p){
    const auto turn=ClauseCertificate::classify(p);
    if(!turn.complete)return {};
    for(const auto &span:turn.spans){
        if(span.act==ClauseCertificate::Act::GlobalHold||span.act==ClauseCertificate::Act::Deferred)return {};
        if(span.act==ClauseCertificate::Act::LocalHold&&containsAny(ClauseCertificate::masked(p,span),{"素材库","原片","时间线","选材","镜头","放入","添加"}))return {};
    }
    static const QString source=QStringLiteral(R"((?:(?:帮我|给我|直接|请)\s*)*(?:从|在)(?:(?:当前|本工程|本项目)(?:的)?)?素材库(?:中|里)?(?:找出|找|挑选|筛选|选出|选择|挑|选|筛)(?:可用的?|合适的?|一个|一段|一条|一些|几段|几个|能用的?){0,3}(?:视频片段|视频素材|可用视频|原片|视频|镜头|片段))");
    static const QString place=QStringLiteral(R"((?:放(?:到|进|入)|添加(?:到|至)|加入|插入)(?:当前|本工程|本项目)?(?:时间线|主轨)(?:上)?)");
    static const QRegularExpression lookup("^"+source+"$");
    static const QRegularExpression combined("^"+source+"(?:并|再|然后)?"+place+"$");
    static const QRegularExpression select(QStringLiteral(R"(^(?:(?:再|然后|并|并且|接着|请|帮我)\s*)*(?:选|挑|截取|挑选|选择|抽取)(?:一个|一段|一条|合适的?|可用的?)?(?:视频片段|镜头|片段|视频|原片)(?:并|再|然后)?)")+place+"$");
    const auto eligible=[](ClauseCertificate::Act a){return a==ClauseCertificate::Act::Unknown||a==ClauseCertificate::Act::EditNow;};
    for(qsizetype n=0;n<turn.spans.size();++n){
        const auto span=turn.spans[n];
        if(!eligible(span.act))continue;
        const auto text=ClauseCertificate::speechHead(ClauseCertificate::masked(p,span));
        if(combined.match(text).hasMatch())return text;
        if(!lookup.match(text).hasMatch()||n+1>=turn.spans.size()||!eligible(turn.spans[n+1].act))continue;
        const auto next=ClauseCertificate::speechHead(ClauseCertificate::masked(p,turn.spans[n+1]));
        if(select.match(next).hasMatch())return text+"；"+next;
    }
    return {};
}
inline Turn inspect(const QString&prompt) {
    using A=ClauseCertificate::Act;
    Turn out;
    // Existing independently recognized artifact-only owner command retains
    // the native export guard. Its no-timeline-edit clause is not a request
    // to cancel this explicitly requested artifact. This grants no edit.
    if(EditRequest::exportOnly(prompt))return out;
    const auto clauses=ClauseCertificate::classify(prompt);
    if(!clauses.complete)return out;
    // A fully consumed bin selection and placement is an edit. Restrict
    // this to the exact one- or two-clause instruction, with no extra text.
    if(clauses.spans.size()<=2){
        const auto bin=librarySelectionPurpose(prompt);
        if(!bin.isEmpty()){
            QStringList parts;
            for(const auto&span:clauses.spans)parts<<ClauseCertificate::speechHead(ClauseCertificate::masked(prompt,span));
            if(parts.join("；")==bin){out.kind=Kind::Edit;out.currentActions=bin;return out;}
        }
    }
    // The complete directional speech grammar is independent of the edit
    // projector. Cross-check the existing finite trim interpretation before
    // changing Other into an Edit; no such marker for an ambiguous clause.
    if(ClauseCertificate::directionalShortenSpeech(prompt)){
        const auto request=ScopeEvidence::inspect(prompt,true);
        if(request.scoped&&request.action&&request.shortenDirection&&!request.readOnly&&!request.explicitNew&&
           !request.historical&&request.effects==QSet<QString>{"trim"}){
            out.kind=Kind::Edit;out.directionalShorten=true;
            for(const auto&span:clauses.spans)if(span.act!=A::LocalHold)
                out.currentActions+= (out.currentActions.isEmpty()?QString():QStringLiteral("，"))+ClauseCertificate::masked(prompt,span);
            return out;
        }
    }
    if(ClauseCertificate::priorDirectionalShortenSpeech(prompt)){
        out.kind=Kind::Edit;out.directionalShorten=true;
        out.currentActions=ClauseCertificate::masked(prompt,clauses.spans.first());
        return out;
    }
    bool fullSound=false;
    if(selectedStyleShortenSpeech(prompt,clauses,&fullSound)){
        out.kind=Kind::Edit;out.selectedStyleShorten=true;out.selectedStyleFullSound=fullSound;
        // The selected-style parser fully proved both action clauses.
        // Include the independently affirmed style verb even when the
        // general speech classifier intentionally left it Unknown.
        for(const auto&span:clauses.spans)if(span.act==A::EditNow||span.act==A::Unknown)
            out.currentActions+=(out.currentActions.isEmpty()?QString():QStringLiteral("，"))+ClauseCertificate::masked(prompt,span);
        return out;
    }
    // The isolated native recut already has a stricter, independently
    // consumed owner grammar (clear-current + affirmative whole output).
    // Some legitimate whole forms, e.g. 剪一条/剪一部, do not contain the
    // generic finite-operation token 剪成. Do not turn this proven recut
    // into a metadata-only "other" certificate tied to the wrong scratch
    // document. This classifies speech only; native scratch/source,
    // original owner snapshot and publication receipts remain mandatory.
    if(ProviderRebuild::ownerPurpose(prompt)){
        QStringList actions;
        for(const auto&span:clauses.spans)
            if(span.act==A::EditNow||span.act==A::Unknown)
                actions.append(ClauseCertificate::masked(prompt,span));
        out.kind=Kind::Edit;out.currentActions=actions.join("，");
        return out;
    }
    const auto observations=ObservationNeed::inspect(prompt);
    bool query=false,edit=false,unknown=false,hold=false,global=false,deferred=false;
    QStringList actions,maskedActions;
    for(const auto&span:clauses.spans){
        query|=span.act==A::QueryNow;edit|=span.act==A::EditNow;
        hold|=span.act==A::LocalHold||span.act==A::GlobalHold;global|=span.act==A::GlobalHold;
        unknown|=span.act==A::Unknown;deferred|=span.act==A::Deferred;
        if(span.act==A::EditNow){
            actions.append(ClauseCertificate::text(prompt,span));
            maskedActions.append(ClauseCertificate::masked(prompt,span));
        }
    }
    // An explicit discussion wrapper that did not reduce to a complete
    // abstract topic may describe a concrete action or unavailable source.
    // Never treat its nouns as edit permission or ask a broad planner.
    for(const auto&span:clauses.spans)
        if(span.act==A::Unknown&&ClauseCertificate::discussionHead(ClauseCertificate::masked(prompt,span))){
            out.kind=Kind::Clarify;return out;
        }
    if(!edit&&query){
        if(unknown||!observations.complete){out.kind=Kind::Clarify;return out;}
        out.kind=observations.hasSource()?Kind::SourceRead:Kind::Read;
        return out;
    }
    if(edit&&global){out.kind=Kind::Clarify;return out;}
    if(!edit&&!query&&(hold||deferred)&&!unknown){out.kind=Kind::Hold;return out;}
    // A vague directional phrase is not a generic all-source edit. Keep
    // the existing precise-geometry and separately complete whole routes;
    // an unresolved present direction (including compound requests) asks
    // for the missing target/operation instead of consulting all footage.
    const auto unresolved=ScopeEvidence::inspect(prompt,true);
    const bool precise=ObservationNeed::matches(prompt,"(?:[0-9０-９一二两三四五六七八九十半]+(?:[.．][0-9０-９]+)?(?:毫秒|秒|分钟|帧)|[%％]|百分之|一半)");
    bool whole=false;for(const auto&span:clauses.spans)
        whole|=(span.act==A::EditNow||span.act==A::Unknown)&&OwnerRoute::wholeForm(ClauseCertificate::masked(prompt,span));
    if(!query&&!whole&&!precise&&!unresolved.historical&&
       (unresolved.shortenDirection||(!unresolved.scoped&&unboundLengthSpeech(prompt,clauses)))){
        out.kind=Kind::Clarify;return out;
    }
    if(edit){
        out.kind=Kind::Edit;out.currentActions=maskedActions.join("，");
        const auto rawActions=actions.join("，");
        // Only a complete existing-object finite request may use the
        // no-media latch. Exact compiler proof still independently required
        // for editing; ambiguous content-based trim/selection stays separate.
        const auto scope=ScopeEvidence::inspect(prompt,true);
        const auto positive=ScopeEvidence::inspect(rawActions,true);
        const auto literal=OwnerLocator::inspect(rawActions);
        const bool named=literal.hasLiteral&&literal.complete&&!literal.literals.isEmpty();
        const bool direction=positive.shortenDirection&&!ObservationNeed::matches(out.currentActions,
            "[0-9０-９一二两三四五六七八九十]+(?:[.．][0-9０-９]+)?(?:毫秒|秒|分钟)");
        out.geometry=!query&&!unknown&&!deferred&&(scope.scoped||named)&&!scope.explicitNew&&
            positive.action&&!positive.explicitNew&&!direction&&
            !ObservationNeed::contentJudgment(out.currentActions);
    }
    return out;
}
inline QJsonObject freeze(const QString&prompt,const QJsonObject&doc,const QString&turn) {
    const auto t=inspect(prompt);const auto h=ScopeEvidence::snapshotHash(doc);
    if(turn.isEmpty()||doc.value("id").toString().isEmpty()||
        !doc.value("revision").isDouble()||h.size()!=64)return {};
    QJsonObject cert{{"version",1},{"kind",name(t.kind)},{"projectId",doc.value("id")},{"turnId",turn},
        {"ownerHash",ScopeEvidence::promptHash(prompt)},{"revision",doc.value("revision")},{"snapshotHash",h},
        {"geometry",t.geometry}};
    if(t.directionalShorten)cert["directionalShorten"]=true;
    if(t.selectedStyleShorten)cert["selectedStyleShorten"]=true;
    if(t.selectedStyleFullSound)cert["selectedStyleFullSound"]=true;
    return cert;
}
inline bool directional(const QJsonObject&cert){
    return cert.value("version")==1&&cert.value("kind")=="edit"&&cert.value("geometry")==false&&cert.value("directionalShorten")==true;
}
inline bool selectedStyle(const QJsonObject&cert){
    return cert.value("version")==1&&cert.value("kind")=="edit"&&cert.value("geometry")==false&&
        cert.value("selectedStyleShorten")==true&&!cert.contains("directionalShorten")&&
        (!cert.contains("selectedStyleFullSound")||cert.value("selectedStyleFullSound")==true);
}
inline bool identity(const QJsonObject&cert,const QJsonObject&job,const QJsonObject&owner) {
    const auto prompt=job.value("prompt").toString(),turn=job.value("messageId").toString();
    const auto parsed=inspect(prompt);
    return cert.value("version")==1&&cert.value("kind")==name(parsed.kind)&&cert.value("geometry")==parsed.geometry&&
        (parsed.directionalShorten?directional(cert):!cert.contains("directionalShorten"))&&
        (parsed.selectedStyleShorten?selectedStyle(cert):!cert.contains("selectedStyleShorten"))&&
        (parsed.selectedStyleFullSound?cert.value("selectedStyleFullSound")==true:!cert.contains("selectedStyleFullSound"))&&
        cert.value("projectId")==job.value("scope")&&cert.value("turnId")==turn&&
        cert.value("ownerHash")==ScopeEvidence::promptHash(prompt)&&owner.value("role")=="user"&&
        owner.value("id")==turn&&owner.value("text")==prompt&&owner.value("turnExecutionContract")==cert;
}
inline bool documentCurrent(const QJsonObject&cert,const QJsonObject&doc) {
    return cert.value("version")==1&&cert.value("projectId")==doc.value("id")&&cert.value("revision")==doc.value("revision")&&
        cert.value("snapshotHash").toString().size()==64&&cert.value("snapshotHash")==ScopeEvidence::snapshotHash(doc);
}
inline bool noMedia(const QJsonObject&cert) {
    const auto k=cert.value("kind").toString();
    return cert.value("version")==1&&(k=="read"||k=="hold"||k=="clarify"||k=="other"||(k=="edit"&&cert.value("geometry").toBool()));
}
inline bool dialogue(const QJsonObject&cert){return cert.value("kind")=="read"||cert.value("kind")=="hold";}
inline bool presentEdit(const QJsonObject&cert){return cert.value("kind")=="edit";}
// A hypothetical antecedent supplies geometry for its immediately linked
// question, never current edit authority. A future plan is not an antecedent.
inline QString dialoguePurpose(const QString&prompt,bool mask=true){
    const auto t=inspect(prompt);if(t.kind!=Kind::Read&&t.kind!=Kind::Hold)return {};
    const auto clauses=ClauseCertificate::classify(prompt);QStringList parts;
    for(qsizetype i=0;i<clauses.spans.size();++i){
        const auto &span=clauses.spans.at(i);const auto raw=ClauseCertificate::masked(prompt,span);
        const auto selected=mask?raw:ClauseCertificate::text(prompt,span);
        if(span.act==ClauseCertificate::Act::QueryNow){parts.append(selected);continue;}
        if(span.act!=ClauseCertificate::Act::Deferred||!ObservationNeed::matches(ClauseCertificate::speechHead(raw),
            "^(?:如果|假设|假如|若是|要是)"))continue;
        if(i+1<clauses.spans.size()&&clauses.spans.at(i+1).act==ClauseCertificate::Act::QueryNow&&
           ObservationNeed::sameSentence(prompt,span,clauses.spans.at(i+1)))parts.append(selected);
    }
    return parts.join("；");
}
inline QJsonObject schema(){return {{"version",1},{"mode","answer_or_clarify"}};}
}
