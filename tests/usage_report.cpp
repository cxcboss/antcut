#include "core/store.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QTemporaryDir>
#include <stdexcept>

static void require(bool value, const char *message) {
    if (!value) throw std::runtime_error(message);
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    try {
        require(root.isValid(), "temporary library unavailable");
        Store writer(root.path());
        writer.put("connections", "a", {{"name","当前连接名称"}});
        const QDate date(2024, 6, 5);
        const auto opening = date.startOfDay().toUTC();
        const auto closing = date.addDays(1).startOfDay().toUTC();
        auto event = [&](const QString &id, QDateTime dateTime, QJsonObject values) {
            values["id"] = id;
            values["createdAt"] = dateTime.toString(Qt::ISODateWithMs);
            writer.put("usage", id, values);
        };
        auto plan = QJsonObject{{"connectionId","a"}, {"projectId","old-project"}, {"operation","plan"},
                                {"model","alpha"}, {"connectionName","当时的连接"}, {"projectName","历史项目"},
                                {"input",100}, {"output",16}, {"cached",30}, {"remoteRequests",1}};
        event("preceding", opening.addMSecs(-1), plan);
        event("remote", opening, plan);
        auto hit = plan;
        hit["input"] = hit["output"] = hit["cached"] = hit["remoteRequests"] = 0;
        hit["localHits"] = 1;
        hit["savedInputTokens"] = 100;
        hit["savedOutputTokens"] = 16;
        event("local", opening.addSecs(1), hit);
        event("speech", opening.addSecs(2), {{"connectionId","b"}, {"model","voice"}, {"operation","speech"},
                                             {"ttsCharacters",17}, {"remoteRequests", 1}});
        event("frames", closing.addMSecs(-1), {{"operation","analysis"}, {"cachedFrames",3}});
        event("following", closing, plan);
        event("legacy", opening.addSecs(3), {{"connectionId","a"}, {"input",50}});
        auto miss = plan;
        miss["model"] = "beta";
        miss["cached"] = 0;
        event("miss", opening.addSecs(4), miss);
        // A day includes its first and final millisecond in local time. The adjacent days are excluded.
        Store snapshot(root.path(), Store::Access::ReadOnly);
        const auto day = date.toString(Qt::ISODate);
        const QVariantMap when{{"from", day}, {"through", day}};
        auto full = snapshot.usageReport(when, 0, true);
        auto totals = full.value("metrics").toMap();
        require(full.value("total").toInt() == 6 && full.value("rows").toList().size() == 6, "local day boundaries");
        require(totals["input"].toInt() == 250 && totals["cached"].toInt() == 30, "reported token totals");
        require(totals["pairedInput"].toInt() == 200 && totals["planRequests"].toInt() == 2 &&
                totals["planHits"].toInt() == 1, "rates use measured pairs and plan records only");
        require(totals["remoteRequests"].toInt() == 3 && totals["cachedFrames"].toInt() == 3 &&
                totals["localHits"].toInt() == 1 && totals["ttsCharacters"].toInt() == 17, "counter units");
        require(totals["savedInputTokens"].toInt() == 100 && totals["savedOutputTokens"].toInt() == 16,
                "estimated savings");
        auto selected = when;
        selected.insert("connection", "a");
        selected.insert("project", "old-project");
        selected.insert("model", "alpha");
        selected.insert("operation", "plan");
        selected.insert("cache", "local");
        auto combined = snapshot.usageReport(selected, 99, false);
        auto row = combined["rows"].toList().value(0).toMap();
        require(combined["total"].toInt() == 1 && combined["page"].toInt() == 0 &&
                row["id"] == "local" && row["projectName"] == "历史项目" && row["connectionName"] == "当时的连接",
                "intersection, page clamp and historic labels");
        auto choices = full["choices"].toMap();
        require(choices["models"].toList().size() == 4 && choices["operations"].toList().size() == 4, "filter facets");
        for (auto [cache, count] : {std::pair{"local",1}, {"frame",1}, {"server",1}, {"miss",1}, {"unknown",2}}) {
            auto query = when; query["cache"] = cache;
            require(snapshot.usageReport(query, 0, false)["total"].toInt() == count, "cache classification");
        }
        auto legacy = when;
        legacy["operation"] = "@unknown";
        auto legacyReport = snapshot.usageReport(legacy, 0, false);
        require(!legacyReport["metrics"].toMap().contains("cached") &&
                legacyReport["rows"].toList().first().toMap()["projectName"] == "未记录", "unknown is not zero");
        require(snapshot.usageReport({{"from","2024-02-30"}},0,false).contains("error"), "invalid date");
        require(snapshot.usageReport({{"from","2024-06-07"},{"through","2024-06-05"}},0,false).contains("error"),
                "inverted date range");
        // New writes must not appear halfway through an open read transaction.
        for (int i = 0; i < 37; ++i)
            event("later-" + QString::number(i), opening.addSecs(100 + i), plan);
        require(snapshot.usageReport(when,0,false)["total"].toInt() == 6, "stable snapshot");
        Store fresh(root.path(), Store::Access::ReadOnly);
        auto page = fresh.usageReport(when, 1, false);
        require(page["total"].toInt() == 43 && page["pages"].toInt() == 2 && page["rows"].toList().size() == 13 &&
                page["metrics"].toMap()["input"].toInt() == 3950, "second page and whole-filter totals");
        qInfo() << "Usage report passed: six-way filtering, date boundaries, coverage, cache rates, history, WAL and pagination.";
        return 0;
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
}
