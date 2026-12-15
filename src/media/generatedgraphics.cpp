#include "generatedgraphics.h"
#include "common.h"
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace GeneratedGraphics {
namespace {
QString text(const QJsonValue &value, int limit) {
    return value.toString().simplified().left(limit);
}
QFont font(qreal size, bool bold = false) {
    QFont f;
    f.setPixelSize(qRound(size));
    f.setWeight(bold ? QFont::DemiBold : QFont::Medium);
    return f;
}
void line(QPainter &painter, const QRectF &rect, const QString &value, int size, const QColor &color,
          int align = Qt::AlignLeft, bool bold = false) {
    const auto type = font(size, bold);
    painter.setFont(type);
    painter.setPen(color);
    painter.drawText(rect, align | Qt::AlignVCenter, QFontMetricsF(type).elidedText(value, Qt::ElideRight, rect.width()));
}
constexpr qreal labelTitleWidth = 205.;
constexpr int labelTitlePixels = 18;
QString valueLabel(double amount) { return QString::number(amount, 'g', 5); }
}

bool labelTitleFits(const QString &title) {
    return qobject_cast<QGuiApplication *>(QCoreApplication::instance()) && !title.isEmpty() &&
           QFontMetricsF(font(labelTitlePixels, true)).elidedText(title, Qt::ElideRight, labelTitleWidth) == title;
}

QJsonObject validate(const QJsonObject &spec) {
    const auto shape = spec["kind"].toString();
    require(QStringList{"label", "badge", "arrow", "highlight", "stat", "progress", "bar", "line", "donut"}.contains(shape),
            "请选择支持的图形类型");
    const auto title = text(spec["title"], 42);
    const auto detail = text(spec["detail"], 32);
    const bool chart = shape == "bar" || shape == "line" || shape == "donut";
    require(!title.isEmpty() || shape == "arrow" || shape == "highlight", "生成图形需要标题或标签");
    QJsonObject result{{"kind", shape}, {"title", title}, {"detail", detail}};
    if (shape == "stat" || shape == "progress") {
        require(spec["value"].isDouble() && std::isfinite(spec["value"].toDouble()) &&
                    qAbs(spec["value"].toDouble()) <= 1e9, "信息卡数值无效");
        const auto amount = spec["value"].toDouble();
        if (shape == "progress") require(amount >= 0 && amount <= 100, "进度必须为 0 到 100");
        result["value"] = amount;
        result["unit"] = text(spec["unit"], 12);
    }
    if (chart) {
        QJsonArray clean;
        const auto points = spec["data"].toArray();
        require(points.size() >= 2 && points.size() <= 6, "图表需要 2 到 6 条数据");
        bool magnitude = false;
        for (const auto &point : points) {
            const auto entry = point.toObject();
            const auto label = text(entry["label"], 14);
            const auto amount = entry["value"].toDouble();
            require(!label.isEmpty() && entry["value"].isDouble() && std::isfinite(amount) &&
                        qAbs(amount) <= 1e9 && (shape != "donut" || amount >= 0), "图表需要真实标签和有效数值");
            magnitude |= amount != 0;
            clean.append(QJsonObject{{"label", label}, {"value", amount}});
        }
        if (shape == "donut") require(magnitude, "环形图至少需要一个正数");
        result["data"] = clean;
        result["unit"] = text(spec["unit"], 12);
    }
    return result;
}

QJsonObject edited(const QJsonObject &original, const QJsonObject &fields) {
    const int operations = int(fields.contains("graphic")) + int(fields.contains("graphicPatch")) +
                           int(fields.contains("graphicPoint"));
    require(operations == 1, "请一次提交一种图形修改");
    if (fields.contains("graphic")) return validate(fields["graphic"].toObject());
    auto spec = validate(original);
    QStringList changed;
    if (fields.contains("graphicPatch")) {
        const auto patch = fields["graphicPatch"].toObject();
        require(!patch.isEmpty(), "请提供图形属性");
        for (auto it = patch.begin(); it != patch.end(); ++it) {
            const auto key = it.key();
            require(QStringList{"title","detail","unit","value","data"}.contains(key) && spec.contains(key),
                    "当前图形不支持这项属性");
            if (key == "title" || key == "detail" || key == "unit")
                require(it.value().isString(), "图形文字必须是文本");
            spec[key] = it.value();
            changed.append(key);
        }
    } else {
        const auto point = fields["graphicPoint"].toObject();
        auto data = original["data"].toArray();
        const int index = point["index"].toInt(-1);
        require(index >= 0 && index < data.size() && point.size() > 1, "请选择已有的图表数据行");
        auto row = data.at(index).toObject();
        for (auto it = point.begin(); it != point.end(); ++it) {
            if (it.key() == "index") continue;
            require(it.key() == "label" || it.key() == "value", "图表数据行只支持标签和数值");
            row[it.key()] = it.value();
        }
        data[index] = row;
        spec["data"] = data;
        // Restore untouched row metadata after checking the edited series.
        const auto checkedRows = validate(spec)["data"].toArray();
        const auto checkedRow = checkedRows.at(index).toObject();
        for (const auto key : {"label", "value"})
            if (point.contains(key)) row[key] = checkedRow[key];
        data[index] = row;
        auto result = original;
        result["data"] = data;
        return result;
    }
    const auto checked = validate(spec);
    auto result = original;
    for (const auto &key : changed) result[key] = checked[key];
    return result;
}

QRectF bounds(const QJsonObject &spec) {
    const auto kind = spec["kind"].toString();
    if (kind == "arrow" || kind == "highlight") return {-50, -39, 100, 78};
    if (kind == "label" || kind == "badge") return {-120, -25, 240, 50};
    if (kind == "stat" || kind == "progress") return {-120, -48, 240, 96};
    return {-139, -91, 278, 182};
}

void paint(QPainter &painter, const QJsonObject &clip, const QColor &accent, double progress) {
    const auto spec = clip["graphic"].toObject();
    const auto kind = spec["kind"].toString(), title = spec["title"].toString(), detail = spec["detail"].toString();
    const auto box = bounds(spec);
    QColor white(clip["stickerTextColor"].toString("#f6fafc"));
    QColor secondary(clip["stickerTextColor"].toString("#bdd0db"));
    QColor panel(clip["stickerBackgroundColor"].toString("#0e1924"));
    white.setAlphaF(clip["stickerTextOpacity"].toDouble(1));
    secondary.setAlphaF(white.alphaF());
    panel.setAlphaF(clip["stickerBackgroundOpacity"].toDouble(237. / 255));
    painter.setRenderHint(QPainter::TextAntialiasing);
    if (kind == "arrow" || kind == "highlight") {
        painter.setPen(QPen(accent, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        if (kind == "highlight") painter.drawRoundedRect(box.adjusted(4, 4, -4, -4), 13, 13);
        else painter.drawPolyline(QPolygonF{{-39, 17}, {35, -13}, {14, -26}, {35, -13}, {29, 9}});
        if (!title.isEmpty()) line(painter, {-46, 19, 92, 19}, title, 13, white, Qt::AlignHCenter, true);
        return;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(panel);
    painter.drawRoundedRect(box, 12, 12);
    painter.setBrush(accent);
    painter.drawRoundedRect(QRectF(box.left() + 10, box.top() + 12, 4, 15), 2, 2);
    if (kind == "label" || kind == "badge") {
        line(painter, {-98, detail.isEmpty() ? -17. : -22., labelTitleWidth, 25}, title, kind == "badge" ? 21 : labelTitlePixels, white, Qt::AlignLeft, true);
        if (!detail.isEmpty()) line(painter, {-98, 1, 205, 19}, detail, 13, secondary);
        return;
    }
    line(painter, {box.left() + 22, box.top() + 7, box.width() - 36, 24}, title, 17, white, Qt::AlignLeft, true);
    if (kind == "stat" || kind == "progress") {
        const auto amount = spec["value"].toDouble();
        const auto unit = kind == "progress" ? QStringLiteral("%") : spec["unit"].toString();
        line(painter, {-98, -10, 202, 34}, valueLabel(amount) + unit, 28, white, Qt::AlignLeft, true);
        if (kind == "progress") {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor("#384b5d"));
            painter.drawRoundedRect(QRectF(-98, 30, 196, 6), 3, 3);
            painter.setBrush(accent);
            painter.drawRoundedRect(QRectF(-98, 30, 196 * amount * progress / 100, 6), 3, 3);
        } else if (!detail.isEmpty()) line(painter, {-98, 23, 205, 16}, detail, 12, secondary);
        return;
    }
    const auto rows = spec["data"].toArray();
    if (rows.size() < 2) return;
    const auto unit = spec["unit"].toString();
    const auto tone = [&](qsizetype index) {
        auto color = accent;
        color.setHsv((qMax(0, accent.hsvHue()) + int(index) * 38) % 360, qMax(110, accent.hsvSaturation()), 245);
        return color;
    };
    double smallest = 0, largest = 0, total = 0;
    for (const auto &value : rows) {
        const auto amount = value.toObject()["value"].toDouble();
        smallest = qMin(smallest, amount);
        largest = qMax(largest, amount);
        total += amount;
    }
    if (kind == "donut" && total > 0) {
        qreal angle = 90;
        for (qsizetype i = 0; i < rows.size(); ++i) {
            const auto point = rows.at(i).toObject();
            const auto sweep = 360 * point["value"].toDouble() / total;
            painter.setPen(QPen(tone(i), 13));
            painter.drawArc(QRectF(-115, -38, 85, 85), qRound(angle * 16), qRound(-sweep * progress * 16));
            angle -= sweep * progress;
            painter.setPen(Qt::NoPen);
            painter.setBrush(tone(i));
            painter.drawEllipse(QPointF(-4, -43 + i * 19), 3, 3);
            line(painter, {7, -51. + i * 19., 118, 16}, point["label"].toString() + " " +
                 valueLabel(point["value"].toDouble()) + unit, 12, white);
        }
        return;
    }
    const QRectF plot(-114, -46, 230, 91);
    const auto spread = qMax(1e-9, largest - smallest);
    const auto y = [&](double amount) { return plot.bottom() - plot.height() * (amount - smallest) / spread; };
    painter.setPen(QPen(QColor("#506474"), 1));
    painter.drawLine(QPointF(plot.left(), y(0)), QPointF(plot.right(), y(0)));
    const auto width = plot.width() / rows.size();
    QPainterPath path;
    QList<QPointF> points;
    for (qsizetype i = 0; i < rows.size(); ++i) {
        const auto row = rows.at(i).toObject();
        const auto amount = row["value"].toDouble();
        const auto x = plot.left() + width * (i + .5);
        const auto point = QPointF(x, y(amount * progress));
        if (i == 0) path.moveTo(point);
        else path.lineTo(point);
        points.append(point);
        if (kind == "bar") {
            painter.setPen(Qt::NoPen);
            painter.setBrush(tone(i));
            painter.drawRoundedRect(QRectF(x - width * .27, qMin(y(0), point.y()), width * .54,
                                           qMax(1., qAbs(point.y() - y(0)))), 3, 3);
        }
        line(painter, {x - width / 2, 47, width - 2, 17}, row["label"].toString(), 11, secondary, Qt::AlignHCenter);
        line(painter, {x - width / 2, 63, width - 2, 15}, valueLabel(amount) + unit, 11, white, Qt::AlignHCenter, true);
    }
    if (kind == "line") {
        painter.setPen(QPen(accent, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        for (const auto &point : points) painter.drawEllipse(point, 3, 3);
    }
}
}
