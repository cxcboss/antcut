#pragma once
#include "scopeevidence.h"
#include "typedproposalproof.h"
#include "core/analysisinput.h"
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QRegularExpression>

namespace BinGeometryProof {
// UI-thread-only transient proof; keyed by the owning Studio address.
// No class-layout change, no persistence, no recovery from old jobs.
inline QHash<const void*,QHash<QString,QJsonObject>>& inFlight(){static QHash<const void*,QHash<QString,QJsonObject>> entries;return entries;}
inline QHash<QString,QJsonObject>& live(const void*owner){return inFlight()[owner];}
inline void clear(const void*owner){inFlight().remove(owner);}
inline constexpr qint64 byteBudget=2LL*1024*1024*1024;
inline bool requested(const QJsonObject &job){
    return job.value("providerWholeScopeAtSend").toObject().value("constraints").toObject().contains("binGeometry");
}
inline QJsonObject descriptors(const QJsonObject &proof,const QJsonObject&doc){
    if(!proof.value("constraints").toObject().value("binGeometry").isObject()||doc.value("id")!=proof.value("projectId"))return {};
    const auto sources=proof.value("sources").toObject(),digests=proof.value("emptyCreativeSourceDigests").toObject();
    if(sources.isEmpty()||sources.size()>64||sources.keys()!=digests.keys())return {};
    static const QRegularExpression sha(QStringLiteral("^[a-f0-9]{64}$"));
    QJsonObject out;qint64 bytes=0;QSet<QString> seen;
    for(auto v:doc.value("assets").toArray()){
        const auto a=v.toObject();const auto id=a.value("id").toString();
        if(id.isEmpty()||seen.contains(id))return {};seen.insert(id);
        if(!sources.contains(id))continue; // excluded/undefined sources are never opened
        const auto d=sources.value(id).toObject();
        const auto path=d.value("path").toString(),signature=d.value("signature").toString(),digest=digests.value(id).toString();
        if(path.isEmpty()||a.value("path")!=path||signature.isEmpty()||!sha.match(digest).hasMatch()||
           a.value("contentId")!=digest||a.value("contentSignature")!=signature||analysisFileSignature(path)!=signature)return {};
        const QFileInfo f(path);const auto size=f.size();
        const auto stamp=ProposalSourceProof::nativeFileStamp(path);
        if(!f.isFile()||size<=0||size>byteBudget-bytes||stamp.isEmpty())return {};
        bytes+=size;out[id]=QJsonObject{{"path",path},{"signature",signature},{"sha256",digest},{"objectStamp",stamp},{"bytes",size}};
    }
    return out.size()==sources.size()?out:QJsonObject{};
}
inline bool matches(const QJsonObject&descriptors,const QJsonObject&hashed){
    if(descriptors.isEmpty()||descriptors.keys()!=hashed.keys())return false;
    for(auto it=descriptors.constBegin();it!=descriptors.constEnd();++it){
        const auto d=it.value().toObject(),h=hashed.value(it.key()).toObject();
        if(h.size()!=4||h.value("sha256")!=d.value("sha256")||h.value("signature")!=d.value("signature")||
           h.value("objectStamp")!=d.value("objectStamp")||h.value("bytes")!=d.value("bytes"))return false;
    }
    return true;
}
inline QJsonObject binding(const QJsonObject&job,const QJsonObject&doc,const QJsonObject&command,quint64 epoch,const QJsonObject&hashed){
    return {{"jobId",job.value("id")},{"projectId",doc.value("id")},{"epoch",qint64(epoch)},
        {"beforeHash",ScopeEvidence::snapshotHash(doc)},{"proofHash",ScopeEvidence::snapshotHash(job.value("providerWholeScopeAtSend").toObject())},
        {"commandHash",ScopeEvidence::snapshotHash(command)},{"sourceProof",hashed}};
}
using Held=QHash<QString,std::shared_ptr<ProposalSourceProof::LiveFile>>;
inline bool hold(const QJsonObject&ds,const QJsonObject&hashed,Held&held){
    if(!matches(ds,hashed))return false;
    for(auto it=ds.constBegin();it!=ds.constEnd();++it){
        const auto d=it.value().toObject();
        const auto file=ProposalSourceProof::holdNativeFile(d.value("path").toString(),d.value("objectStamp").toString());
        if(!file)return false;held[it.key()]=file;
    }
    return held.size()==ds.size();
}
inline bool current(const QJsonObject&ds,const Held&held){
    if(ds.isEmpty()||ds.size()!=held.size())return false;
    for(auto it=ds.constBegin();it!=ds.constEnd();++it){
        const auto d=it.value().toObject();
        if(!ProposalSourceProof::nativeFileCurrent(held.value(it.key()),d.value("path").toString(),d.value("objectStamp").toString()))return false;
    }
    return true;
}
}
