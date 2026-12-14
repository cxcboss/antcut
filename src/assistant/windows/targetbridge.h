#pragma once
#include "antcut_target.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QVector>
#include <limits>
namespace WindowsLocalPlan {
inline AntTargetResultV1 resolveTarget(const QString &prompt,const QJsonObject &req) {
    if (!req["targetPilotEligible"].toBool(true) || req["isSteering"].toBool() || req["manualContinuation"].toBool()
        || req["reviewRevision"].isObject() || req["executionFeedback"].isObject() || req["remainingCommands"].isArray()
        || !(req["executionMode"].toString().isEmpty() || req["executionMode"]=="plan"))
        return {ANT_TARGET_NOT_APPLICABLE,-1,0,0};
    const auto project=req["project"].toObject(),sel=req["selection"].toObject();const auto clips=project["clips"].toArray();
    const auto scope=req["targetSourceAssetId"].toString();const auto mark=req["targetMarkRange"].toObject();
    QSet<QString> selected,ids;
    for(const auto&v:req["selectedClipIds"].toArray())if(!v.toString().isEmpty())selected.insert(v.toString());
    for(const auto&s:{req["selectedClipId"].toString(),req["selection"].toString(),sel["clipId"].toString(),sel["id"].toString()})if(!s.isEmpty()) selected.insert(s);
    QVector<AntTargetClipV1> rows; rows.reserve(clips.size()); bool badIds=false;
    for(const auto&v:clips){const auto c=v.toObject();const auto id=c["id"].toString(),track=c["track"].toString();
      if(id.isEmpty()||ids.contains(id))badIds=true;ids.insert(id);
      const auto start=c["startMs"].toInteger(),dur=c["durationMs"].toInteger();
      const auto end=start<0 || dur<=0 || start>std::numeric_limits<qint64>::max()-dur ? -1 : start+dur;
      const bool off=c["disabled"].toBool()||!c["enabled"].toBool(true);
      rows.append(AntTargetClipV1{start,end,track=="video"?1u:track=="audio"?2u:track=="subtitle"?3u:track=="voice"?4u:0u,
         (selected.contains(id)?1u:0u)|(off?2u:0u)|(!scope.isEmpty()&&c["assetId"]==scope?4u:0u)});
    }
    const uint32_t flags=(!scope.isEmpty()?1u:0u)|(!(selected-ids).isEmpty()?2u:0u)|(req["targetMarkRange"].isObject()?4u:0u);
    const AntTargetContextV1 ctx{req["playheadMs"].toInteger(-1),mark["startMs"].toInteger(),mark["endMs"].toInteger(),flags,0};
    const auto utf8=prompt.toUtf8();
    auto out=antcut_resolve_target_v1(reinterpret_cast<const uint8_t*>(utf8.constData()),size_t(utf8.size()),rows.constData(),size_t(rows.size()),ctx);
    if(out.tag==ANT_TARGET_RESOLVED&&badIds){out.tag=ANT_TARGET_INVALID;out.index=-1;}return out;
}
}
