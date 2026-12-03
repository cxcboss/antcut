#include "studio.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>

int Studio::requestUsageReport(const QVariantMap &filters, int page, bool includeChoices) {
    ++usageRequestId;
    usageFilters = filters;
    usagePage = page;
    usageChoicesRequested |= includeChoices;
    if (!readingUsage)
        readUsageReport();
    return usageRequestId;
}

void Studio::readUsageReport() {
    readingUsage = true;
    const int id = usageRequestId;
    const bool choices = usageChoicesRequested;
    usageChoicesRequested = false;
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, id, choices] {
        readingUsage = false;
        if (id == usageRequestId) {
            emit usageReportReady(id, watcher->result());
        } else {
            usageChoicesRequested |= choices;
            readUsageReport();
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([dir = directory, filters = usageFilters, page = usagePage, choices] {
        try {
            Store snapshot(dir, Store::Access::ReadOnly);
            return snapshot.usageReport(filters, page, choices);
        } catch (const std::exception &e) {
            return QVariantMap{{"error", QString::fromUtf8(e.what())}};
        }
    }));
}
