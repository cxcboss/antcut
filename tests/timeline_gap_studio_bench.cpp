#include "studio.h"
#include "media/mediaengine.h"
#include "core/edits.h"
#include "core/store.h"
#include "core/diagnostics.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QCryptographicHash>
#include <QImage>
#include <iostream>
#include <stdexcept>
int main(int ac, char **av) {
    QGuiApplication app(ac, av);
    if (ac != 3) {
        std::cerr << "usage: timeline_gap_studio_bench captions trials\n";
        return 1;
    }
    bool goodN = false, goodT = false;
    const int n = QString::fromLatin1(av[1]).toInt(&goodN), trials = QString::fromLatin1(av[2]).toInt(&goodT);
    if (!goodN || !goodT || n < 2 || n > 100000 || trials < 1 || trials > 100)
        return 1;
    for (int trial = 0; trial < trials; ++trial) {
        QTemporaryDir tmp;
        Diagnostics::Session logs(tmp.filePath("logs"));
        auto file = tmp.filePath("synthetic.png");
        QImage im(120, 200, QImage::Format_RGB32);
        im.fill(0x399AB0);
        if (!im.save(file))
            return 2;
        auto d = Edit::newDocument("Synthetic");
        d["id"] = "synthetic-test";
        d["width"] = 120;
        d["height"] = 200;
        d["fps"] = 24;
        auto media = MediaEngine::probe(file);
        media["id"] = "picture";
        d["assets"] = QJsonArray{media};
        auto pic = [](int id, int at, int len) {
            return QJsonObject{{"id", "v" + QString::number(id)},
                               {"track", "video"},
                               {"assetId", "picture"},
                               {"startMs", at},
                               {"durationMs", len},
                               {"inMs", 0}};
        };
        int half = n / 2;
        QJsonArray c{pic(0, 0, half * 1000), pic(1, half * 1000 + 2000, half * 1000)};
        for (int i = 0; i < n; ++i)
            c.append(QJsonObject{{"id", "c" + QString::number(i)},
                                 {"track", "subtitle"},
                                 {"startMs", i * 1000 + (i >= half ? 2000 : 0)},
                                 {"durationMs", 650},
                                 {"text", "合成字幕 " + QString::number(i)}});
        d["clips"] = c;
        Store db(tmp.path());
        db.saveDocument(d);
        MediaEngine engine;
        Studio studio(tmp.path(), &engine);
        studio.openProject("synthetic-test");
        if (!studio.error().isEmpty())
            return 3;
        QElapsedTimer t;
        t.start();
        // Queued to the same UI thread: records its first chance to process an event
        // during/after perform. No real display is required for this latency probe.
        double queued = -1;
        QMetaObject::invokeMethod(&studio, [&] { queued = t.nsecsElapsed() / 1e6; }, Qt::QueuedConnection);
        studio.perform("closeVideoGaps", {});
        double wall = t.nsecsElapsed() / 1e6;
        QCoreApplication::sendPostedEvents(&studio, QEvent::MetaCall);
        if (queued < 0)
            return 8;
        const auto edited = db.get("documents", "synthetic-test");
        if (!studio.error().isEmpty() || edited["revision"].toInt() != 1)
            return 4;
        auto real = edited["clips"].toArray();
        for (int i = 0; i < n; ++i)
            if (real[i + 2].toObject().value("startMs").toInteger() != i * 1000)
                return 5;
        auto h = QCryptographicHash::hash(QJsonDocument(real).toJson(QJsonDocument::Compact),
                                          QCryptographicHash::Sha256)
                     .toHex();
        t.start();
        studio.undo();
        auto undo = t.nsecsElapsed() / 1e6;
        if (db.get("documents", "synthetic-test").value("clips").toArray() != c)
            return 6;
        t.start();
        studio.redo();
        auto redo = t.nsecsElapsed() / 1e6;
        if (db.get("documents", "synthetic-test").value("clips").toArray() != real)
            return 7;
        std::cout << n << "," << trial << "," << wall << "," << undo << "," << redo << "," << h.constData() << ","
                  << queued << "\n";
    }
}
