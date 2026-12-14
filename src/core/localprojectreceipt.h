#pragma once
#include "store.h"

// Read-only proof: an ordinary "done" ACK, an unrelated revision, or an old
// project that merely happens to be trashed never proves this job wrote anything.
namespace LocalProjectReceipt {
enum class State { Pending, Saved, Changed, Unverified };
inline State inspect(const Store &db, const QJsonObject &job) {
    if (job["stage"]!="execute" || !job.contains("localProjectCommand")) return State::Pending;
    const auto expected=job["localProjectCommand"].toObject();
    const auto commands=job["commands"].toArray();
    const auto pid=job["projectId"].toString(), target=expected["projectId"].toString(), id=job["id"].toString();
    const auto type=expected["type"].toString();
    if (commands.size()!=1 || expected.size()!=2 || id.isEmpty() || pid.isEmpty() || target.isEmpty() ||
        job["scope"]!=pid || (type!="trashProject" && type!="restoreProject") ||
        (type=="trashProject" && target!=pid) || !job["targetPilotEligible"].toBool() ||
        job["adviceOnly"].toBool() || job["manager"].toBool() || job["batch"].toBool() ||
        job["verifiedEditing"].toBool() || job["wantsExport"].toBool() || !job["exportPlan"].toArray().isEmpty() ||
        job["timelineRebuildTarget"].isString()) return State::Unverified;
    auto command=commands.first().toObject();
    const auto stepId=command.take("stepId").toString();
    if (stepId.isEmpty() || command!=expected || !job["localProjectRevision"].isDouble()) return State::Unverified;
    const auto step=id+"/"+stepId;
    const bool ack=db.applied(step), delta=db.applied("delta/"+target+"/"+step);
    const auto index=job["index"].toInt(-1);
    if (!ack && !delta && index==0) return State::Pending;
    if (!ack || !delta || index<0 || index>1) return State::Unverified;
    const auto doc=db.get("documents",target);
    const auto rev=doc["revision"].toInteger(-1);
    return rev>0 && rev-1==job["localProjectRevision"].toInteger(-1) &&
        (type=="trashProject")==!doc["trashedAt"].toString().isEmpty() ? State::Saved : State::Changed;
}
}
