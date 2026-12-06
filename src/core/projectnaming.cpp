#include "projectnaming.h"

#include "common.h"
#include <QHash>
#include <QTextBoundaryFinder>
#include <algorithm>

namespace ProjectNaming {
namespace {
QString titleWords(QString text) {
    static const QRegularExpression prefix(QStringLiteral(
        R"(^[\s\p{P}\p{S}]*(?:建议(?:名称|标题)|项目名(?:称)?|视频文件名|视频(?:名称|标题)|文件名|标题)\s*[:=\]】]\s*)"));
    static const QRegularExpression extension(QStringLiteral(
        R"(\.(?:mp4|mov|m4v|mkv|webm|avi|mp3|wav|png|jpg)[\s\p{P}\p{S}]*$)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression decorations(QStringLiteral(R"([^\p{L}\p{N}\p{M}\s]+)"));
    static const QRegularExpression hanSpaces(QStringLiteral(R"((?<=\p{Han})\s+(?=\p{Han}))"));
    static const QRegularExpression suffix(QStringLiteral("(?:完整版|剪辑版|最终版|视频版)$"));
    text = text.normalized(QString::NormalizationForm_KC).trimmed();
    text.remove(prefix);
    text.remove(extension);
    text.replace(decorations, QStringLiteral(" "));
    text = text.simplified();
    text.remove(hanSpaces);
    if (const auto end = suffix.match(text); end.hasMatch() && end.capturedStart() > 0)
        text.truncate(end.capturedStart());
    return text.trimmed();
}

qsizetype titleBoundary(const QString &title, int limit) {
    QTextBoundaryFinder boundary(QTextBoundaryFinder::Grapheme, title);
    for (int i = 0; i < limit; ++i)
        if (boundary.toNextBoundary() < 0) return title.size();
    return boundary.position();
}

bool usablePicture(const QJsonObject &clip) {
    return clip["track"] == "video" && !clip["disabled"].toBool() &&
        clip["opacity"].toDouble(1) > 0 && clip["durationMs"].toInteger() > 0;
}
}

QString shortFileLabel(QString text, int limit) {
    const auto words = titleWords(std::move(text));
    return words.left(titleBoundary(words, limit)).trimmed();
}

QString videoTitle(QString text) {
    const auto title = titleWords(std::move(text));
    if (title.size() < 2 || titleBoundary(title, maximumLength) < title.size() ||
        cleanFilename(title) != title) return {};
    static const QRegularExpression description(QStringLiteral(
        R"(^(?:画面|镜头|视频|这段视频|这一段|这是一|这是个|可以看到|展示了|呈现了|记录了|描绘了|屏幕上|一[个块张片条只位名段棵艘辆]|未命名|无标题|测试视频|未知|无法|没有|(?:IMG|VID|DSC|MOV|MVIMG)\s*\d)|^(?:蓝|白|黑|浅|深|灰|暖|冷|红|绿|黄|紫)色(?:背景|方块|画面|色块|屏幕))"),
        QRegularExpression::CaseInsensitiveOption);
    return description.match(title).hasMatch() ? QString{} : title;
}

QJsonArray timelineObservations(const QJsonObject &project, const QJsonArray &analysis) {
    QHash<QString, QJsonArray> sourceEvidence;
    for (const auto &entry : analysis) {
        const auto record = entry.toObject();
        sourceEvidence.insert(record["assetId"].toString(), record["analysis"].toObject()["segments"].toArray());
    }
    QList<QJsonObject> observed;
    for (const auto &entry : project["clips"].toArray()) {
        const auto clip = entry.toObject();
        if (!usablePicture(clip)) continue;
        const auto in = clip["inMs"].toInteger();
        const auto start = clip["startMs"].toInteger();
        const auto duration = clip["durationMs"].toInteger();
        const auto speed = qMax(.01, clip["speed"].toDouble(1));
        const auto sourceEnd = in + clip["sourceDurationMs"].toInteger(qRound64(duration * speed));
        for (const auto &value : sourceEvidence.value(clip["assetId"].toString())) {
            const auto segment = value.toObject();
            const auto sample = segment["sampleMs"].toInteger(segment["startMs"].toInteger(-1));
            if (sample < in || sample >= sourceEnd) continue;
            const auto description = segment["description"].toString().simplified().left(180);
            QJsonArray words;
            for (const auto &word : segment["ocr"].toArray()) {
                const auto text = word.toString().simplified().left(55);
                if (!text.isEmpty()) words.append(text);
                if (words.size() == 5) break;
            }
            QJsonArray labels;
            for (const auto &label : segment["labels"].toArray()) {
                const auto entry = label.toObject();
                if (entry["confidence"].toDouble() >= .25) labels.append(entry["label"]);
                if (labels.size() == 6) break;
            }
            if (description.isEmpty() && words.isEmpty() && labels.isEmpty()) continue;
            observed.append(QJsonObject{{"timeMs", start + qMin(duration - 1, qRound64((sample - in) / speed))},
                                       {"description", description}, {"screenText", words}, {"labels", labels}});
        }
    }
    std::stable_sort(observed.begin(), observed.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a["timeMs"].toInteger() < b["timeMs"].toInteger();
    });
    if (observed.isEmpty()) return {};
    constexpr qsizetype limit = 24;
    QJsonArray result;
    const auto count = qMin(limit, observed.size());
    for (qsizetype i = 0; i < count; ++i)
        result.append(observed[count == 1 ? 0 : i * (observed.size() - 1) / (count - 1)]);
    return result;
}

QString localVideoTitle(const QJsonArray &observations) {
    // A subject must be present in different parts of the cut. A single close-up
    // or a generic color description cannot determine a name.
    if (observations.size() < 2) return {};
    struct Topic {
        const char *title;
        QRegularExpression matches;
    };
    static const auto phrase = [](const char *pattern) {
        return QRegularExpression(QString::fromUtf8(pattern), QRegularExpression::CaseInsensitiveOption);
    };
    static const QList<Topic> topics{
        {"滑雪记录", phrase(R"(滑雪|雪板|snowboard|\bski(?:ing|er|s)?\b)")},
        {"纸船折法", phrase(R"(折纸船|折出纸船|纸船|paper (?:boat|ship))")},
        {"手工折纸", phrase(R"(折纸|origami)")},
        {"骑行记录", phrase(R"(骑行|骑自行车|自行车骑手|cycling|cyclist)")},
        {"山间徒步", phrase(R"(徒步|登山者|山路上行走|hiking|hiker)")},
        {"露营记录", phrase(R"(露营|营地|camping|campsite)")},
        {"做饭记录", phrase(R"(下锅|翻炒|烘焙|烤箱|料理食材|cooking|baking)")},
        {"海边日落", phrase(R"(海.{0,8}(?:日落|夕阳)|(?:夕阳|落日).{0,8}海|sunset.*(?:beach|ocean))")},
        {"猫咪日常", phrase(R"(小猫|猫咪|家猫|kitten|domestic cat)")},
        {"狗狗日常", phrase(R"(小狗|狗狗|宠物狗|puppy|domestic dog)")},
        {"篮球实录", phrase(R"(投篮|篮球比赛|运球|basketball)")},
        {"足球实录", phrase(R"(踢足球|足球比赛|射门|playing soccer|football match)")},
        {"木工制作", phrase(R"(木工|木雕|木料打磨|woodworking)")},
        {"车辆试驾", phrase(R"(试驾|驾驶体验|test driv(?:e|ing))")},
    };
    const auto firstTime = observations.first().toObject()["timeMs"].toInteger();
    const auto duration = qMax<qint64>(1, observations.last().toObject()["timeMs"].toInteger() - firstTime + 1);
    QString selected;
    int highest = 0;
    bool tied = false;
    for (const auto &topic : topics) {
        int count = 0;
        QSet<int> parts;
        for (const auto &entry : observations) {
            const auto sample = entry.toObject();
            auto text = sample["description"].toString();
            for (const auto &word : sample["labels"].toArray()) text += ' ' + word.toString();
            if (!topic.matches.match(text).hasMatch()) continue;
            ++count;
            parts.insert(int((sample["timeMs"].toInteger() - firstTime) * 3 / duration));
        }
        if (parts.size() < 2 || count * 3 < observations.size()) continue;
        const int score = count * 4 + int(parts.size());
        if (score > highest) {
            highest = score;
            selected = QString::fromUtf8(topic.title);
            tied = false;
        } else if (score == highest) {
            tied = true;
        }
    }
    return tied ? QString{} : selected;
}
}
