#include "core/edits.h"
#include "core/store.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
const QString id = "replay-batch-synthetic";
void check(bool ok, const char *description) {
    if (!ok)
        throw std::runtime_error(description);
}
QJsonObject sample() {
    QJsonArray clips;
    for (int i = 0; i < 64; i++)
        clips.append(QJsonObject{{"id", QString::number(i)},
                                 {"track", "subtitle"},
                                 {"startMs", i * 400},
                                 {"durationMs", 300},
                                 {"text", "旧字幕"}});
    auto d = Edit::newDocument("isolated replay");
    d["id"] = id;
    d["revision"] = 10;
    d["formatManual"] = true;
    d["selection"] = "27";
    d["clips"] = clips;
    return d;
}
QJsonObject changeText(QJsonObject d, int index, const QString &txt) {
    auto list = d["clips"].toArray();
    auto c = list.at(index).toObject();
    c["text"] = txt;
    list[index] = c;
    d["clips"] = list;
    return d;
}
int replayStored(Store &db, bool redo, bool crash = false) {
    auto history = db.undoEntries(id, redo, false);
    check(history.size() == 1, "unexpected history head");
    auto row = history.at(0).toObject();
    auto d = db.get("documents", id);
    int conflicts = -1;
    db.transaction([&] {
        conflicts = Edit::replay(d, row["patch"].toArray(), !redo);
        db.markUndo(row["seq"].toInteger(), !redo);
        d["revision"] = d["revision"].toInteger() + 1;
        db.saveDocument(d);
        if (crash)
            std::_Exit(74); // child exits with both writes pending, before commit
    });
    return conflicts;
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        if (argc == 3 && app.arguments().at(1) == "--test-exit-before-commit") {
            const auto path = app.arguments().at(2);
            QFile marker(QDir(path).filePath("synthetic-only"));
            check(QFileInfo(path).fileName().startsWith("antcut-replay-test-") &&
                      marker.open(QIODevice::ReadOnly) && marker.readAll() == "replay-batch-synthetic",
                  "refusing nonfixture storage");
            Store db(path);
            check(db.get("documents", id).value("id") == id, "fixture not found");
            replayStored(db, false, true);
            return 1;
        }
        QTemporaryDir tmp(QDir::tempPath() + "/antcut-replay-test-XXXXXX");
        check(tmp.isValid(), "no temporary dir");
        QFile marker(tmp.filePath("synthetic-only"));
        check(marker.open(QIODevice::WriteOnly), "marker");
        marker.write(id.toUtf8());
        marker.close();
        {
            QTemporaryDir separate;
            check(separate.isValid(), "handoff fixture");
            Store db(separate.path());
            const auto original = sample(), human = changeText(original,5,"PRIVATE_MANUAL");
            const auto ai = changeText(human,5,"AI");
            db.saveDocument(human);
            db.record(id,"用户","私人操作名","",Edit::diff(original,human));
            const QJsonObject expected{{"5",QJsonArray{"text"}}};
            check(db.manualClipFields(human)==expected,"only field names, no content");
            db.record(id,"AI","replace","r",Edit::diff(human,ai));
            db.saveDocument(ai);
            check(db.manualClipFields(ai).isEmpty(),"newer AI writer");
            replayStored(db,false);
            check(db.manualClipFields(db.get("documents",id))==expected,"undo AI restores human marker");
            replayStored(db,false);
            check(db.manualClipFields(db.get("documents",id)).isEmpty(),"undo manual removes marker");
            replayStored(db,true);
            check(db.manualClipFields(db.get("documents",id))==expected,"redo manual restores marker");
            replayStored(db,false);
            const auto branch=changeText(original,6,"PRIVATE_NEW");
            db.record(id,"用户","branch","",Edit::diff(original,branch));
            db.saveDocument(branch);
            check(db.manualClipFields(branch)==QJsonObject{{"6",QJsonArray{"text"}}},"retired branch excluded");
        }
        auto before = sample(), after = before;
        for (int i = 0; i < 64; i++)
            after = changeText(after, i,
                               QStringLiteral("🧑🏽‍🎤 换行\n加拿大 こんにちは ") +
                                   QString::number(i));
        const auto delta = Edit::diff(before, after);
        check(delta.size() >= 32, "fixture must use indexed path");
        const auto edited = changeText(after, 5, "比自动草稿更新的人工字幕");
        {
            Store db(tmp.path());
            db.transaction([&] {
                db.saveDocument(edited);
                db.record(id, "AI", "批量字幕", "r", delta);
            });
        }
        QProcess child;
        child.start(app.applicationFilePath(), {"--test-exit-before-commit", tmp.path()});
        check(child.waitForStarted() && child.waitForFinished(30000) && child.exitCode() == 74,
              "fault injection failed");
        auto expected = changeText(before, 5, "比自动草稿更新的人工字幕");
        {
            Store db(tmp.path());
            check(db.get("documents", id) == edited && db.undoEntries(id, true, false).isEmpty(),
                  "uncommitted history survived restart");
            check(replayStored(db, false) == 1, "manual conflict not preserved after crash recovery");
            auto d = db.get("documents", id);
            check(d.value("clips") == expected.value("clips") && d.value("revision").toInt() == 11 &&
                      d.value("selection") == "27",
                  "wrong undo state");
        }
        {
            Store db(tmp.path());
            check(replayStored(db, true) == 1, "redo conflict lost");
            auto d = db.get("documents", id);
            check(d.value("clips") == edited.value("clips") && d.value("revision").toInt() == 12,
                  "wrong redo state");
            check(db.undoEntries(id, true, false).isEmpty(), "repeat redo should have no entries");
            check(replayStored(db, false) == 1, "second undo conflict lost");
            d = db.get("documents", id);
            auto fork = changeText(d, 1, "新的分支");
            db.transaction([&] {
                db.saveDocument(fork);
                db.record(id, "human", "新的编辑", {}, Edit::diff(d, fork));
            });
            check(db.undoEntries(id, true, false).isEmpty(), "new edit did not retire redo branch");
            check(db.undoEntries("unrelated", false, false).isEmpty(), "project history leak");
        }
        std::cout << "SQLite process-exit rollback, reopen, conflicts, selection/revisions and redo "
                     "retirement passed\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
