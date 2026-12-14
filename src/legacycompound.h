#pragma once
#include "legacyscoped.h"
#include "core/edits.h"
#include "occurrenceowner.h"
#include "productprofile.h"

// An independently authored finite multi-clause plan, never a provider
// grant. Reuse the single-clause native compiler and verify each exact
// command against the SAME immutable starting document. No ripple, split,
// deletion, dependent targets, historical/deictic inference, or partial
// interpretation in this first tranche. A separate native atomic publisher
// must bind revision, owner and source bytes before applying any plan.
namespace LegacyCompound {
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_LEGACY_COMPOUND_ENABLE")==1;}
// The installed bounded route is independent of the legacy experiment.
// Setting that experiment explicitly retains its historical ON/OFF behavior;
// it cannot bypass a durable Standard claim on a later worker.
inline bool standardAvailable(){
    return ProductProfile::capability(ProductProfile::installedTier,ProductProfile::Purpose::LocalExactCompound).availability==
        ProductProfile::Availability::PurposeBoundary&&!qEnvironmentVariableIsSet("ANTCUT_LEGACY_COMPOUND_ENABLE");
}
inline bool exactAct(const LegacyGrammar::Syntax&s){
    using O=LegacyGrammar::Operation;
    return s.valid&&(s.operation==O::Keep||s.operation==O::Cut||s.operation==O::Shorten||s.operation==O::Gain);
}
// Recognition is a refusal boundary only. It cannot authorize a fragment.
// Two independently parseable complete exact predicates claim this purpose,
// even when a third protection/hold/unknown clause will make compile fail.
inline bool standardAttempt(const QString&owner){
    const auto clauses=ClauseCertificate::classify(owner);
    if(!clauses.complete||owner.size()>1000)return false;
    int n=0;
    for(const auto&span:clauses.spans)
        if(exactAct(LegacyGrammar::parse(ClauseCertificate::text(owner,span))))++n;
    return n>=2;
}
inline bool standardSpeech(const QString&owner){
    using A=ClauseCertificate::Act;
    const auto clauses=ClauseCertificate::classify(owner);
    if(!clauses.complete||!standardAttempt(owner))return false;
    int n=0;
    for(const auto&span:clauses.spans){
        const auto text=ClauseCertificate::text(owner,span);
        // Reject literal/quoted actions in this first installed tranche;
        // named/quoted locator migration remains a separately proved route.
        if(OwnerLocator::inspect(text).hasLiteral||ClauseCertificate::masked(owner,span)!=text)return false;
        if(LegacyGrammar::protection(LegacyGrammar::normalize(text)).valid()){
            if(span.act==A::QueryNow||span.act==A::Deferred||span.act==A::GlobalHold)return false;
            continue;
        }
        if(span.act!=A::EditNow||!exactAct(LegacyGrammar::parse(text)))return false;
        ++n;
    }
    return n>=2&&n<=4;
}

struct Part {
    QString text;
    LegacyGrammar::Syntax syntax;
    QJsonObject compiled;
    qsizetype start=0,length=0;
};
inline QJsonObject compile(const QJsonObject &doc,const QString &owner,const QString &turn){
    using namespace LegacyGrammar;
    using A=ClauseCertificate::Act;
    if(owner.size()>1000||turn.isEmpty()||doc.value("id").toString().isEmpty()||
       !doc.value("revision").isDouble()||ScopeEvidence::snapshotHash(doc).size()!=64)return {};
    const auto clauses=ClauseCertificate::classify(owner);
    if(!clauses.complete)return {};
    QList<Part> actions;
    QList<Protection> global;
    QSet<QString> targets;
    for(const auto &span:clauses.spans){
        if(span.act==A::QueryNow||span.act==A::Deferred||span.act==A::GlobalHold)return {};
        const auto text=ClauseCertificate::text(owner,span);
        const auto normalized=normalize(text);
        const auto protection_=protection(normalized);
        if(protection_.valid()){
            // A bare property hold could refer to either target. Require
            // explicit role/row or "all other" protection.
            if(protection_.kind==ProtectionKind::TargetFields||
               protection_.target.ref!=Reference::None)return {};
            global.append(protection_);continue;
        }
        const auto syntax=parse(text);
        if(!syntax.valid||syntax.reference!=Reference::None||syntax.bareReference||
           syntax.context==ContextAssertion::SamePriorProject||syntax.originalNominalGain||
           syntax.target.ref!=Reference::None||
           (syntax.operation!=Operation::Keep&&syntax.operation!=Operation::Cut&&
            syntax.operation!=Operation::Shorten&&syntax.operation!=Operation::Gain))return {};
        // A literal "only" within an independent action is incompatible
        // with a second target until a complete composite exception grammar
        // exists. Do not erase it while composing.
        if(QRegularExpression(QStringLiteral("^(?:(?:请|帮我|把|将|再|先))*?(?:只|仅)")).match(normalized).hasMatch())return {};
        const auto compiled=LegacyScoped::compile(doc,text);
        const auto command=compiled.value("command").toObject();
        const auto target=command.value("clipId").toString();
        if(compiled.isEmpty()||target.isEmpty()||targets.contains(target)||
           (command.value("type")!="trim"&&command.value("type")!="volume"))return {};
        targets.insert(target);
        actions.append({text,syntax,compiled,span.start,span.length});
    }
    if(actions.size()<2||actions.size()>4)return {};
    // Protections are constraints on the whole owner turn. A specific
    // protected row or role may not be bypassed by an independently parsed
    // later action. NonTarget means outside the complete set of targets.
    for(const auto &p:actions)for(const auto &h:p.syntax.protections){
        if(h.kind==ProtectionKind::TargetFields||h.target.ref!=Reference::None)return {};
        global.append(h);
    }
    for(const auto &p:actions){
        auto protectedSyntax=p.syntax;
        protectedSyntax.protections=global;
        const auto target=p.compiled.value("command").toObject().value("clipId").toString();
        if(!LegacyScoped::protectionsMatch(doc,protectedSyntax,target,{},{}))return {};
    }
    // This is a private preparation, not live editing. Evaluate native
    // transformation and its independent exact result proof for each
    // target. A disjoint later row must still equal its original snapshot.
    auto shadow=doc;QJsonArray steps;
    try{
        for(const auto &p:actions){
            const auto command=p.compiled.value("command").toObject();
            const auto target=command.value("clipId").toString();
            const auto actual=ScopeEvidence::referenceRow(shadow,target);
            if(actual!=ScopeEvidence::referenceRow(doc,target)||
               ScopeEvidence::snapshotHash(actual)!=p.compiled.value("targetRowHash")||
               LegacyScoped::sourceIdentity(shadow,actual)!=p.compiled.value("sourceIdentity"))return {};
            auto before=shadow;
            const auto label=Edit::applyTimelineAction(shadow,command.value("type").toString(),command);
            if(label.isEmpty())Edit::apply(shadow,command.value("type").toString(),command);
            else Edit::updateFrameRate(shadow);
            const auto result=LegacyScoped::resultHash(before,shadow,command);
            const auto previous=ScopeEvidence::semanticHash(before);
            if(result.size()!=64||previous.size()!=64||result==previous)return {};
            steps.append(QJsonObject{{"command",command},{"clauseStart",p.start},{"clauseLength",p.length},
                {"sourceIdentity",p.compiled.value("sourceIdentity")},{"rowHash",p.compiled.value("targetRowHash")},
                {"beforeSemanticHash",previous},{"afterSemanticHash",result}});
        }
    }catch(const std::exception &){return {};}
    // Defense against unexpected project-wide native behavior even if a
    // future individual result verifier is made less restrictive.
    if(shadow.value("assets")!=doc.value("assets")||shadow.value("markers")!=doc.value("markers")||
       shadow.value("clips").toArray().size()!=doc.value("clips").toArray().size())return {};
    for(auto v:doc.value("clips").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();
        if(id.isEmpty()||(!targets.contains(id)&&ScopeEvidence::referenceRow(shadow,id)!=row))return {};
    }
    return {{"version",1},{"kind","exact_disjoint_fixed_placement"},
        {"projectId",doc.value("id")},{"turnId",turn},{"ownerHash",ScopeEvidence::promptHash(owner)},
        {"revision",doc.value("revision")},{"snapshotHash",ScopeEvidence::snapshotHash(doc)},
        {"steps",steps},{"afterSemanticHash",ScopeEvidence::semanticHash(shadow)}};
}
inline bool occurrence(const QJsonObject&cert){return cert.value("kind")==OccurrenceOwner::kind||OccurrenceOwner::ripple(cert);}
inline bool current(const QJsonObject &cert,const QJsonObject &doc,const QString &owner,const QString &turn){
    if(occurrence(cert))return OccurrenceOwner::certificateEnabled(cert)&&OccurrenceOwner::compile(doc,owner,turn)==cert;
    return !cert.isEmpty()&&compile(doc,owner,turn)==cert;
}
inline bool stepCount(const QJsonObject&cert){
    const auto n=cert.value("steps").toArray().size();
    return occurrence(cert)?OccurrenceOwner::certificateEnabled(cert)&&n==1:n>=2&&n<=4;
}
inline bool candidateMatches(const QJsonObject &cert,const QJsonObject &doc,const QJsonArray &candidate){
    const auto steps=cert.value("steps").toArray();
    if(!stepCount(cert)||candidate.size()!=steps.size())return false;
    if(occurrence(cert)){
        // No provider fallback or alternative command aliases.
        const auto expected=steps.first().toObject().value("command").toObject();
        const bool shape=OccurrenceOwner::ripple(cert)?expected.value("ripple")==true&&
            QStringList{"trimLeft","trimRight"}.contains(expected.value("type").toString()):expected.value("type")=="trim";
        return shape&&candidate.first()==expected&&cert.value("occurrence").toObject().value("command")==expected;
    }
    for(qsizetype i=0;i<steps.size();++i){
        const auto expected=steps.at(i).toObject().value("command").toObject();
        if(!candidate.at(i).isObject()||
           !LegacyScoped::candidateMatches(candidate.at(i).toObject(),expected,doc))return false;
    }
    return true;
}
}
