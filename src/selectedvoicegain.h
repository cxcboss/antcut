#pragma once
#include "legacyscoped.h"

namespace SelectedVoiceGain {
// A reject-only selection witness. The existing exact compiler, owner scope,
// source proof, native shadow and scoped transaction still authorize the write.
inline constexpr auto selectionKey = "localSelectedVoiceGainSelection";

inline bool shape(const LegacyGrammar::Syntax &a) {
    using namespace LegacyGrammar;
    return a.valid && a.operation == Operation::Gain && !a.originalNominalGain &&
           (a.gainMode == GainMode::Set || a.gainMode == GainMode::SetDown || a.gainMode == GainMode::SetUp) &&
           a.reference == Reference::Selection && a.target.ref == Reference::Selection &&
           !a.bareReference && !a.target.bare && a.target.role == "voice" &&
           a.target.ordinal == 0 && !a.target.uniqueRole && a.target.exactName.isEmpty() &&
           a.target.prior == PriorAction::None && a.target.referenceRole.isEmpty();
}

inline bool marked(const QJsonObject &row) {
    return row.value("scopeAtSend").toObject().contains(selectionKey);
}

// Also reserve old queued API turns matching the complete same grammar.
// This recognizes a veto, including owner-only queued rows. It cannot
// reconstruct the new process-local selection witness.
inline bool reserved(const Store &db, const QString &scope, const QJsonObject &job, const QJsonObject &owner = {}) {
    if (marked(job) || marked(owner)) return true;
    if (scope.isEmpty() || scope == "home" || scope == "export" ||
        job.value("manager").toBool() || job.value("analysisOnly").toBool()) return false;
    const auto couldUseApi = [&](const QJsonObject &row) {
        const auto id = row.value("connectionId").toString();
        if (id.isEmpty()) return true;
        if (id == "local") return false;
        const auto kind = db.get("connections", id).value("kind").toString();
        // Empty historical routes could otherwise be filled with the
        // current editor's API connection when the queue starts.
        return kind.isEmpty() || kind == "api";
    };
    return (!job.isEmpty() && shape(LegacyGrammar::parse(job.value("prompt").toString())) && couldUseApi(job)) ||
           (owner.value("role") == "user" && shape(LegacyGrammar::parse(owner.value("text").toString())) && couldUseApi(owner));
}

inline bool witnessed(const QJsonObject &row, const QString &lease) {
    return !lease.isEmpty() && row.value("scopeAtSend").toObject().value(selectionKey) == lease;
}

inline bool noGuides(const QJsonObject &row) {
    if (row.value("handlingGuides").toBool()) return false;
    for (auto key : {"guides", "handling", "acceptedGuides", "earlyGuides"}) {
        const auto v = row.value(key);
        if (!v.isUndefined() && !v.isNull() && (!v.isArray() || !v.toArray().isEmpty())) return false;
    }
    return true;
}

// Stop and cold recovery may acknowledge an existing exact commit without
// rehashing media or modifying the project. This never authenticates a new write.
enum class WriteEvidence { None, Unverified, Receipt };
inline WriteEvidence writeEvidence(const Store &db, const QJsonObject &job) {
    const auto pid = job.value("projectId").toString(), id = job.value("id").toString();
    const auto commands = job.value("commands").toArray(), steps = job.value("scopeBoundSteps").toArray();
    const bool round = !pid.isEmpty() && !id.isEmpty() && db.hasRoundEdits(pid, id);
    const auto cmd = commands.size() == 1 ? commands.first().toObject() : QJsonObject{};
    const auto sid = cmd.value("stepId").toString();
    if (pid.isEmpty() || id.isEmpty() || sid.isEmpty()) return round ? WriteEvidence::Unverified : WriteEvidence::None;
    const auto key = id + "/" + sid;
    const auto receipt = db.get("scopedWriteReceipts", key);
    const bool ack = db.applied(key), delta = db.applied("delta/" + pid + "/" + key);
    if (!round && !ack && !delta && receipt.isEmpty()) return WriteEvidence::None;
    const auto binding = job.value("scopeAtSend").toObject(), plan = binding.value("exactLegacyPlan").toObject();
    const auto source = plan.value("sourceIdentity");
    const auto entry = steps.size() == 1 ? steps.first().toObject() : QJsonObject{};
    auto command = cmd; command.remove("stepId");
    const auto before = receipt.value("beforeRevision").toInteger(-1), after = receipt.value("afterRevision").toInteger(-1);
    const auto rows = receipt.value("exactResultRows").toArray();
    return round && ack && delta && job.value("scope") == pid && command.value("type") == "volume" &&
        plan.value("command") == command &&
        entry.value("exactLegacy") == true && entry.value("stepId") == sid && entry.value("command") == command &&
        receipt.value("projectId") == pid && receipt.value("stepId") == sid && before >= 0 && after > before && after - before == 1 &&
        receipt.value("beforeRevision") == binding.value("revision") && receipt.value("beforeHash") == binding.value("snapshotHash") &&
        receipt.value("beforeHash").toString().size() == 64 && receipt.value("afterHash").toString().size() == 64 &&
        receipt.value("exactOwnerTurn") == job.value("messageId") && receipt.value("exactPromptHash") == binding.value("promptHash") &&
        receipt.value("exactPromptHash") == ScopeEvidence::promptHash(job.value("prompt").toString()) &&
        source.toString().size() == 64 && receipt.value("sourceIdentity") == source &&
        receipt.value("exactResultHash") == entry.value("exactResultHash") && receipt.value("exactResultHash").toString().size() == 64 &&
        rows.size() == 1 && rows.first().toObject().value("id") == command.value("clipId") &&
        rows.first().toObject().value("rowHash").toString().size() == 64
        ? WriteEvidence::Receipt : WriteEvidence::Unverified;
}

inline bool onlyVoice(const QJsonObject &doc, const QString &primary, const QStringList &selected) {
    if (primary.isEmpty() || selected != QStringList{primary}) return false;
    const auto row = ScopeEvidence::referenceRow(doc, primary);
    return row.value("track") == "voice" && !row.value("disabled").toBool();
}

inline bool exactTarget(const QJsonObject &binding, const QString &clip) {
    const auto command = binding.value("exactLegacyPlan").toObject().value("command").toObject();
    return binding.value("exactLegacyRequired") == true && binding.value("referenceKind") == "explicit_selection" &&
           binding.value("referenceTarget") == clip && command.size() == 3 &&
           command.value("type") == "volume" && command.value("clipId") == clip && command.value("volume").isDouble();
}

inline bool current(const QJsonObject &job, const QJsonObject &owner, const QJsonObject &doc,
                    const QString &project, const QString &primary, const QStringList &selected, const QString &live) {
    const auto binding = job.value("scopeAtSend").toObject(), route = job.value("ownerProjectRoute").toObject();
    const auto turn = job.value("messageId");
    const auto ids = QJsonArray{primary};
    return !live.isEmpty() && binding.value(selectionKey) == live &&
           !project.isEmpty() && project != "home" && job.value("scope") == project && job.value("projectId") == project &&
           doc.value("id") == project && binding.value("revision") == doc.value("revision") &&
           route.value("origin") == project && route.value("target") == project && route.value("switched") == false &&
           route.value("targetRevision") == binding.value("revision") &&
           owner.value("id") == turn && owner.value("role") == "user" && owner.value("text") == job.value("prompt") &&
           owner.value("status") == "running" && job.value("status") == "running" && owner.value("scopeAtSend") == binding &&
           noGuides(job) && noGuides(owner) &&
           owner.value("ownerProjectRoute") == route && owner.value("connectionId") == job.value("connectionId") &&
           owner.value("selectedClipId") == primary && owner.value("selectedClipIds") == ids &&
           job.value("selectedClipId") == primary && job.value("selectedClipIds") == ids &&
           onlyVoice(doc, primary, selected) && exactTarget(binding, primary) &&
           shape(LegacyGrammar::parse(job.value("prompt").toString()));
}
} // namespace SelectedVoiceGain
