#include <QJsonArray>
#include "cutart.h"
#include "stickers.h"
#include "../third_party/aheasing/easing.h"
#include "generatedgraphics.h"

#include <QColor>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QQmlEngine>
#include <QQuickPaintedItem>
#include <QTransform>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace {
using T = Sticker::Template;
// Vector templates share editable text layout and inherit the project palette.
#define DESIGN(id, title, sample, bg) \
    {"label-" id, title "花印", "标注", "物品 标签 花印", bg, sample, T::Tag,T::Still,true}, \
    {"pin-" id, title "定位", "标注", "物品 标签 定位", bg, sample, T::Banner,T::Still,true}, \
    {"tag-" id, title "票签", "标注", "物品 标签 票签", bg, sample, T::Bubble,T::Still,true}, \
    {"stat-" id, title "编号", "信息", "数据 编号 介绍", bg, sample, T::Tag,T::Still,true}, \
    {"step-" id, title "步骤", "信息", "介绍 步骤", bg, sample, T::Banner,T::Still,true}, \
    {"info-" id, title "提示", "信息", "说明 提示", bg, sample, T::Bubble,T::Still,true}, \
    {"type-" id, title "揭幕", "文字", "花字 标题", bg, sample, T::Tag,T::Still,true}, \
    {"rise-" id, title "上浮", "文字", "花字 标题", bg, sample, T::Banner,T::Still,true}, \
    {"snap-" id, title "弹出", "文字", "花字 标题", bg, sample, T::Bubble,T::Still,true}, \
    {"slide-" id, title "滑入", "文字", "花字 标题", bg, sample, T::Tag,T::Still,true},
#define ACCENTS(id, title, shape, bg) \
    {"popart-" id, title "弹动", "装饰", "动感", bg, nullptr, T::shape, T::Pop}, \
    {"glow-" id, title "闪烁", "装饰", "闪烁", bg, nullptr, T::shape, T::Twinkle}, \
    {"lift-" id, title "跳动", "装饰", "活泼", bg, nullptr, T::shape, T::Bounce}, \
    {"float-" id, title "漂移", "装饰", "轻柔", bg, nullptr, T::shape, T::Drift}, \
    {"beat-" id, title "律动", "装饰", "节拍", bg, nullptr, T::shape, T::Pulse},
constexpr T templates[] = {
    {"star", "星星", "装饰", "收藏 奖励 star", "#ffc83c", nullptr, T::Star},
    {"sparkles", "闪光", "装饰", "亮点 闪亮 sparkle", "#f8ad36", nullptr, T::Spark},
    {"sun", "太阳", "装饰", "天气 晴天 sun", "#f69f31", nullptr, T::Sun},
    {"cloud", "云朵", "装饰", "天气 白云 cloud", "#8ec8ee", nullptr, T::Cloud},
    {"flower", "小花", "装饰", "春天 玫瑰 flower", "#f588aa", nullptr, T::Flower},
    {"confetti", "彩纸", "装饰", "庆祝 生日 礼花 confetti", "#ff9c63", nullptr, T::Confetti},
    {"check", "完成", "标注", "对勾 正确 通过 check", "#36bd86", nullptr, T::Check},
    {"arrow", "右箭头", "标注", "方向 指向 arrow", "#488af0", nullptr, T::Arrow},
    {"circle", "重点圈", "标注", "圈选 高亮 circle", "#f15e68", nullptr, T::Ring},
    {"pointer", "定位", "标注", "位置 地点 地图 location pin", "#7168eb", nullptr, T::Pointer},
    {"heart", "爱心", "表情", "喜欢 点赞 heart like", "#fa667f", nullptr, T::Heart},
    {"smile", "微笑", "表情", "开心 笑脸 smile emoji", "#ffc83c", nullptr, T::Smile},
    {"wink", "眨眼", "表情", "俏皮 眨眼 wink emoji", "#f8b843", nullptr, T::Wink},
    {"surprise", "惊讶", "表情", "吃惊 wow emoji", "#fed060", nullptr, T::Surprise},
    {"mint-callout", "薄荷对白", "文字", "聊天 对话 气泡", "#88efd1", "等等我", T::Bubble},
    {"lemon-punch", "高亮花字", "文字", "重点 花字 弹跳", "#efff63", "就是现在", T::Tag, T::Pop},
    {"ice-label", "冷蓝标记", "文字", "标签 章节 信息", "#9ddcff", "第一站", T::Banner},
    {"peach-note", "蜜桃手记", "文字", "贴条 心情 花字", "#ffb6ad", "今日份", T::Tag},
    {"lilac-say", "轻语", "文字", "对白 气泡 漂浮", "#d9caff", "听我说", T::Bubble, T::Drift},
    {"tag-note", "便签", "文字", "标题 标签 备注 note label", "#ffd86f", "记一下", T::Tag},
    {"bubble", "消息气泡", "文字", "对白 对话 说话 bubble", "#a6d6ff", "看这里", T::Bubble},
    {"banner", "标题条", "文字", "横幅 标题 banner", "#bbafff", "今日份", T::Banner},
    {"pop-star", "弹跳星星", "装饰", "奖励 star pop 动态", "#ffc83c", nullptr, T::Star, T::Pop},
    {"twinkle", "闪烁星光", "装饰", "亮点 星星 sparkle 动态", "#f9b14d", nullptr, T::Spark, T::Twinkle},
    {"spin-flower", "旋转小花", "装饰", "花朵 flower 动态", "#fc82a5", nullptr, T::Flower, T::Spin},
    {"party", "飘落彩纸", "装饰", "庆祝 生日 confetti 动态", "#ff9964", nullptr, T::Confetti, T::Drift},
    {"wave-cloud", "漂浮云朵", "装饰", "云 天气 cloud 动态", "#8ec8ee", nullptr, T::Cloud, T::Drift},
    {"bounce-arrow", "跳动箭头", "标注", "强调 指向 arrow 动态", "#488af0", nullptr, T::Arrow, T::Bounce},
    {"pulse-circle", "呼吸重点圈", "标注", "关注 高亮 circle 动态", "#f15e68", nullptr, T::Ring, T::Pulse},
    {"bounce-pin", "跳动定位", "标注", "地点 pin 动态", "#7168eb", nullptr, T::Pointer, T::Bounce},
    {"pulse-heart", "心跳", "表情", "爱心 点赞 heart 动态", "#fa667f", nullptr, T::Heart, T::Pulse},
    {"pop-smile", "弹跳笑脸", "表情", "开心 emoji 动态", "#ffc83c", nullptr, T::Smile, T::Pop},
    {"bounce-bubble", "弹出消息", "文字", "对话 标签 bubble 动态", "#a6d6ff", "有消息", T::Bubble, T::Pop},
    {"drift-banner", "浮动标题", "文字", "横幅 标签 banner 动态", "#bbafff", "新发现", T::Banner, T::Drift},
    DESIGN("sakura","樱色","今日推荐","#fff1db")
    DESIGN("jade","青玉","新品","#b9ead9")
    DESIGN("sand","麦芽","看这里","#ffdf96")
    DESIGN("sky","晴空","下一站","#d3ecff")
    DESIGN("plum","紫藤","小提示","#e3d7fa")
    DESIGN("snow","雪白","特写","#fffdfa")
    DESIGN("melon","蜜桃","人气款","#ffbba6")
    DESIGN("mint","薄荷","实测","#cff8dc")
    DESIGN("stone","银灰","细节","#d2d9dd")
    DESIGN("lemon","柠黄","重点","#ffe968")
    ACCENTS("star","星光",Star,"#ffbb33")
    ACCENTS("spark","火花",Spark,"#ff8e51")
    ACCENTS("heart","爱心",Heart,"#ff6264")
    ACCENTS("cloud","白云",Cloud,"#dbeeff")
    ACCENTS("sun","太阳",Sun,"#ffbc4c")
    ACCENTS("check","打勾",Check,"#48cf99")
    ACCENTS("flower","花朵",Flower,"#ff7eae")
    ACCENTS("ring","重点圈",Ring,"#fa575c")
    ACCENTS("pin","图钉",Pointer,"#8874ee")
    ACCENTS("arrow","箭头",Arrow,"#52a1f5")
};
#undef DESIGN
#undef ACCENTS

bool designed(const T &art) {
    return art.text && art.designed;
}

QTransform placement(const QJsonObject &clip, QSize canvas) {
    const qreal proportion = .26 * std::min(canvas.width(), canvas.height()) / 100.;
    const qreal scale = clip["stickerScale"].toDouble(1) * proportion;
    QTransform transform;
    transform.translate(clip["stickerX"].toDouble(.5) * canvas.width(),
                        clip["stickerY"].toDouble(.5) * canvas.height());
    transform.rotate(clip["stickerRotation"].toDouble());
    transform.scale(scale, scale);
    return transform;
}

QPainterPath star(int points, qreal outer, qreal inner) {
    QPainterPath path;
    for (int i = 0; i < points * 2; ++i) {
        const qreal angle = i * std::numbers::pi / points - std::numbers::pi / 2;
        const qreal radius = i % 2 ? inner : outer;
        const QPointF point(std::cos(angle) * radius, std::sin(angle) * radius);
        if (i == 0) path.moveTo(point);
        else path.lineTo(point);
    }
    path.closeSubpath();
    return path;
}

struct Typeset {
    QFont font;
    QString text;
    QRectF box;
    qreal pad, radius;
};

Typeset typeset(const QJsonObject &c,const T &art) {
    const auto text=c.value("stickerText").toString(QString::fromUtf8(art.text));
    QFont font;
    font.setWeight(QFont::Black);
    font.setPixelSize(100);
    const auto metrics=QFontMetricsF(font);
    const auto pad=c.value("stickerPadding").toDouble(12);
    const auto size=c.value("stickerFontSize").toDouble(21);
    const auto extra=designed(art)?38.:art.shape==T::Banner?10.:0.;
    const auto width=qBound(54.,qMax(c.value("stickerWidth").toDouble(72),
        metrics.horizontalAdvance(text)*size/100.+2*pad+extra),320.);
    const auto height=qMax(c.value("stickerHeight").toDouble(44),size*1.35+pad);
    const auto fit=(width-2*pad-extra)*100./qMax(1.,metrics.horizontalAdvance(text));
    font.setPixelSize(qMax(1,qFloor(qMin(size,fit))));
    return {font,text,QRectF(-width/2,-height/2,width,height),pad,
            qMin(height/2,c.value("stickerRadius").toDouble(art.shape==T::Bubble?21:9))};
}

void drawLettering(QPainter &p,const Typeset &layout,const T &art,QColor fill,QColor ink,const QJsonObject &clip) {
    auto box=layout.box;
    QPainterPath path;
    path.addRoundedRect(box,layout.radius,layout.radius);
    if(designed(art)){
        const auto family=QString::fromLatin1(art.id).section('-',0,0);
        QColor accent(clip["stickerColor"].toString("#981f35"));
        if(std::abs(accent.lightnessF()-fill.lightnessF())<.32)accent=ink;
        accent.setAlphaF(fill.alphaF());
        p.fillPath(path.translated(0,2),QColor(0,0,0,54));p.fillPath(path,fill);
        p.setPen(QPen(accent,1));p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(box.adjusted(2,2,-2,-2),layout.radius*.8,layout.radius*.8);
        const QPointF a(box.left()+22,box.center().y());
        const auto motif=clip["stickerMotif"].toArray();
        if(motif.size()>=3){
            QPolygonF shape;
            for(auto value:motif){
                auto pt=value.toObject();
                shape<<a+QPointF((pt["x"].toDouble()-.5)*24,(pt["y"].toDouble()-.5)*24);
            }
            p.setBrush(accent);p.drawPolygon(shape);
        }else if(family=="label")CutArt::blossom(p,a,13,accent);
        else if(family=="pin"){p.drawEllipse(a,10,10);p.setBrush(accent);p.drawEllipse(a,4,4);}
        else if(family=="tag"){p.setBrush(accent);p.drawPolygon(QPolygonF{a+QPointF(-10,0),a+QPointF(0,-10),a+QPointF(10,0),a+QPointF(0,10)});}
        else if(family=="stat"||family=="step"||family=="info"){
            auto font=layout.font;font.setPixelSize(17);p.setFont(font);
            p.drawText(QRectF(a.x()-14,-14,28,28),Qt::AlignCenter,family=="stat"?"#":family=="step"?"»":"i");
        }else {
            p.setPen(QPen(accent,3));for(int i=-1;i<=1;i++)p.drawLine(a+QPointF(i*6-2,8),a+QPointF(i*6+2,-8));
        }
        box.setLeft(box.left()+36);
        p.setFont(layout.font);p.setPen(ink);p.drawText(box,Qt::AlignCenter|Qt::TextSingleLine,layout.text);return;
    }
    if(art.shape==T::Bubble){
        QPainterPath tail;
        const auto x=box.left()+box.width()*.32;
        tail.addPolygon(QPolygonF{{x-6,box.bottom()-5},{x-9,box.bottom()+9},{x+9,box.bottom()-5}});
        tail.closeSubpath();
        path=path.united(tail);
    }
    auto edge=ink;
    edge.setAlphaF(fill.alphaF()*.9);
    p.setPen(Qt::NoPen);
    if(art.shape==T::Tag) p.fillPath(path.translated(2,3),edge);
    p.fillPath(path,fill);
    if(art.shape==T::Banner){
        p.setBrush(edge);
        p.drawRoundedRect(QRectF(box.left()+layout.pad,box.top()+box.height()*.27,4,box.height()*.46),2,2);
        box.setLeft(box.left()+10);
    }
    p.setFont(layout.font);
    p.setPen(ink);
    p.drawText(box,Qt::AlignCenter|Qt::TextSingleLine,layout.text);
}

QSizeF artworkSize(const QJsonObject &c) {
    if (c.value("stickerId")=="generated") return GeneratedGraphics::bounds(c.value("graphic").toObject()).size();
    const auto art=Sticker::find(c.value("stickerId").toString());
    if(!art || !art->text || !c.value("stickerAutoSize").toBool())return {100,100};
    const auto box=typeset(c,*art).box;
    return box.size()+QSizeF(6,art->shape==T::Bubble?20:8);
}

void drawText(QPainter &painter, const QString &text, const QRectF &area, const QColor &color) {
    QFont font;
    font.setWeight(QFont::Bold);
    font.setPixelSize(21);
    const qreal advance = QFontMetricsF(font).horizontalAdvance(text);
    if (advance > area.width())
        font.setPixelSize(std::max(1, qFloor(font.pixelSize() * area.width() / advance)));
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(area, Qt::AlignCenter | Qt::TextSingleLine, text);
}

void drawArt(QPainter &p, const T &art, const QColor &ink, const QString &text, const QColor &textColor) {
    const QColor dark("#24313d");
    const QColor white("#fffdf8");
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    switch (art.shape) {
    case T::Star:
        p.setPen(QPen(ink.darker(117), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(star(5, 43, 21));
        break;
    case T::Heart: {
        QPainterPath path(QPointF(0, 37));
        path.cubicTo(-12, 28, -47, 7, -43, -17);
        path.cubicTo(-39, -42, -11, -44, 0, -23);
        path.cubicTo(11, -44, 39, -42, 43, -17);
        path.cubicTo(47, 7, 12, 28, 0, 37);
        p.drawPath(path);
        p.setPen(QPen(white, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(-34, -29, 24, 23), 48 * 16, 95 * 16);
        break;
    }
    case T::Spark:
        p.translate(-9, 4);
        p.drawPath(star(4, 35, 9));
        p.translate(32, -25);
        p.setBrush(ink.lighter(130));
        p.drawPath(star(4, 16, 5));
        p.translate(9, 35);
        p.setBrush(ink);
        p.drawPath(star(4, 11, 4));
        break;
    case T::Sun:
        p.setPen(QPen(ink, 5, Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < 12; ++i) {
            p.drawLine(QPointF(0, -31), QPointF(0, -43));
            p.rotate(30);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(ink.lighter(115));
        p.drawEllipse(QPointF(), 25, 25);
        break;
    case T::Cloud:
        p.drawRoundedRect(QRectF(-43, -11, 86, 34), 17, 17);
        p.drawEllipse(QPointF(-18, -9), 20, 20);
        p.setBrush(ink.lighter(120));
        p.drawEllipse(QPointF(9, -10), 23, 23);
        p.drawRoundedRect(QRectF(-31, -6, 64, 28), 14, 14);
        break;
    case T::Flower:
        for (int i = 0; i < 6; ++i) {
            p.drawEllipse(QPointF(0, -25), 14, 16);
            p.rotate(60);
        }
        p.setBrush(QColor("#ffe286"));
        p.drawEllipse(QPointF(), 15, 15);
        break;
    case T::Confetti: {
        const std::array<QColor, 3> palette{ink, QColor("#a597fa"), QColor("#56cbb0")};
        for (int i = 0; i < 12; ++i) {
            p.save();
            p.translate((i * 31 % 75) - 36, (i * 43 % 72) - 34);
            p.rotate(i * 33);
            p.setBrush(palette[i % palette.size()]);
            p.drawRoundedRect(QRectF(-3, -7, 6, i % 2 ? 16 : 8), 2, 2);
            p.restore();
        }
        break;
    }
    case T::Check: {
        p.drawEllipse(QPointF(), 35, 35);
        p.setPen(QPen(white, 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF mark[]{QPointF(-15, 1), QPointF(-4, 13), QPointF(17, -11)};
        p.drawPolyline(mark, 3);
        break;
    }
    case T::Arrow: {
        QPainterPath path(QPointF(-40, 0));
        path.lineTo(35, 0);
        path.moveTo(12, -20);
        path.lineTo(35, 0);
        path.lineTo(12, 20);
        p.setPen(QPen(ink, 10, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        break;
    }
    case T::Ring:
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ink, 5, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(-36, -28, 72, 56), -12 * 16, 347 * 16);
        p.setPen(QPen(ink.lighter(125), 1.5, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(QRectF(-40, -32, 80, 64), 200 * 16, 130 * 16);
        break;
    case T::Pointer: {
        QPainterPath path(QPointF(0, 42));
        path.cubicTo(-9, 30, -29, 11, -29, -8);
        path.cubicTo(-29, -45, 29, -45, 29, -8);
        path.cubicTo(29, 11, 9, 30, 0, 42);
        p.drawPath(path);
        p.setBrush(white);
        p.drawEllipse(QPointF(0, -9), 9, 9);
        break;
    }
    case T::Smile:
    case T::Wink:
    case T::Surprise: {
        p.drawEllipse(QPointF(), 39, 39);
        p.setBrush(dark);
        p.drawEllipse(QPointF(-14, -8), 4, 6);
        if (art.shape == T::Wink) {
            p.setPen(QPen(dark, 3.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(9, -7), QPointF(19, -9));
        } else p.drawEllipse(QPointF(14, -8), 4, 6);
        if (art.shape == T::Surprise)
            p.drawEllipse(QPointF(0, 13), 7, 10);
        else {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(dark, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(QRectF(-15, -2, 30, 24), 205 * 16, 130 * 16);
        }
        break;
    }
    case T::Bubble: {
        QPainterPath outline;
        outline.addRoundedRect(QRectF(-46, -29, 92, 55), 18, 18);
        QPainterPath tail(QPointF(-25, 20));
        tail.lineTo(-25, 37);
        tail.lineTo(-2, 20);
        tail.closeSubpath();
        p.drawPath(outline.united(tail));
        drawText(p, text, QRectF(-37, -23, 74, 43), textColor);
        break;
    }
    case T::Tag:
        p.drawRoundedRect(QRectF(-45, -29, 90, 58), 12, 12);
        p.setBrush(ink.darker(110));
        p.drawEllipse(QPointF(0, -22), 3.7, 3.7);
        drawText(p, text, QRectF(-37, -13, 74, 33), textColor);
        break;
    case T::Banner:
        p.drawRoundedRect(QRectF(-47, -21, 94, 42), 9, 9);
        p.setBrush(ink.darker(120));
        p.drawRoundedRect(QRectF(-42, -12, 4, 24), 2, 2);
        drawText(p, text, QRectF(-34, -19, 73, 38), textColor);
        break;
    }
}

class StickerArt : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QSizeF contentSize READ contentSize NOTIFY stickerChanged)
    Q_PROPERTY(QVariantMap sticker READ sticker WRITE setSticker NOTIFY stickerChanged)
    Q_PROPERTY(int elapsedMs READ elapsedMs WRITE setElapsedMs NOTIFY elapsedMsChanged)
    Q_PROPERTY(bool thumbnail READ thumbnail WRITE setThumbnail NOTIFY thumbnailChanged)
public:
    explicit StickerArt(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) { setAntialiasing(true); }
    QSizeF contentSize() const {return artworkSize(QJsonObject::fromVariantMap(data));}
    QVariantMap sticker() const { return data; }
    int elapsedMs() const { return time; }
    bool thumbnail() const { return small; }
    void setSticker(const QVariantMap &value) {
        if (data == value) return;
        data = value;
        update();
        emit stickerChanged();
    }
    void setElapsedMs(int value) {
        if (time == value) return;
        time = value;
        update();
        emit elapsedMsChanged();
    }
    void setThumbnail(bool value) {
        if (small == value) return;
        small = value;
        update();
        emit thumbnailChanged();
    }
    void paint(QPainter *painter) override {
        auto draw = QJsonObject::fromVariantMap(data);
        if (small) {
            draw["stickerX"] = .5;
            draw["stickerY"] = .5;
            draw["stickerAutoSize"] = true;
            const auto extent=artworkSize(draw);
            draw["stickerScale"] = qMin(2.75, 275./qMax(extent.width(),extent.height()));
            draw["durationMs"] = 4000;
        }
        Sticker::paint(*painter, draw, QSize(qRound(width()), qRound(height())), draw["startMs"].toInteger() + time);
    }
signals:
    void stickerChanged();
    void elapsedMsChanged();
    void thumbnailChanged();
private:
    QVariantMap data;
    int time = 0;
    bool small = true;
};
}

const Sticker::Template *Sticker::find(const QString &id) {
    static const Template generated{"generated", "生成图形", "图形", "", "#65d9c1", nullptr, T::Tag};
    if (id == "generated") return &generated;
    for (const auto &art : templates)
        if (id == QLatin1String(art.id)) return &art;
    return nullptr;
}

QVariantList Sticker::catalog() {
    QVariantList entries;
    for (const auto &art : templates)
        entries.append(QVariantMap{{"id", QString::fromLatin1(art.id)}, {"name", QString::fromUtf8(art.name)},
                                   {"category", QString::fromUtf8(art.category)}, {"keywords", QString::fromUtf8(art.keywords)},
                                   {"color", QString::fromLatin1(art.color)}, {"text", QString::fromUtf8(art.text)},
                                   {"autoExit",designed(art)},{"animated", art.motion != T::Still || designed(art)}, {"editableText", art.text != nullptr}});
    return entries;
}

int Sticker::periodMs(const QJsonObject &clip) {
    if(clip["stickerId"]=="__cut" || clip["stickerExit"].toBool()) return clip["durationMs"].toInt();
    const auto preset=find(clip["stickerId"].toString());
    if(preset && designed(*preset) && !clip["stickerMotion"].toInt())return clip["durationMs"].toInt();
    if (clip.value("stickerMotion").toInt()) return 0;
    const auto art = find(clip["stickerId"].toString());
    return art && art->motion != T::Still ? 1000 : 0;
}

bool Sticker::animated(const QJsonObject &clip) { return clip.value("stickerMotion").toInt() >= 2 || periodMs(clip) != 0; }

QRect Sticker::bounds(const QJsonObject &clip, QSize canvas) {
    if(clip["stickerId"]=="__cut") return QRect(QPoint(),canvas);
    if (canvas.isEmpty() || !find(clip["stickerId"].toString())) return {};
    const auto size=artworkSize(clip);
    const qreal radius = animated(clip) ? qMax(67.,.61*std::hypot(size.width(),size.height())+10.) : 50;
    const auto flat=QRectF(-size.width()/2,-size.height()/2,size.width(),size.height());
    auto content = clip["stickerId"] == "generated" ? GeneratedGraphics::bounds(clip["graphic"].toObject())
                                                         : animated(clip) ? QRectF(-radius, -radius, radius * 2, radius * 2) : flat;
    if (clip.value("stickerMotion").toInt() >= 2) {
        content = clip["stickerId"] == "generated" ? GeneratedGraphics::bounds(clip["graphic"].toObject()) : flat;
        if (clip.value("stickerMotion")==2) content.adjust(-content.width()*.21,-content.height()*.21,content.width()*.21,content.height()*.21);
        if (clip.value("stickerMotion")==4) content.adjust(0,0,0,32);
    }
    if(clip["stickerExitMode"]==3)content.adjust(0,-24,0,0);
    auto box=placement(clip, canvas).mapRect(content);
    for(auto v:clip["anchors"].toArray()){
        const auto pt=v.toObject();
        box|=QRectF(pt["x"].toDouble()*canvas.width()-24,pt["y"].toDouble()*canvas.height()-24,48,48);
    }
    return box.adjusted(-2, -2, 2, 2).toAlignedRect().intersected(QRect(QPoint(), canvas));
}

static void paintArtwork(QPainter &painter, const QJsonObject &clip, QSize canvas, qint64 elapsed, const T *art) {
    const QColor ink(clip["stickerColor"].toString(QString::fromLatin1(art->color)));
    const auto phaseMs = (elapsed + clip["inMs"].toInteger()) % 1000;
    const qreal phase = phaseMs * (2 * std::numbers::pi / 1000);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const auto anchors=clip["anchors"].toArray();
    if(!anchors.isEmpty()){
        const double at=double(elapsed)/qMax<qint64>(1,clip["durationMs"].toInteger())*(anchors.size()-1);
        auto point=[&](int index){auto a=anchors.at(index).toObject();return QPointF(a["x"].toDouble()*canvas.width(),a["y"].toDouble()*canvas.height());};
        const int i=int(at);
        const auto target=point(i)*(1-at+i)+point(qMin(i+1,int(anchors.size()-1)))*(at-i);
        const auto tip=target+(placement(clip,canvas).map(QPointF())-target)*CubicEaseOut(qMin(1.,elapsed/200.));
        double r=qBound(2.,qMin(canvas.width(),canvas.height())*.011,15.);
        for(int j=0;j<2;++j){
            auto color=j?ink:QColor("#fffdf4");
            painter.setPen(QPen(color,r*(j?.23:.55)));painter.setBrush(color);
            painter.drawLine(target,tip);painter.drawEllipse(target,r,r);r*=.68;
        }
    }
    painter.setWorldTransform(placement(clip, canvas), true);
    const auto length=clip["durationMs"].toInteger();
    const double out=std::pow(qBound(0.,1-(length-elapsed)/qMax(1.,qMin(220.,length*.24)),1.),3);
    if(clip["stickerExitMode"]==2)painter.scale(1-.65*out,1-.65*out);
    if(clip["stickerExitMode"]==3)painter.translate(0,-24*out);
    int motion = clip.value("stickerMotion").toInt();
    if(!motion && designed(*art)){
        auto key=QString::fromLatin1(art->id);
        motion=key.startsWith("snap-")?2:key.startsWith("type-")?5:4;
        if(key.startsWith("slide-"))painter.translate(-18*std::pow(1-qMin(1.,elapsed/280.),3),0);
    }
    double growthProgress = 1;
    if (motion >= 2) {
        const auto duration = qBound(100,clip.value("stickerMotionMs").toInt(600),3000);
        const double t = qBound(0.,(elapsed + clip.value("inMs").toInteger()) / double(duration),1.);
        const auto ease = CubicEaseOut(t);
        if (motion == 2 || motion == 3) {
            const auto factor = .25 + .75 * (motion == 2 ? ElasticEaseOut(t) : BounceEaseOut(t));
            painter.scale(factor,factor);
        } else if (motion == 4) {
            painter.translate(0,32*(1-ease));
            painter.setOpacity(painter.opacity()*ease);
        } else {
            const auto kind = clip.value("graphic").toObject().value("kind").toString();
            if (motion == 6 && (kind=="progress" || kind=="bar" || kind=="line" || kind=="donut"))
                growthProgress = ease;
            else if (t<1) {
                const auto size = clip["stickerId"]=="generated" ? GeneratedGraphics::bounds(clip["graphic"].toObject()).size() : artworkSize(clip);
                painter.setClipRect(QRectF(-size.width()/2,-size.height()/2,size.width()*ease,size.height()),Qt::IntersectClip);
            }
        }
    }
    switch (motion ? T::Still : art->motion) {
    case T::Pop: {
        const auto growth = 1 + .17 * std::sin(phase);
        painter.scale(growth, growth);
        painter.rotate(7 * std::sin(phase));
        break;
    }
    case T::Pulse: {
        const auto growth = 1 + .16 * std::sin(phase);
        painter.scale(growth, growth);
        break;
    }
    case T::Twinkle:
        painter.setOpacity(.72 + .25 * std::sin(phase));
        painter.rotate(14 * std::sin(phase));
        break;
    case T::Spin:
        painter.rotate(phaseMs * .36);
        break;
    case T::Bounce:
        painter.translate(0, -13 * std::abs(std::sin(phase / 2)));
        break;
    case T::Drift:
        painter.translate(6 * std::sin(phase), 8 * std::cos(phase));
        break;
    case T::Still:
        break;
    }
    if (clip["stickerId"] == "generated") {
        GeneratedGraphics::paint(painter, clip, ink, growthProgress);
    } else {
        QColor background = ink;
        if (art->text) {
            background = QColor(clip["stickerBackgroundColor"].toString(ink.name()));
            background.setAlphaF(clip["stickerBackgroundOpacity"].toDouble(1));
        }
        QColor textColor(clip["stickerTextColor"].toString("#18262d"));
        textColor.setAlphaF(clip["stickerTextOpacity"].toDouble(1));
        if (art->text && clip.value("stickerAutoSize").toBool())
            drawLettering(painter,typeset(clip,*art),*art,background,textColor,clip);
        else drawArt(painter, *art, background, clip["stickerText"].toString(QString::fromUtf8(art->text)), textColor);
    }
    painter.restore();
}

void Sticker::paint(QPainter &painter, const QJsonObject &clip, QSize canvas, qint64 timelineMs) {
    const auto art = find(clip["stickerId"].toString());
    const auto elapsed = timelineMs - clip["startMs"].toInteger();
    const auto length=clip["durationMs"].toInteger();
    if(clip["stickerId"]=="__cut"&&elapsed>=0&&elapsed<length){CutArt::paint(painter,clip,canvas,elapsed);return;}
    qreal opacity = clip["stickerOpacity"].toDouble(1);
    if(art && (clip["stickerExit"].toBool() || (designed(*art)&&!clip["stickerMotion"].toInt()&&!clip.contains("stickerExitMode"))) && length>0){
        const auto fade=qMin(220.,length*.24);
        opacity*=CubicEaseOut(qBound(0.,(length-elapsed)/fade,1.));
        opacity*=qBound(0.,elapsed/qMin(90.,fade),1.);
    }
    if (!art || elapsed < 0 || elapsed >= clip["durationMs"].toInteger() || clip["disabled"].toBool() || opacity <= 0)
        return;
    if (opacity >= 1) {
        paintArtwork(painter, clip, canvas, elapsed, art);
        return;
    }
    // Fade the completed artwork once so overlapping text and shapes retain their relative colors.
    const auto crop = bounds(clip, canvas);
    QImage layer(crop.size(), QImage::Format_ARGB32_Premultiplied);
    if (layer.isNull()) return;
    layer.fill(Qt::transparent);
    QPainter offscreen(&layer);
    offscreen.translate(-crop.topLeft());
    paintArtwork(offscreen, clip, canvas, elapsed, art);
    offscreen.end();
    painter.save();
    painter.setOpacity(painter.opacity() * opacity);
    painter.drawImage(crop.topLeft(), layer);
    painter.restore();
}

void Sticker::registerTypes() {
    qmlRegisterType<StickerArt>("Ant.Media", 1, 0, "StickerArt");
    qmlRegisterSingletonType("Ant.Media", 1, 0, "StickerCatalog", [](QQmlEngine *, QJSEngine *engine) -> QJSValue {
        QJSValue value = engine->newObject();
        value.setProperty("templates", engine->toScriptValue(catalog()));
        return value;
    });
}

#include "stickers.moc"
