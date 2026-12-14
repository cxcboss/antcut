#include "core/edits.h"
#include "core/timelinegapguard.h"
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>

// Frozen scalar reference for the v0.8.8 closeVideoGaps operation. Do not use it
// on unchecked extreme input: intermediate subtraction in the original overflows.
namespace {
constexpr auto crossing = "有声音或字幕横跨空白段，收拢会改变已有内容的同步，请核对空白段";
constexpr auto collision = "收拢会让同一轨道上的片段重叠，请核对空白段";
struct Result {
    QJsonObject doc;
    QString label, error;
};
Result reference(const QJsonObject &initial) {
    Result r{initial, {}, {}};
    const auto gaps = Edit::videoGaps(initial);
    const auto video = Edit::videoTimelineRanges(initial);
    if (gaps.isEmpty() || video.isEmpty()) {
        r.label = "检查画面连续性";
        return r;
    }
    if (!r.doc["workRange"].toObject().isEmpty() || !r.doc["exportSegments"].toArray().isEmpty() ||
        !r.doc["markers"].toArray().isEmpty()) {
        r.error = "时间线有标记或指定导出区间，保留了原位置，请核对空白段";
        return r;
    }
    const auto compact = [&](qint64 v) {
        qint64 d = 0;
        for (const auto &[a, b] : gaps)
            d += std::clamp<qint64>(v - a, 0, b - a);
        return v - d;
    };
    const auto old = initial["clips"].toArray();
    auto clips = old;
    for (qsizetype i = 0; i < clips.size(); i++) {
        auto c = clips.at(i).toObject();
        const auto from = c["startMs"].toInteger(), to = from + c["durationMs"].toInteger();
        qint64 dest = compact(from);
        bool hit = false, pinned = false;
        for (const auto &[a, b] : gaps) {
            hit |= from < b && to > a;
            pinned |= from >= a && from < b;
        }
        if (hit && !c["disabled"].toBool() && c["track"] != "video") {
            if (!pinned || to > compact(video.last().second)) {
                r.error = crossing;
                return r;
            }
            dest = from;
        }
        c["startMs"] = dest;
        clips[i] = c;
    }
    const auto overlap = [](const QJsonObject &a, const QJsonObject &b) {
        return a["startMs"].toInteger() < b["startMs"].toInteger() + b["durationMs"].toInteger() &&
               b["startMs"].toInteger() < a["startMs"].toInteger() + a["durationMs"].toInteger();
    };
    for (qsizetype i = 0; i < clips.size(); i++) {
        const auto a = clips.at(i).toObject();
        if (a["disabled"].toBool() || a["track"] == "video")
            continue;
        for (qsizetype j = 0; j < i; j++) {
            const auto b = clips.at(j).toObject();
            if (a["track"] == b["track"] && a["videoLane"] == b["videoLane"] && !b["disabled"].toBool() &&
                overlap(a, b) && !overlap(old.at(i).toObject(), old.at(j).toObject())) {
                r.error = collision;
                return r;
            }
        }
    }
    r.doc["clips"] = clips;
    r.label = "收拢无画面空白";
    return r;
}
Result actual(const QJsonObject &d) {
    Result r{d, {}, {}};
    try {
        r.label = Edit::applyTimelineAction(r.doc, "closeVideoGaps", {});
    } catch (const std::exception &err) {
        r.error = QString::fromUtf8(err.what());
    }
    return r;
}
QJsonObject clip(int i, const QJsonValue &track, qint64 t, qint64 len) {
    return {{"id", QString::number(i)}, {"track", track}, {"startMs", t}, {"durationMs", len}};
}
} // namespace
int main(int argc, char **argv) {
    QRandomGenerator rng(42017);
    // Timings are command-only. 0=accept, 1=cross-gap rejection, 2=new overlap.
    if (argc == 4 && QString::fromLatin1(argv[1]) == "--multi") {
        const int gaps = QString::fromLatin1(argv[2]).toInt(), mode = QString::fromLatin1(argv[3]).toInt();
        if (gaps < 1 || gaps > 10000 || mode < 0 || mode > 2)
            return 1;
        QJsonArray rows;
        for (int j = 0; j <= gaps; ++j)
            rows.append(clip(-j - 1, "video", j * 1200, 1000));
        for (int j = 0; j < 1000; ++j) {
            const int slot = (j * (gaps + 1)) / 1000;
            auto c = clip(j, "subtitle", slot * 1200 + (j % 4) * 80, 50);
            c["videoLane"] = QString::number(j % 4);
            rows.append(c);
        }
        if (mode == 1)
            rows.append(clip(1000, "voice", 950, 150));
        if (mode == 2) {
            rows.append(clip(1000, "voice", 1020, 60));
            rows.append(clip(1001, "voice", 1220, 60));
        }
        const QJsonObject doc{{"clips", rows}};
        for (int trial = 0; trial < 4; trial++) {
            QElapsedTimer t;
            t.start();
            const auto r = actual(doc);
            const auto us = t.nsecsElapsed() / 1000;
            if (mode == 0 ? !r.error.isEmpty() : r.error != (mode == 1 ? crossing : collision))
                return 11;
            if (trial > 0)
                std::cout << gaps << "," << mode << "," << trial << "," << us << "\n";
        }
        return 0;
    }
    if (argc == 2 && QString::fromLatin1(argv[1]) == "--stress") {
        std::vector<TimelineGap::Row> million;
        for (int64_t i = 0; i < 1000001; ++i)
            million.push_back({0, 2 * i, 2 * i, 1});
        if (TimelineGap::nativeNewOverlap(million))
            return 9;
        million.back().newStart -= 2;
        if (!TimelineGap::nativeNewOverlap(million))
            return 10;
        std::cout << "native fallback: 1000001 input rows; both outcomes verified\n";
        return 0;
    }
    // Independent all-pairs oracle for legacy zero-length/negative intervals.
    using Row = TimelineGap::Row;
    for (int batch = 0; batch < 16000; ++batch) {
        std::vector<Row> v;
        for (int i = 0, n = rng.bounded(27); i < n; ++i)
            v.push_back({rng.bounded(3u), int(rng.bounded(70)) - 35, int(rng.bounded(70)) - 35,
                         int(rng.bounded(30)) - 15});
        bool expected = false;
        for (size_t i = 0; i < v.size(); ++i)
            for (size_t j = 0; j < i; ++j) {
                const auto &a = v[i], &b = v[j];
                expected |= a.group == b.group && a.newStart < b.newStart + b.length &&
                            b.newStart < a.newStart + a.length &&
                            (a.oldStart >= b.oldStart + b.length || b.oldStart >= a.oldStart + a.length);
            }
        if (TimelineGap::nativeNewOverlap(v) != expected) {
            std::cerr << "signed fallback mismatch\n";
            return 8;
        }
    }
    rng.seed(42017);
    int ok = 0, blocked = 0;
    const QJsonArray kinds{"subtitle", "audio", QJsonValue::Null, 3, QJsonArray{1}, QJsonObject{{"alt", true}}};
    const QJsonArray lanes{"", "top", QJsonValue::Null, 0, true, QJsonArray{1}, QJsonObject{{"lane", 2}}};
    for (int t = 0; t < 2400; ++t) {
        QJsonArray clips;
        const int videos = 2 + rng.bounded(16);
        const int captions = 1 + rng.bounded(36);
        for (int i = 0; i < videos; ++i) {
            auto v = clip(i, "video", (i - 1) * 145 + rng.bounded(30), 70 + rng.bounded(40));
            if (t % 29 == 0)
                v["opacity"] = 0;
            if (t % 41 == 0)
                v["disabled"] = true;
            clips.append(v);
        }
        for (int i = 0; i < captions; ++i) {
            auto c = clip(videos + i, kinds.at(rng.bounded(int(kinds.size()))),
                          int(rng.bounded(145 * videos)) - 120, int(rng.bounded(140)) - 40);
            if (rng.bounded(5))
                c["videoLane"] = lanes.at(rng.bounded(int(lanes.size())));
            if (rng.bounded(8) == 0)
                c["disabled"] = true;
            if (t % 17 == 0)
                c.remove("track");
            clips.append(c);
        }
        for (int i = clips.size() - 1; i > 0; i--) {
            int j = rng.bounded(i + 1);
            auto v = clips.at(i);
            clips[i] = clips.at(j);
            clips[j] = v;
        }
        QJsonObject d{{"clips", clips}};
        if (t % 97 == 0)
            d["markers"] = QJsonArray{QJsonObject{{"atMs", 2}}};
        const auto a = actual(d), b = reference(d);
        if (a.doc != b.doc || a.error != b.error || a.label != b.label) {
            std::cerr << "golden mismatch at seed 42017, case " << t << " labels " << a.label.toStdString() << "/"
                      << b.label.toStdString() << " errors " << a.error.toStdString() << "/"
                      << b.error.toStdString() << "\n"
                      << QJsonDocument(d).toJson(QJsonDocument::Compact).constData() << "\n";
            return 1;
        }
        if (a.error.isEmpty())
            ++ok;
        else
            ++blocked;
    }
    const auto mx = std::numeric_limits<qint64>::max(), mn = std::numeric_limits<qint64>::min();
    for (auto in : {clip(1, "video", mx, 1), clip(1, "audio", mn, -1)}) {
        const QJsonObject d{{"clips", QJsonArray{in}}};
        const auto r = actual(d);
        if (r.doc != d || r.error != "片段时间超出可表示范围")
            return 2;
    }
    // Span a gap wider than INT64_MAX without overflow or corrupting the draft.
    const QJsonObject huge{{"clips", QJsonArray{clip(0, "video", mn, 1), clip(1, "video", mx - 1, 1)}}};
    auto r = actual(huge);
    if (!r.error.isEmpty() || r.doc["clips"].toArray().at(1).toObject().value("startMs").toInteger() != mn + 1)
        return 3;
    std::cout << ok << " complete documents and " << blocked
              << " unchanged rejections matched; 3 integer-boundary guards passed\n";
}
