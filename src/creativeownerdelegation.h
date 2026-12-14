#pragma once
#include "clausecertificate.h"
#include <QSet>
#include <QHash>

// Lower-level shared delegation field grammar; no authority.
namespace CreativeOwnerDelegation {
inline QSet<QString> delegation(const QString&raw){
    const auto t=ClauseCertificate::speechHead(raw);
    static const QRegularExpression form(QStringLiteral(
        R"rx(^(?:镜头的)?(?<fields>[\p{L}、和与及]+?)(?:(?:都|均|全部|就)?(?:交给你(?:决定|安排|选择|定|把握)?|(?:由你|你来|你自己)(?:决定|安排|选择|定|把握))|(?:都|均)?听你的|(?:都|均)?由你说了算)$)rx"));
    const auto m=form.match(t);if(!m.hasMatch())return {};
    const auto parts=m.captured("fields").split(QRegularExpression(QStringLiteral("[、和与及]")),Qt::KeepEmptyParts);
    const QHash<QString,QString> names{{"节奏","pacing"},{"镜头节奏","pacing"},{"顺序","order"},{"镜头顺序","order"},
        {"镜头数","count"},{"镜头数量","count"},{"时长","duration"},{"片长","duration"},{"总时长","duration"},
        {"选材","selection"},{"镜头选择","selection"},{"镜头取舍","selection"},{"取舍","selection"}};
    QSet<QString> out;
    for(const auto&part:parts){const auto field=names.value(part);if(field.isEmpty()||out.contains(field))return {};out.insert(field);}
    return out;
}
}
