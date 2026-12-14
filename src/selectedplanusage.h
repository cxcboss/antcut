#pragma once
#include "core/store.h"
#include "core/diagnostics.h"

// Local accounting only. Nothing in this namespace grants a send, candidate,
// edit or retry. The native ordinary planner has one job per one-shot review.
namespace SelectedPlanUsage {
enum class Step { Approved, NotDispatched, Dispatched, LocalRefusal, Response, Refusal };
inline const QString approvalWriteFailed = QStringLiteral("无法保存用量记录");
inline const QString approvalWriteFailedCode = QStringLiteral("usage_write_failed");

inline bool unresolved(const QJsonObject &row) {
    const auto state = row.value("selectedPlanState");
    return (state == "approved" || state == "dispatched") &&
           row.value("id") == QStringLiteral("selected-plan/") + row.value("jobId").toString();
}

struct Attempt {
    QString job, project, connection, model;

    static Attempt from(const QJsonObject &owner) {
        if (owner.value("ordinarySelectedPlanVersion") != 1) return {};
        return {owner.value("id").toString(), owner.value("projectId").toString(),
                owner.value("connectionId").toString(), owner.value("requestedModel").toString()};
    }

    // Approval and local handoff omit all counters. A checked response can
    // settle either state if recording the intervening handoff failed.
    void record(Store &db, Step step, const QJsonObject &counts = {}) const {
        const bool settled = step == Step::Response || step == Step::Refusal;
        const QString state = step == Step::Approved ? "approved" : step == Step::NotDispatched ? "not_dispatched" :
                              step == Step::Dispatched ? "dispatched" : step == Step::LocalRefusal ? "local_refusal" :
                              step == Step::Response ? "response" : "refusal";
        const auto id = QStringLiteral("selected-plan/") + job;
        const QJsonObject base{{"id", id}, {"jobId", job}, {"projectId", project}, {"connectionId", connection},
                               {"provider", "api"}, {"model", model}, {"operation", "plan"}};
        try {
            if (job.isEmpty() || project.isEmpty() || connection.isEmpty() || model.isEmpty() ||
                db.writeTransactionActive() || (step == Step::Refusal && counts.size() != 3) ||
                (settled && (counts.value("provider") != "api" || counts.value("model") != model ||
                             counts.value("remoteRequests") != 1)))
                throw StoreError("invalid ordinary plan accounting");
            db.transaction([&] {
                auto prior = db.get("usage", id);
                const bool exists = !prior.isEmpty();
                const auto previous = prior.take("selectedPlanState");
                const auto stamp = prior.take("createdAt").toString();
                if (step == Step::Approved) {
                    if (exists)
                        throw StoreError("ordinary plan accounting conflict");
                } else if (prior != base || stamp.isEmpty() ||
                           !(previous == "approved" ||
                             (previous == "dispatched" && (settled || step == Step::LocalRefusal)))) {
                    throw StoreError("ordinary plan accounting conflict");
                }

                if (step == Step::NotDispatched || step == Step::LocalRefusal) {
                    // Exact local failures only. Stop, timeout and network
                    // errors are not proof the request stayed local.
                    db.erase("usage", id);
                    return;
                }
                auto row = base;
                row["selectedPlanState"] = state;
                row["createdAt"] = step == Step::Dispatched ? stamp : nowISO();
                if (settled) {
                    row["connectionName"] = db.get("connections", connection).value("name").toString();
                    row["projectName"] = db.get("projects", project).value("name");
                    for (const auto *field : {"remoteRequests", "input", "output", "cached"}) {
                        if (!counts.contains(field)) continue;
                        const auto n = counts.value(field).toInteger(-1);
                        if (n < 0 || n > 1000000000)
                            throw StoreError("invalid ordinary plan usage");
                        row[field] = n;
                    }
                }
                db.put("usage", id, row);
            });
        } catch (...) {
            Diagnostics::record("usage.selected_plan", {{"jobId", Diagnostics::id(job)}, {"stage", state},
                                {"status", "failed"}, {"reason", "usage_write_failed"}}, Diagnostics::Level::Warning);
            throw;
        }
        Diagnostics::record("usage.selected_plan", {{"jobId", Diagnostics::id(job)}, {"stage", state}, {"status", "recorded"}});
    }
};
} // namespace SelectedPlanUsage
