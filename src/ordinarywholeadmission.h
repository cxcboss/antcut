#pragma once
#include "recognizedcreativehost.h"
#include "providerwholescope.h"

// Qualification and native submit certificate compiler. Pure only;
// durable fields never recreate the separate process-local lease.
namespace OrdinaryWholeAdmission {
namespace P=ProviderWholeScope;
namespace K=RecognizedCreativeContract;
namespace S=SourceUnderstandingPlanProof;
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE")==1;}
struct Inventory {
    QJsonObject ranges,descriptors;
    explicit operator bool()const{return !ranges.isEmpty()&&!descriptors.isEmpty();}
};
inline Inventory inventory(const QJsonObject&doc){
    if(!P::recognizedWholeDraft(doc)||!SourceUnderstandingPlan::emptyDraft(doc))return {};
    QJsonObject digests;
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();
        if(!Edit::isImportedAsset(row))continue;
        const auto id=row.value("id").toString();
        if(row.value("kind")!="video"||id.isEmpty()||digests.contains(id)||!K::digest(row.value("contentId")))return {};
        digests[id]=row.value("contentId");
    }
    if(!S::boundedSourceCount(digests.size()))return {};
    P::Purpose scope;scope.source=P::Source::CurrentImported;scope.constraints={{"emptyCreativeV2",true},{"importedSourceCount",digests.size()}};
    bool all=false,available=false,valid=false;
    const auto sources=P::authorizedSources(scope,doc,all,available,valid);
    if(!all||!available||!valid||sources.keys()!=digests.keys())return {};
    const auto descriptors=S::descriptors({{"projectId",doc.value("id")},{"sources",sources},{"emptyCreativeSourceDigests",digests}},doc);
    if(descriptors.isEmpty())return {};
    QJsonObject ranges;
    for(auto it=sources.begin();it!=sources.end();++it)ranges[it.key()]=it.value().toObject().value("ranges");
    return {ranges,descriptors};
}
inline QJsonObject compile(const QString&raw,const QJsonObject&doc,const Inventory&held,
                           const QString&owner,const QString&scopeHash,const QString&routeHash,bool uiSemantic=false){
    if(!enabled()||!held||owner.isEmpty()||!K::digest(scopeHash)||!K::digest(routeHash)||
       raw.trimmed().isEmpty()||raw.size()>K::maxBrief||doc.value("id").toString().isEmpty()||
       !TimelineUnderstandingProjection::integer(doc.value("revision"),0,9007199254740990LL)||
       P::foreignActiveSource(raw)||S::privatePrompt(raw,doc))return {};
    const auto fresh=inventory(doc);
    if(!fresh||fresh.ranges!=held.ranges||fresh.descriptors!=held.descriptors)return {};
    const bool slotMode=uiSemantic&&P::ordinarySlotAttempt(raw);
    const auto ordinary=slotMode?P::ordinarySemanticSlotPurpose(raw):P::ordinaryWholePurpose(raw);
    if(!ordinary)return {};
    auto native=ordinary.whole.constraints;
    if(native.contains("importedSourceCount")&&native.value("importedSourceCount")!=held.ranges.size())return {};
    native["importedSourceCount"]=held.ranges.size();
    native=WholePurpose::bind(native,doc,held.ranges,false);
    if(native.isEmpty())return {};
    native["observedRanges"]=held.ranges;
    native=K::closedHardSpec(native,doc,held.ranges);
    if(native.isEmpty())return {};
    QStringList markers{doc.value("id").toString(),doc.value("name").toString(),owner};
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();for(auto k:{"id","path","name","fileName","contentId"})markers.append(a.value(k).toString());
    }
    const auto discretionary=slotMode?QJsonArray{QStringLiteral("pacing")}:P::ordinaryDiscretionary(native);
    const auto brief=ordinary.brief;
    if(!K::briefValid(brief,markers)||K::privateText(raw,markers))return {};
    QJsonObject certificate{{"version",1},{"mode","ordinary_whole_v1"},{"state","qualification_only"},{"writeAuthority",false},
            {"project",doc.value("id")},{"owner",owner},{"revision",doc.value("revision")},
            {"beforeHash",ScopeEvidence::snapshotHash(doc)},{"semanticHash",ScopeEvidence::semanticHash(doc)},
            {"ownerHash",ScopeEvidence::promptHash(raw)},{"astHash",ScopeEvidence::snapshotHash(ordinary.exact.ast())},
            {"scopeHash",scopeHash},{"routeHash",routeHash},{"discretionary",discretionary},{"hard",native},{"brief",brief}};
    if(slotMode)certificate["goalKind"]=P::ordinarySlotGoalKind;
    return certificate;
}
inline QJsonObject compileSubmitted(const QJsonObject&owner,const QJsonObject&doc,const QString&routeHash){
    if(!P::ordinarySubmitEnabled())return {};
    const auto consent=owner.value(P::ordinaryConsentKey).toObject();
    if(consent.isEmpty()||consent.value("routeHash")!=routeHash)return {};
    const auto held=inventory(doc);
    if(!held||SourceUnderstandingCatalog::hash(held.descriptors)!=consent.value("descriptorHash"))return {};
    const bool slotMode=consent.value("goalKind")==P::ordinarySlotGoalKind;
    if(consent.contains("goalKind")&&!slotMode)return {};
    const auto preview=compile(owner.value("text").toString(),doc,held,owner.value("id").toString(),
        consent.value("scopeHash").toString(),routeHash,slotMode);
    if(preview.isEmpty()||P::ordinarySlotCertificate(preview)!=slotMode)return {};
    auto cert=preview;cert["state"]="native_submitted";cert["writeAuthority"]=true;
    cert["consentHash"]=ScopeEvidence::snapshotHash(consent);
    cert["receiptBindingsHash"]=consent.value("receiptBindingsHash");
    cert["descriptorHash"]=consent.value("descriptorHash");
    return P::ordinaryConsentValid(owner,cert)?cert:QJsonObject{};
}

}
