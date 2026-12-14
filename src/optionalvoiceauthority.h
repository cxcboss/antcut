#pragma once

#include "scopeevidence.h"
#include "core/analysisinput.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

// Omission is never write authority. Protect existing voice/subtitle rows
// in their native relative array order (overlay order can be significant),
// together with each referenced existing voice asset and its live signature.
namespace OptionalVoiceAuthority {
inline QString peerHash(const QJsonObject&doc){
    QJsonArray rows,assets;
    QSet<QString> clipIds,assetIds,seenAssets;
    for(auto v:doc["clips"].toArray()){
        const auto row=v.toObject();const auto id=row["id"].toString();
        if(id.isEmpty()||clipIds.contains(id))return {};clipIds.insert(id);
        if(row["track"]!="voice"&&row["track"]!="subtitle")continue;
        rows.append(row);
        if(row["track"]=="voice"){
            const auto aid=row["assetId"].toString();if(aid.isEmpty())return {};assetIds.insert(aid);
        }
    }
    QSet<QString> allAssetIds;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();const auto id=a["id"].toString();
        if(id.isEmpty()||allAssetIds.contains(id))return {};allAssetIds.insert(id);
        if(!assetIds.contains(id))continue;
        const auto signature=analysisFileSignature(a["path"].toString());
        if(signature.isEmpty())return {};
        assets.append(QJsonObject{{"asset",a},{"signature",signature}});seenAssets.insert(id);
    }
    if(seenAssets!=assetIds)return {};
    return ScopeEvidence::snapshotHash(QJsonObject{{"voiceCaptionRows",rows},{"voiceAssets",assets}});
}
inline bool samePeers(const QJsonObject&doc,const QString&hash){
    return hash.size()==64&&peerHash(doc)==hash;
}
}
