#pragma once
// Ordinary first-draft history only. No permissions flow out of this file.
#include "studio.h"
#include "common.h"
#include "core/sourceunderstandingcatalog.h"
#include "core/sourceunderstandingplan.h"
#include "core/timelineunderstanding.h"
#include "ownerauthorityexclusive.h"
#include <QDateTime>
#include <utility>

namespace SelectedPlanHistory {
namespace T=TimelineUnderstandingProjection;
namespace C=SourceUnderstandingCatalog;

inline bool primaryVideo(const QJsonObject &row) {
    const auto lane=row.value("videoLane");
    return row.value("track")=="video" && row.value("disabled")!=true &&
           (lane.isUndefined() || lane.isNull() || lane=="");
}

struct Index {
    QHash<QString,qsizetype> order;
    QJsonArray clips;
    QString firstVisible;
    bool build(const QJsonObject &doc) {
        QHash<QString,QJsonObject> assets;
        if (!T::exactRowMap(doc.value("assets").toArray(),assets)) return false;
        clips=doc.value("clips").toArray();
        qint64 earliest=T::maxMs;
        for (qsizetype i=0;i<clips.size();++i) {
            const auto row=clips.at(i).toObject();
            const auto id=row.value("id").toString(), asset=row.value("assetId").toString();
            const auto span=T::range(row,"startMs","durationMs");
            if (!T::safeId(id) || order.contains(id) || !span ||
                (row.contains("disabled") && !row.value("disabled").isNull() && !row.value("disabled").isBool()) ||
                (!asset.isEmpty() && !assets.contains(asset))) return false;
            order.insert(id,i);
            if (row.value("track")=="subtitle" && row.value("disabled")!=true &&
                row.value("text").isString() && !row.value("text").toString().isEmpty()) {
                if (span->start<earliest) { earliest=span->start; firstVisible=id; }
                else if (span->start==earliest) firstVisible.clear();
            }
        }
        return true;
    }
    QJsonObject row(const QString &id) const { return clips.at(order.value(id)).toObject(); }
    qint64 ordinal(const QString &id) const { return qint64(order.value(id,-1)+1); }
    QJsonObject selection(const QStringList &ids,const QString &primary) const {
        const QJsonObject unknown{{"kind","unknown"},{"count",qint64(ids.size())}};
        if (!ids.contains(primary) || !order.contains(primary)) return unknown;
        if (ids.size()==1) return {{"kind","single"},{"ordinal",ordinal(primary)}};
        if (ids.size()!=2 || ids.first()==ids.last() || !order.contains(ids.first()) ||
            !order.contains(ids.last())) return unknown;
        auto l=ids.first(), r=ids.last();
        if (row(l).value("startMs").toInteger()>row(r).value("startMs").toInteger()) std::swap(l,r);
        const auto left=row(l), right=row(r);
        const auto a=T::range(left,"startMs","durationMs"), b=T::range(right,"startMs","durationMs");
        if (!primaryVideo(left) || !primaryVideo(right) || !a || !b || a->end!=b->start) return unknown;
        for (auto k:{"transition","transitionHold"})
            for (const auto &v:{left.value(k),right.value(k)})
                if (!v.isUndefined() && !v.isNull()) return unknown;
        for (const auto &v:clips) {
            const auto other=v.toObject();
            if (!primaryVideo(other) || ids.contains(other.value("id").toString())) continue;
            const auto span=T::range(other,"startMs","durationMs");
            if (!span || (span->start<b->end && span->end>a->start)) return unknown;
        }
        return {{"kind","adjacent_primary_pair"},{"left",ordinal(l)},{"right",ordinal(r)},
                {"primary",ordinal(primary)},{"seamMs",a->end}};
    }
};

// Only a narrow, reversible native-user suffix: ordinary clip fields plus
// newly inserted subtitles. Break at asset changes, identity reuse, cuts
// which delete/reinsert occurrences, unrecognized actors or invalid replay.
struct Manual {
    QSet<QPair<QString,QString>> seen;
    QSet<QString> seenInsertions;
    QJsonArray fields, insertions;
    qint64 minimumAdvance=0;
    bool replayObserved=false;

    static bool disabledValue(const QJsonValue &v) { return v.isUndefined() || v.isNull() || v.isBool(); }

    bool fact(const QString &id,const QString &field,const QJsonValue &value,
              const QJsonObject &entry,const Index &live,bool fromInsertion) {
        const auto token=qMakePair(id,field);
        if (seen.contains(token)) return true; // latest active writer, even for O -> X -> O
        const auto row=live.row(id);
        if (value!=row.value(field) || fields.size()+insertions.size()>=128) return false;
        QJsonObject f{{"ordinal",live.ordinal(id)},{"field",field},{"seq",entry.value("seq")},
                      {"redone",entry.value("undoOrder").toInteger()>0},{"fromInsertion",fromInsertion}};
        if (field=="text") {
            // Return only the field's presence, never a literal, digest, or length.
            if (!value.isString() && !value.isUndefined() && !value.isNull()) return false;
        } else if (field=="disabled") {
            if (!disabledValue(value)) return false;
            f["effectiveDisabled"]=value==true;
        } else if (!(field=="sourceDurationMs" && (value.isUndefined() || value.isNull()))) {
            const qint64 min=(field=="durationMs" || field=="sourceDurationMs") ? 1 : 0;
            if (!T::integer(value,min)) return false;
            f["currentMs"]=value;
        }
        if (row.value("track")=="subtitle") f["firstVisible"]=id==live.firstVisible;
        f["valueState"]=value.isUndefined() ? QStringLiteral("unset") :
                        value.isNull() ? QStringLiteral("explicit_null") : QStringLiteral("value");
        seen.insert(token);
        fields.append(f);
        return true;
    }

    bool activeFacts(const QJsonArray &patch,const QJsonObject &entry,const Index &live) {
        for (const auto &v:patch) {
            const auto p=v.toObject();
            const auto id=p.value("id").toString(), key=p.value("field").toString();
            if (!live.order.contains(id)) return false;
            const auto row=live.row(id);
            const auto track=row.value("track");
            if (!p.contains("field")) {
                // Lifetime is separate from any of the inserted row's fields.
                // A later edit of text/timing/visibility cannot obscure it.
                if (track!="subtitle" || seenInsertions.contains(id) || fields.size()+insertions.size()>=128)
                    return false;
                seenInsertions.insert(id);
                insertions.append(QJsonObject{{"ordinal",live.ordinal(id)},{"seq",entry.value("seq")},
                    {"redone",entry.value("undoOrder").toInteger()>0},{"firstVisible",id==live.firstVisible}});
                const auto inserted=p.value("after").toObject();
                for (const QString &field:{QStringLiteral("text"),QStringLiteral("startMs"),
                                          QStringLiteral("durationMs"),QStringLiteral("disabled")}) {
                    // A missing insertion-time field is a default, not a recorded unset.
                    if (inserted.contains(field) && !fact(id,field,inserted.value(field),entry,live,true)) return false;
                }
                continue;
            }
            const bool caption=track=="subtitle" &&
                (key=="text" || key=="disabled" || key=="startMs" || key=="durationMs");
            const bool boundary=track=="video" &&
                (key=="startMs" || key=="inMs" || key=="durationMs" || key=="sourceDurationMs");
            if ((caption || boundary) && !fact(id,key,p.value("after"),entry,live,false)) return false;
        }
        return true;
    }

    bool visit(const QJsonObject &entry,const Index &live,QJsonObject &shadow) {
        if (entry.value("actor")!="用户" || entry.value("round")!="") return false;
        const auto patch=entry.value("patch").toArray();
        const bool inactive=entry.value("undone")==true || entry.value("retired")==true;
        const bool replayed=entry.value("undoOrder").toInteger()>0;
        if (patch.isEmpty() || (inactive && !replayed)) return false;
        for (const auto &v:patch) {
            const auto p=v.toObject();
            const auto id=p.value("id").toString();
            if (p.value("space")!="clips" || !T::safeId(id)) return false;
            if (!p.contains("field")) {
                const auto inserted=p.value("after").toObject();
                if (p.contains("before") || inserted.value("track")!="subtitle" || inserted.value("id")!=id ||
                    !T::integer(p.value("index")) || (inactive && live.order.contains(id))) return false;
                continue; // true row insertion only; never infer it from a missing scalar
            }
            const auto key=p.value("field").toString();
            if (key.isEmpty() || key=="assetId" || key=="id" || key=="track" || key=="videoLaneOrder" ||
                (p.contains("subfield") && key!="look") || (!p.contains("before") && !p.contains("after")))
                return false;
            for (auto k:{"before","after"}) {
                const auto value=p.value(k);
                if ((key=="startMs" || key=="durationMs" || key=="inMs") &&
                    !T::integer(value,key=="durationMs" ? 1 : 0)) return false;
                if (key=="disabled" && !disabledValue(value)) return false;
                if (key=="videoLane" && !value.isUndefined() && !value.isNull() && value!="") return false;
            }
        }

        // One original commit per supported user row, and undo/redo can only
        // touch these empty-round rows singly. Only the existence of a last
        // replay is known; never count using undoOrder or any seq difference.
        const qint64 advance=1+(inactive ? 1 : replayed ? 2 : 0);
        if (inactive) {
            minimumAdvance+=advance;
            replayObserved=true;
            return true;
        }
        auto prior=shadow;
        if (Edit::replay(prior,patch,true)!=0 || Edit::diff(prior,shadow)!=patch) return false;
        auto again=prior;
        if (Edit::replay(again,patch,false)!=0 || again!=shadow) return false;
        auto verified=*this;
        if (!verified.activeFacts(patch,entry,live)) return false;
        verified.minimumAdvance+=advance;
        verified.replayObserved|=replayed;
        *this=std::move(verified);
        shadow=std::move(prior);
        return true;
    }
};

// Cross-check completed rows, not planExitRows(): the latter admits RUNNING
// owners for terminalization and must never be relaxed to accept a done owner.
template<class TerminalReply>
inline bool completed(const Store &db,const QString &project,const QString &id,const QJsonArray &patch,
                      QJsonObject &grant,QJsonObject &consent,QJsonObject &receipt,TerminalReply terminalReply) {
    const QString reservations="ordinarySelectedPlan/v1/reservations";
    const auto seal=db.get(reservations,"job/"+id);
    const auto mid=seal.value("owner").toString();
    if (!C::id(mid) || mid==id || seal.size()!=5 || seal.value("version")!=1 ||
        seal.value("job")!=id || seal.value("project")!=project ||
        db.get(reservations,"owner/"+mid)!=seal) return false;
    const auto job=db.get("jobs",id), owner=db.get("chat/"+project,mid);
    grant=job.value("sourceUnderstandingMultiRoleGrant").toObject();
    consent=job.value("sourceUnderstandingMultiRoleCommitGrant").toObject();
    receipt=db.get("sourceUnderstandingMultiRole/v1/nativeReceipts",id);
    const auto identity=C::hash(grant);
    const auto rev=receipt.value("afterRevision").toInteger(-1);
    if (job.value("id")!=id || job.value("scope")!=project || job.value("projectId")!=project ||
        job.value("messageId")!=mid || job.value("status")!="completed" ||
        job.value("progress")!=1 || job.value("phase")!="已完成" ||
        job.value("stage")!="multirole_native_committed" || job.value("outcomeVerified")!=true ||
        job.contains("outcomeNotVerified") || job.contains("outcomePartial") || job.contains("timelineRebuildTarget") ||
        job.value("savedTimelineEdit")!=true || job.value("verifiedEditing")!=true || job.value("verifiedRevision")!=rev ||
        job.value("requiresTimelineEdit")!=true || job.value("wantsExport")!=false || job.value("manager")!=false ||
        job.value("adviceOnly")!=false || job.value("commands")!=QJsonArray{} ||
        // terminalReply independently binds this sole head via the
        // owner index and rejects both duplicates and missing coverage.
        db.get("jobHeads",id)!=jobSummary(job) ||
        !db.hasSingleActiveAIRoundEdit(project,id) ||
        !db.applied("sourceUnderstandingMultiRole/native/"+id)) return false;
    for (auto k:{"ordinarySelectedPlanVersion","mixedCompositionVersion","localEvidenceOnly",
                 "createdAt","connectionId","requestedModel","sourceUnderstandingMultiRoleGrant",
                 "sourceUnderstandingMultiRoleCommitGrant","sourceUnderstandingMultiRoleRoute"})
        if (!job.contains(k) || job.value(k)!=owner.value(k)) return false;
    if (owner.value("id")!=mid || owner.value("status")!="done" || owner.value("role")!="user" ||
        owner.value("localEvidenceOnly")!=true || owner.value("ordinarySelectedPlanVersion")!=1 ||
        owner.value("mixedCompositionVersion")!=1 || owner.value("sourceUnderstandingMultiRoleRoute").toObject().isEmpty() ||
        owner.value("sourceUnderstandingMultiRoleSelection")!=without(grant,{"job","epoch"}) ||
        owner.value("text")!=grant.value("goal") || job.value("prompt")!=grant.value("goal") ||
        job.value("prompt").toString().isEmpty() || job.value("createdAt").toString().isEmpty() ||
        job.value("connectionId").toString().isEmpty() || job.value("requestedModel").toString().isEmpty() ||
        !OwnerAuthorityExclusive::only(OwnerAuthorityExclusive::Family::MixedComposition,job,owner)) return false;
    return rev>0 && grant.value("version")==1 && grant.value("project")==project &&
        grant.value("job")==id && grant.value("owner")==mid && grant.value("ordinary")==1 &&
        C::fingerprint(grant.value("ordinaryBatch").toString()) && seal.value("identity")==identity &&
        consent.value("version")==1 && consent.value("authorityHash")==identity &&
        receipt.value("version")==1 && receipt.value("projectId")==project &&
        receipt.value("jobId")==id && receipt.value("ownerId")==mid &&
        receipt.value("authorityHash")==identity && receipt.value("nativeConsentHash")==C::hash(consent) &&
        C::fingerprint(receipt.value("ordinaryReviewHash").toString()) &&
        C::fingerprint(receipt.value("sourceGuardHash").toString()) &&
        C::fingerprint(receipt.value("beforeHash").toString()) && C::fingerprint(receipt.value("afterHash").toString()) &&
        receipt.value("beforeRevision")==rev-1 && grant.value("revision")==rev-1 &&
        receipt.value("beforeHash")==grant.value("documentHash") &&
        receipt.value("patchHash")==C::hash(QJsonObject{{"patch",patch}}) &&
        job.value("sourceUnderstandingMultiRoleNativeReceipt")==C::hash(receipt) && terminalReply(job);
}

inline bool nativeUpdatedAt(const QString &stamp) {
    if (stamp.size()!=24 || !stamp.endsWith(QLatin1Char('Z'))) return false;
    const auto dt=QDateTime::fromString(stamp,Qt::ISODateWithMs);
    // Validate the exact native Qt UTC spelling; the hash always consumes
    // the supplied original string, not a normalized or synthesized value.
    return dt.isValid() && dt.toUTC().toString(Qt::ISODateWithMs)==stamp;
}
inline bool exactTimes(const ReplayClock &clock,const QJsonObject &receipt,
                       QJsonObject before,QJsonObject after) {
    if (clock.receiptDigest!=C::hash(receipt) ||
        !nativeUpdatedAt(clock.before) || !nativeUpdatedAt(clock.after)) return false;
    before["revision"]=receipt.value("beforeRevision"); before["updatedAt"]=clock.before;
    after["revision"]=receipt.value("afterRevision"); after["updatedAt"]=clock.after;
    return ScopeEvidence::snapshotHash(before)==receipt.value("beforeHash") &&
           ScopeEvidence::snapshotHash(after)==receipt.value("afterHash");
}

template<class Associations,class TerminalReply,class ResolveClock>
QJsonObject projectHistory(const Store &db,const QJsonObject &doc,const QJsonArray &rows,bool capped,
        const QStringList &selection,const QString &primary,Associations checkAssociations,
        TerminalReply terminalReply,ResolveClock resolveClock) {
    Index live;
    if (!live.build(doc)) return {};
    const auto project=doc.value("id").toString();
    const auto revision=doc.value("revision").toInteger(-1);
    QJsonObject out{{"readOnly",true},{"authorization","none"},{"protect","entire_current_document"},
                    {"revision",revision},{"selection",live.selection(selection,primary)}};
    const auto status=[&](const QString &reason) { out["state"]=reason; return out; };
    Manual manual;
    auto shadow=doc;
    QJsonObject root;
    bool stopped=false;
    for (const auto &v:rows) {
        const auto entry=v.toObject();
        if (entry.value("actor")=="AI") { root=entry; break; }
        if (!manual.visit(entry,live,shadow)) { stopped=true; break; }
    }
    // Independently verified recent prefix only, even without a usable parent.
    // Absence never means editable or that a field was never touched.
    out["recentActiveUserFields"]=manual.fields;
    out["activeManualCaptionInsertions"]=manual.insertions;
    if (stopped) return status("unresolved_manual_history");
    if (capped) return status("history_limit");
    if (root.isEmpty()) return status("no_native_parent");
    if (root.value("undone")==true || root.value("retired")==true) return status("inactive_parent");
    const auto id=root.value("round").toString();
    const auto patch=root.value("patch").toArray();
    QJsonObject grant,consent,receipt;
    if (!C::id(id) || !completed(db,project,id,patch,grant,consent,receipt,terminalReply))
        return status("native_rows_unconfirmed");
    const auto base=receipt.value("afterRevision").toInteger();
    // An admitted root is the sole row of its own round; it cannot
    // share an undo version with an empty-round user row. A redone root
    // therefore contributes at least its own undo+redo (not its first commit).
    if (root.value("undoOrder").toInteger()>0) { manual.minimumAdvance+=2; manual.replayObserved=true; }
    // undoOrder records only the LAST replay, never the exact revision chain.
    if (revision<base || revision-base<manual.minimumAdvance ||
        (!manual.replayObserved && revision-base!=manual.minimumAdvance)) return status("revision_gap");
    if (!checkAssociations(db,grant,consent,receipt,shadow,patch)) return status("native_source_mismatch");
    auto before=shadow;
    if (Edit::replay(before,patch,true)!=0 || !SourceUnderstandingPlan::emptyDraft(before))
        return status("nonempty_or_conflicting_origin");
    auto again=before;
    if (Edit::replay(again,patch,false)!=0 || again!=shadow) return status("origin_replay_mismatch");
    out["receiptRevision"]=base;
    out["replayObserved"]=manual.replayObserved;
    out["eventRevisions"]="not_recorded"; // seq and undoOrder are never revisions
    const auto links=receipt.value("authoredAssociations").toObject();
    for (auto it=links.constBegin();it!=links.constEnd();++it)
        if (it.value().toObject().value("ordinal")==1 && live.order.contains(it.key()))
            out["originalFirstCaptionOrdinal"]=live.ordinal(it.key());
    if (revision==base && ScopeEvidence::snapshotHash(doc)!=receipt.value("afterHash"))
        return status("current_receipt_mismatch");
    const auto clock=resolveClock(receipt);
    if (!clock && receipt.contains("ordinaryReplayClock")) return status("historical_clock_invalid");
    if (!clock) return status(revision==base ? "exact_current_head_no_before_clock"
                                             : "structural_replay_only_missing_clocks");
    if (!exactTimes(*clock,receipt,before,shadow)) return status("historical_hash_mismatch");
    return status("both_historical_snapshots_match");
}
} // namespace SelectedPlanHistory
