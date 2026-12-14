#pragma once
#include "providerfinalegressguard.h"
#include "core/readevidence.h"
#include "editorialadviceconsumer.h"
#include <QUuid>

// Purpose-specific host-private read-only identity boundary. This assumes
// the host independently certified a current owner's *source read*, has
// genuinely built and verified its immutable observation catalog, and still
// performs the existing actual source-byte rehash after the reply. It is
// never an edit authority, source reader, transport, or substitute for the
// native ReadEvidence::answer validation. No feature route enabled here.
namespace ProviderReadAlias {
inline constexpr int version=1;
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_PROVIDER_READ_ALIAS_ENABLE")==1;}
inline QString freshNonce(){return "d"+QUuid::createUuid().toString(QUuid::Id128);}
inline bool nonceValid(const QString&n){return QRegularExpression("^d[0-9a-f]{32}$").match(n).hasMatch();}
inline bool exactKeys(const QJsonObject&o,const QSet<QString>&keys){
    if(o.size()!=keys.size())return false;for(auto it=o.constBegin();it!=o.constEnd();++it)if(!keys.contains(it.key()))return false;
    return true;
}
struct Basis {
    QString publicProject,scratchProject,owner,job,publicHash,scratchHash,scopeHash,catalogHash;
    qint64 publicRevision=-1,scratchRevision=-1;quint64 epoch=0;
    bool operator==(const Basis&)const=default;
};
using Live=std::function<std::optional<Basis>()>;
class Frozen {
    Basis basis_;Live live_;QString nonce_;QJsonObject catalog_,wire_;
    QHash<QString,QJsonObject> byAlias_,wireByAlias_;bool advisory_=false,consumed_=false;
    bool current()const{const auto now=live_?live_():std::nullopt;return now&&*now==basis_;}
public:
    Frozen()=default;Frozen(const Frozen&)=delete;Frozen&operator=(const Frozen&)=delete;
    Frozen(Frozen&&other) noexcept {*this=std::move(other);}
    Frozen&operator=(Frozen&&other)noexcept{
        if(this==&other)return *this;
        basis_=std::move(other.basis_);live_=std::move(other.live_);nonce_=std::move(other.nonce_);
        catalog_=std::move(other.catalog_);wire_=std::move(other.wire_);byAlias_=std::move(other.byAlias_);wireByAlias_=std::move(other.wireByAlias_);advisory_=other.advisory_;consumed_=other.consumed_;
        other.wire_={};other.consumed_=true;return *this;
    }
    static Frozen freeze(const QJsonObject&authorized,const QJsonObject&publicDoc,const QJsonObject&doc,const QJsonObject&job,
                         const QJsonObject&scope,const QJsonObject&catalog,const Basis&basis,Live live,const QString&nonce,bool advisory=false){
        Frozen f;f.basis_=basis;f.live_=std::move(live);f.nonce_=nonce;
        // This is exactly the existing strict read evidence purpose branch,
        // not generic or timeline-edit projection. No unrelated metadata.
        if(!f.current()||!nonceValid(nonce)||!exactKeys(authorized,{"prompt","project","creativeAuthority","creativeStudyOnly","sourceStudy","readEvidence"})||
            authorized.value("creativeAuthority")!=true||authorized.value("creativeStudyOnly")!=true||!authorized.value("sourceStudy").isBool()||
            !authorized.value("prompt").isString()||authorized.value("prompt")!=job.value("prompt")||
            basis.publicProject.isEmpty()||basis.scratchProject.isEmpty()||basis.publicProject==basis.scratchProject||basis.owner.isEmpty()||basis.job!=basis.scratchProject||
            publicDoc.value("id")!=basis.publicProject||publicDoc.value("revision")!=basis.publicRevision||
            doc.value("id")!=basis.scratchProject||doc.value("revision")!=basis.scratchRevision||doc.value("internalTimelineDraft")!=true||
            job.value("id")!=basis.job||job.value("scope")!=basis.publicProject||job.value("projectId")!=basis.scratchProject||job.value("messageId")!=basis.owner||
            job.value("timelineRebuildTarget")!=basis.publicProject||job.value("creativeDraft")!=true||
            job.value("sourceScopeCertificate").toObject().value("kind")!="read"||job.value("sourceScopeCertificate").toObject().value("projectId")!=basis.publicProject||
            job.value("readEvidenceScope")!=scope||!scope.value("strict").toBool()||basis.publicHash!=ScopeEvidence::snapshotHash(publicDoc)||
            basis.scratchHash!=ScopeEvidence::snapshotHash(doc)||basis.scopeHash!=ScopeEvidence::snapshotHash(scope)||
            basis.catalogHash!=ScopeEvidence::snapshotHash(catalog)||catalog.value("version")!=1||catalog.value("projectId")!=basis.scratchProject||
            catalog.value("turnId")!=basis.owner||catalog.value("revision")!=basis.scratchRevision||catalog.value("scopeHash")!=basis.scopeHash||
            !catalog.value("modes").toObject().value("strict").toBool())return {};
        const auto project=authorized.value("project").toObject();
        if(!exactKeys(project,{"id","revision"})||project.value("id")!=basis.scratchProject||project.value("revision")!=basis.scratchRevision)return {};
        auto evidence=authorized.value("readEvidence").toObject();
        const auto expected=ProviderRequest::readEvidence(ReadEvidence::projection(catalog));
        if(expected.isEmpty()||evidence!=expected||evidence.value("version")!=1||evidence.value("turnId")!=basis.owner||
           !evidence.value("observations").isArray()||!evidence.value("selectionPurposes").isArray())return {};
        const auto actualRows=catalog.value("rows").toArray();const auto input=evidence.value("observations").toArray();
        if(input.size()!=actualRows.size()||input.size()>64)return {};
        if(advisory){
            if(!EditorialAdvice::enabled()||!EditorialAdvice::ownerGoal(job.value("prompt").toString())||!EditorialAdvice::eligibleScope(scope))return {};
            for(auto v:catalog.value("requirements").toArray()){
                const auto need=v.toObject();
                if(need.value("speech").toBool()||need.value("visualText").toBool()||need.value("captionCompare").toBool()||
                   !need.value("literalQuery").toString().isEmpty())return {};
            }
        }
        f.advisory_=advisory;
        QHash<QString,QString> sourceAliases;QSet<QString> rawIds;QJsonArray observations;
        for(qsizetype i=0;i<input.size();++i){
            const auto actual=actualRows.at(i).toObject();auto row=input.at(i).toObject();
            const auto id=row.value("id").toString(),source=row.value("source").toString();
            if(id.isEmpty()||source.isEmpty()||rawIds.contains(id)||actual.value("id")!=id||actual.value("source")!=source)return {};
            for(auto k:{"modality","startMs","endMs","literal"})if(actual.value(k)!=row.value(k))return {};
            rawIds.insert(id);
            if(advisory){
                const auto sample=EditorialAdvice::sample(actual,scope,catalog);
                if(sample.id.isEmpty())continue;
                if(sample.modality=="visual_scene")row["literal"]=QStringLiteral("本机抽帧平均色调：")+sample.tone;
                // Drop any unexpected supplemental or query-derived field.
                row=ProviderRequest::fields(row,{"id","source","modality","startMs","endMs","literal","uncertain"});
            }
            if(!sourceAliases.contains(source))sourceAliases[source]=nonce+"_S"+QString::number(sourceAliases.size()+1);
            const auto alias=nonce+"_O"+QString::number(i+1);f.byAlias_[alias]=actual;
            row["id"]=alias;row["source"]=sourceAliases.value(source);f.wireByAlias_[alias]=row;observations.append(row);
        }
        QJsonArray purposes;
        for(auto item:evidence.value("selectionPurposes").toArray()){
            auto row=item.toObject();if(!row.value("sources").isArray())return {};
            QJsonArray aliases;QSet<QString> seen;
            for(auto v:row.value("sources").toArray()){
                const auto source=v.toString(),alias=sourceAliases.value(source);
                if(!v.isString())return {};
                if(alias.isEmpty()&&advisory)continue;
                if(alias.isEmpty()||seen.contains(alias))return {};
                seen.insert(alias);aliases.append(alias);
            }
            row["sources"]=aliases;if(advisory)row.remove("literalQuery");purposes.append(row);
        }
        if(advisory){
            evidence["contract"]=QStringLiteral("editorial_advice_selection_v1");
            auto modes=evidence.value("modes").toObject();modes.remove("literalQuery");evidence["modes"]=modes;
        }
        evidence["turnId"]=nonce;evidence["observations"]=observations;evidence["selectionPurposes"]=purposes;
        auto wire=authorized;wire["project"]=QJsonObject{{"id",nonce+"_P1"},{"revision",basis.scratchRevision}};wire["readEvidence"]=evidence;
        // Final independent guard must still actually reject private literals,
        // stable unknown IDs and accidental raw field names; no replacement
        // of text or bypass. Existing helper operation can consume the same
        // observation-only schema with new ephemeral IDs.
        const auto payload=ProviderRequest::envelope(wire);
        if(!payload||!ProviderFinalEgressGuard::validate(payload.envelope,doc,job).allowed()||!ProviderFinalEgressGuard::validate(payload.envelope,publicDoc,job).allowed()||!f.current())return {};
        f.catalog_=catalog;f.wire_=wire;return f;
    }
    bool ready()const{return !wire_.isEmpty()&&!consumed_&&current();}
    QJsonObject payload()const{return ready()?wire_:QJsonObject{};}
    // Consume only helper-validated strict read output; existing helper raw
    // command/manager/unknown-field rejection is still required. A returned
    // object is solely for the actual existing host ReadEvidence::answer,
    // never an edit operation or verified terminal state.
    QJsonObject decode(const QJsonObject&reply){
        if(!ready())return {};consumed_=true;
        if(!reply.value("commands").isArray()||!reply.value("commands").toArray().isEmpty()||
            !reply.value("creativeReadRawCommands").isArray()||!reply.value("creativeReadRawCommands").toArray().isEmpty()||
            reply.value("readEvidenceRejected")!=false||!reply.value("reply").isString()||reply.contains("managerLookups")||
            reply.contains("completionCheck")||!QStringList{"answer","clarify"}.contains(reply.value("readOnlyDisposition").toString())||
            (reply.contains("readEvidenceSelections")&&!reply.value("readEvidenceSelections").isArray())||
            (!reply.contains("readEvidenceSelections")&&reply.value("readOnlyDisposition")!="clarify")||
            reply.value("readEvidenceSelections").toArray().size()>4)return {};
        // A valid helper clarify without selections is allowed to yield an
        // honest empty evidence result, never a verified factual answer.
        const auto suggestion=reply.value("editorialSuggestion").toObject();
        const bool answering=reply.value("readOnlyDisposition")=="answer";
        if(advisory_){
            if(answering&&(!exactKeys(suggestion,{"version","kind","observations"})||suggestion.value("version")!=1||
                !suggestion.value("observations").isArray()||!QStringList{"palette_consistency_trial","palette_contrast_trial","palette_preserve_trial","visual_continuity_review"}.contains(suggestion.value("kind").toString())))return {};
            if(!answering&&(reply.contains("editorialSuggestion")||!reply.value("readEvidenceSelections").toArray().isEmpty()))return {};
        }else if(reply.contains("editorialSuggestion"))return {};
        QSet<QString> seen;QJsonArray rows,decodedSuggestionIds;
        for(auto v:reply.value("readEvidenceSelections").toArray()){
            auto row=v.toObject();const auto alias=row.value("id").toString();const auto actual=byAlias_.value(alias);
            if(!exactKeys(row,{"id","modality","startMs","endMs","literal"})||actual.isEmpty()||seen.contains(alias))return {};
            const auto wire=wireByAlias_.value(alias);
            for(auto k:{"modality","startMs","endMs","literal"})if(row.value(k)!=wire.value(k))return {};
            if(advisory_){
                if(!suggestion.value("observations").toArray().contains(alias))return {};
                decodedSuggestionIds.append(actual.value("id"));
            }
            seen.insert(alias);row["id"]=actual.value("id");row["literal"]=actual.value("literal");rows.append(row);
        }
        if(advisory_&&answering&&(rows.isEmpty()||rows.size()>2||suggestion.value("observations").toArray().size()!=rows.size()))return {};
        if(!current())return {};
        QJsonObject result{{"reply",reply.value("reply")},{"commands",QJsonArray{}},{"creativeReadRawCommands",QJsonArray{}},
            {"readEvidenceRejected",false},{"readOnlyDisposition",reply.value("readOnlyDisposition")},{"readEvidenceSelections",rows}};
        if(advisory_&&answering)result["editorialSuggestion"]=QJsonObject{{"version",1},{"kind",suggestion.value("kind")},{"observations",decodedSuggestionIds}};
        return result;
    }
};
} // namespace ProviderReadAlias
