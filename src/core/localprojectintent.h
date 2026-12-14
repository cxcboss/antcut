#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

// Narrow, whole-instruction local route. Never infer a target from the selected clip.
namespace LocalProjectIntent {
struct Intent { bool trash = false; QString name; bool matched = false; };
inline Intent parse(QString text) {
    text = text.trimmed();
    static const QRegularExpression tail(QStringLiteral("[。！!]+$"));
    text.remove(tail);
    static const QRegularExpression uncertain(QStringLiteral("不要|不用|不想|先别|不恢复|不删|取消|永久|彻底|清空|请问|能否|如何|怎么|是否|[?？,，;；\\r\\n]"));
    if (text.contains(uncertain)) return {};
    static const QRegularExpression trash(QStringLiteral("^(?:请)?(?:把|将)?(?:当前项目|这个项目|当前草稿|这个草稿|本项目)(?:移至|移到|移入|移动到)最近删除$"));
    if (trash.match(text).hasMatch()) return {true,{},true};
    const QString prefix = QStringLiteral("从最近删除恢复");
    if (!text.startsWith(prefix)) return {};
    auto name=text.mid(prefix.size()).trimmed();
    if (name.startsWith(u'：') || name.startsWith(u':')) name=name.mid(1).trimmed();
    const QString opens=QStringLiteral("「『“《\""), closes=QStringLiteral("」』”》\"");
    if (name.size()>=2) {
        const auto quote=opens.indexOf(name.front());
        if (quote>=0 && name.back()==closes[quote]) name=name.mid(1,name.size()-2);
    }
    return {false,name,true};
}
inline QJsonObject resolve(const Intent &intent, const QJsonObject &active, const QJsonArray &live, const QJsonArray &trash) {
    if (!intent.matched || active["id"].toString().trimmed().isEmpty() || !active["trashedAt"].toString().isEmpty()) return {};
    const auto current=active["id"].toString();
    QSet<QString> seen;
    QString target;
    for (const auto &entry : trash) {
        const auto row=entry.toObject();
        const QString id=row["id"].toString(), name=row["name"].toString();
        if (id.trimmed().isEmpty() || id==current || seen.contains(id)) return {};
        seen.insert(id);
        if (intent.trash || name.trimmed().isEmpty() || (intent.name!=name &&
                intent.name!=QStringLiteral("项目")+name && intent.name!=QStringLiteral("草稿")+name)) continue;
        if (!target.isEmpty()) return {};
        target=id;
    }
    if (intent.trash) return {{"type","trashProject"},{"projectId",current}};
    if (target.isEmpty()) return {};
    for (const auto &row : live) if (row.toObject()["id"]==target) return {};
    return {{"type","restoreProject"},{"projectId",target}};
}
} // namespace LocalProjectIntent
