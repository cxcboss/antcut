#pragma once
#include "selectionintentwire.h"
#include "provideropaquefinite.h"
#include "sourceunderstandingplanproof.h"
#include "providerturnaliascodec.h"
#include "providerfinalegressguard.h"
#include "providergenericaliaspilot.h"
#include "projectroute.h"
#include "core/store.h"
#include <QFileInfo>
#include <QUrl>

// Native local-only admission and projection. The caller must obtain actual
// explicit UI consent; this struct cannot independently authenticate it.
namespace SelectionIntentProposal {
inline const QString claimKey="readOnlyIntentProposalAtSend",space="readonlyIntentProposal/v1",
    stage="readonly_intent_prepare",mode="read_only_intent_proposal_v1";
inline bool enabled(){return qgetenv("ANTCUT_READONLY_INTENT_PROPOSAL_ENABLE")=="1";}
inline bool eligible(const QJsonObject&a){
    const auto kind=a.value("kind").toString();auto n=a.value("durationMs");
    return a.value("id").isString()&&!a.value("id").toString().isEmpty()&&a.value("imported")==true&&
        Edit::isImportedAsset(a)&&!a.value("generated").toBool()&&!a.contains("audioLibrary")&&
        !a.contains("generatedSound")&&!a.contains("stemModel")&&!a.contains("motion")&&
        (kind=="video"||kind=="audio"||kind=="subtitle")&&
        (SelectionIntentWire::number(n,1,86400000)||(kind=="subtitle"&&(n.isUndefined()||n.isNull()||n==0)));
}
inline bool privateIntent(const QString&raw,const QJsonObject&doc){
    if(ProviderRequest::privateText(raw)||SourceUnderstandingPlanProof::privatePrompt(raw,doc)||
       ProviderOpaqueFinite::containsPrivateIdentity(raw,doc))return true;
    // Selection-only means no named references. Even a short unquoted
    // literal from ANY current row may not leak into this purpose.
    auto text=raw.normalized(QString::NormalizationForm_C).toCaseFolded();
    const auto contains=[&](const QString&mark){
        return !mark.isEmpty()&&text.contains(mark.normalized(QString::NormalizationForm_C).toCaseFolded());
    };
    if(contains(doc.value("name").toString()))return true;
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();const QFileInfo f(row.value("path").toString());
        for(auto value:{row.value("name").toString(),row.value("fileName").toString(),f.fileName(),f.completeBaseName()})
            if(contains(value))return true;
    }
    return false;
}
inline QJsonObject candidate(const QJsonObject&projection,const QByteArray&raw){
    if(raw.isEmpty()||raw.size()>SelectionIntentWire::maxBytes)return {};
    auto c=ProviderTurnAliasCodec::strictRaw(raw);
    return SelectionIntentWire::candidate(SelectionIntentWire::inspect(projection),c)?c:QJsonObject{};
}
// Only literal IPv4 loopback, explicit port and no credential. This source
// pilot cannot be used with a live online model before native broker gates.
inline QJsonObject transport(const QJsonObject&config){
    if(config.value("hasKey").toBool()||!config.value("apiKey").toString().isEmpty())return {};
    auto c=ProviderGenericAliasPilot::connection(config);
    const QUrl u(c.value("endpoint").toString());
    if(c.isEmpty()||!c.value("endpoint").toString().startsWith("http://127.0.0.1:")||u.scheme()!="http"||u.host()!="127.0.0.1"||u.port()<=0||
       !c.value("apiKey").toString().isEmpty()||
       !QStringList{"","/","/v1","/v1/","/chat/completions","/v1/chat/completions"}.contains(u.path(QUrl::FullyEncoded)))return {};
    c.remove("apiKey");return c;
}
struct Frozen {QJsonObject wire;QHash<QString,QString> sourceByAlias;};
inline Frozen freeze(const QString&raw,const QJsonObject&doc,const QStringList&chosen){
    if(raw.trimmed().isEmpty()||raw.size()>SelectionIntentWire::maxText||privateIntent(raw,doc)||
       !doc.value("assets").isArray()||chosen.isEmpty()||chosen.size()>SelectionIntentWire::maxSources||
       !doc.value("clips").isArray()||!doc.value("clips").toArray().isEmpty())return {};
    QHash<QString,QJsonObject> byId;QSet<QString> ids,aliases;
    for(auto v:doc.value("assets").toArray()){
        auto a=v.toObject();auto id=a.value("id").toString();
        if(id.isEmpty()||byId.contains(id))return {};byId[id]=a;
    }
    Frozen f;QJsonArray sources,slotRows;
    const auto fresh=[&](QChar c){auto x=ProviderOpaqueFinite::randomAlias(c);if(aliases.contains(x))return QString{};aliases.insert(x);return x;};
    auto turn=fresh(u'T');if(turn.isEmpty())return {};
    for(auto id:chosen){
        if(ids.contains(id)||!eligible(byId.value(id)))return {};ids.insert(id);
        auto row=byId.value(id);auto source=fresh(u'S');if(source.isEmpty())return {};
        auto duration=row.value("durationMs");if(!SelectionIntentWire::number(duration,1,86400000))duration=QJsonValue(QJsonValue::Null);
        sources.append(QJsonObject{{"source",source},{"kind",row.value("kind")},{"durationMs",duration}});
        f.sourceByAlias[source]=id;
        for(int i=0;i<3;++i){auto ref=fresh(u'R');if(ref.isEmpty())return {};slotRows.append(QJsonObject{{"ref",ref},{"source",source}});}
    }
    f.wire={{"version",1},{"mode","selection_only"},{"turn",turn},{"writeAuthority",false},{"sourceEvidence","not_qualified"},
        {"intentText",raw},{"sources",sources},{"slots",slotRows}};
    if(!SelectionIntentWire::inspect(f.wire)||ProviderOpaqueFinite::containsPrivateIdentity(f.wire,doc)||
       QJsonDocument(f.wire).toJson(QJsonDocument::Compact).size()>SelectionIntentWire::maxBytes)return {};
    return f;
}
inline bool ownerMarked(const Store&db,const QJsonObject&o){
    auto id=o.value("id").toString();
    return o.contains(claimKey)||(!id.isEmpty()&&!db.get(space,"owner/"+id).isEmpty());
}
inline bool marked(const Store&db,const QJsonObject&j){
    auto id=j.value("id").toString(),mid=j.value("messageId").toString(),pid=j.value("scope").toString();
    return j.contains(claimKey)||j.value("authorityMode")==mode||j.value("stage")==stage||
        (!id.isEmpty()&&!db.get(space,"job/"+id).isEmpty())||
        (!mid.isEmpty()&&(!db.get(space,"owner/"+mid).isEmpty()||ownerMarked(db,db.get("chat/"+pid,mid))));
}
}
