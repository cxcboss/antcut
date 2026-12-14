#include "core/edits.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <iostream>
#include <stdexcept>

// No network, timestamps, user files or system randomness. --dump prints the
// document AND the conflict count after each invocation, for external A/B runs.
namespace {
struct Rng {
    quint64 state = 0x274bb67ed12a543ull;
    int below(int n) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return int((state >> 32) % quint64(n));
    }
};
const auto missing = QJsonValue(QJsonValue::Undefined);
QJsonValue randomValue(Rng &g) {
    switch (g.below(8)) {
    case 0:
        return missing;
    case 1:
        return QJsonValue::Null;
    case 2:
        return QStringLiteral("🧑🏽‍🎤 字幕\nこんにちは e\u0301");
    case 3:
        return g.below(3) == 1;
    case 4:
        return QJsonObject{{"preset", "contrast"}};
    case 5:
        return QString::number(g.below(4));
    default:
        return g.below(20);
    }
}
struct Pair {
    QJsonObject doc;
    int conflicts;
};
Pair apply(QJsonObject d, const QJsonArray &p, bool reverse) {
    const int n = Edit::replay(d, p, reverse);
    return {d, n};
}
void verify(const QJsonObject &d, const QJsonArray &patch, bool reverse, QCryptographicHash &hash, bool dump,
            int n) {
    const auto a = apply(d, patch, reverse);
    // Unknown namespace is a guaranteed single conflict, no state write.
    // It disqualifies the whole batch from the index; order and reference checks
    // in the existing scalar replay remain active.
    auto reference = patch;
    reference.append(QJsonObject{{"space", "never-index-this"}, {"field", "noop"}});
    const auto b = apply(d, reference, reverse);
    if (a.conflicts + 1 != b.conflicts || a.doc != b.doc)
        throw std::runtime_error("fast/scalar mismatch at case " + std::to_string(n));
    const auto bytes =
        QJsonDocument(QJsonObject{{"conflicts", a.conflicts}, {"doc", a.doc}}).toJson(QJsonDocument::Compact);
    hash.addData(bytes);
    hash.addData(QByteArrayView("\n", 1));
    if (dump)
        std::cout << bytes.constData() << "\n";
}
} // namespace
int main(int argc, char **argv) {
    const bool dump = argc == 2 && QString::fromLatin1(argv[1]) == "--dump";
    Rng g;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    int calls = 0;
    const QStringList fs{"text", "startMs", "durationMs", "speed", "sourceDurationMs",
                         "inMs", "look",    "misc"};
    for (int scenario = 0; scenario < 360; ++scenario) {
        QJsonArray clips, assets;
        for (int i = 0; i < 48; ++i) {
            auto c = QJsonObject{{"id", QString::number(i)},
                                 {"track", i < 2 ? "video" : "subtitle"},
                                 {"assetId", "a0"},
                                 {"startMs", i * 100},
                                 {"durationMs", 60},
                                 {"text", "原字幕"},
                                 {"speed", 1},
                                 {"inMs", 0}};
            if (scenario % 4 == 0 && i == 6)
                c["id"] = "5"; // deliberate first-match duplicate
            if (i == 8 && scenario % 7 == 0)
                c.remove("id");
            if (i == 9 && scenario % 7 == 0)
                c["id"] = 40;
            if (i % 4 == 0)
                c["look"] = QJsonObject{{"tone", 2}, {"curve", QJsonValue::Null}};
            clips.append(c);
        }
        for (int j = 0; j < 9; ++j)
            assets.append(
                QJsonObject{{"id", "a" + QString::number(j)}, {"durationMs", 4000}, {"name", "原片"}});
        QJsonObject d{{"clips", clips},  {"assets", assets},  {"width", 1080},
                      {"height", 1920},  {"fps", 30},         {"formatManual", true},
                      {"revision", 212}, {"selection", "17"}, {"id", "synthetic-project"}};
        QJsonArray patch;
        const int count = (scenario % 6 == 0 ? g.below(12) : 32 + g.below(80));
        for (int j = 0; j < count; ++j) {
            const int target = g.below(100);
            const bool project = target < 9, asset = !project && target < 23;
            const auto row = project ? d
                             : asset ? assets.at(g.below(int(assets.size()))).toObject()
                                     : clips.at(g.below(int(clips.size()))).toObject();
            const auto key = project ? QString("title") : asset ? QString("name") : fs.at(g.below(fs.size()));
            QJsonObject e{{"space", project ? "project"
                                    : asset ? "assets"
                                            : "clips"},
                          {"id", row.value("id").toString()},
                          {"field", key}};
            if (g.below(8) == 0)
                e["id"] = "nonexistent";
            if (g.below(12) == 0)
                e["id"] = "";
            auto value = row.value(key);
            if (key == "look" && g.below(2)) {
                e["subfield"] = "tone";
                value = value.toObject().value("tone");
            }
            e.insert("before", g.below(4) ? value : randomValue(g));
            e.insert("after", g.below(6) ? randomValue(g) : value);
            patch.append(e);
        }
        // Cover structural/ID mutations in either order, first-match duplicates,
        // stale media references, project entity-table replacement, empty delta.
        if (scenario % 7 == 0)
            patch.append(QJsonObject{
                {"space", "clips"}, {"id", "5"}, {"field", "id"}, {"before", "5"}, {"after", "x"}});
        if (scenario % 11 == 0)
            patch.append(
                QJsonObject{{"space", "assets"}, {"id", "a0"}, {"index", 0}, {"before", assets.at(0)}});
        if (scenario % 17 == 0)
            patch.append(QJsonObject{
                {"space", "project"}, {"field", "clips"}, {"before", clips}, {"after", QJsonArray{}}});
        if (scenario % 23 == 0)
            patch.append(QJsonObject{{"space", "clips"},
                                     {"id", "new"},
                                     {"index", 3},
                                     {"after", QJsonObject{{"id", "new"}, {"assetId", "missing"}}}});
        if (scenario % 19 == 0)
            patch.append(QJsonObject{
                {"space", "clips"}, {"id", "12"}, {"field", "speed"}, {"before", 2}, {"after", 3}});
        if (scenario % 31 == 0)
            d.remove("assets");
        if (scenario % 37 == 0)
            d["clips"] = QJsonValue::Null;
        if (scenario % 13 == 0) {
            patch.append(QJsonObject{{"space", 9}, {"field", "text"}, {"id", QJsonValue::Null}});
            patch.append(QJsonObject{{"space", "clips"}, {"field", QJsonArray{1}}, {"id", 40}});
        }
        if (scenario % 5 == 0) {
            patch.append(QJsonObject{{"space", "clips"}, {"field", "text"}, {"id", 40}, {"after", "numeric id"}});
            patch.append(QJsonObject{{"space", "clips"}, {"field", "look"}, {"subfield", "id"},
                                     {"id", "9"}, {"after", "nested non-identity"}});
        }
        if (scenario % 43 == 0) {
            patch.append(QJsonObject{{"space", "clips"}, {"field", "assetId"}, {"id", "5"},
                                     {"before", "a0"}, {"after", "legacy-missing-reference"}});
            patch.append(QJsonObject{{"space", "clips"}, {"field", "id"}, {"subfield", "nested"},
                                     {"id", "5"}, {"after", "no-fast-path"}});
        }
        if (scenario % 101 == 0)
            patch = {};
        verify(d, patch, false, hash, dump, ++calls);
        verify(d, patch, true, hash, dump, ++calls);
        // A second round starts from the actual previous output; no reuse of
        // a stale index, no double-applied patch, and independently computed conflicts.
        const auto once = apply(d, patch, false);
        verify(once.doc, patch, false, hash, dump, ++calls);
        verify(once.doc, patch, true, hash, dump, ++calls);
    }
    if (!dump)
        std::cout << calls << " whole-document and conflict-count comparisons passed; sha256 "
                  << hash.result().toHex().constData() << "\n";
}
