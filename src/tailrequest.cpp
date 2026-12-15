#include "studio.h"
#include "common.h"
#include "core/diagnostics.h"
#include <QRegularExpression>
#include <algorithm>

namespace {
int numeral(QString text) {
    if (text == "两") return 2;
    if (text == "十") return 10;
    if (text.size() == 1) {
        const auto digit = QStringLiteral("一二三四五六七八九").indexOf(text);
        if (digit >= 0) return int(digit + 1);
    }
    return text.toInt();
}

// Only whole, affirmative, single-target requests qualify. The target order
// includes all enabled primary video clips, even ones that cannot be trimmed.
QList<QJsonObject> primaryClips(const QJsonObject &doc) {
    QList<QJsonObject> clips;
    for (const auto &value : doc.value("clips").toArray()) {
        const auto clip = value.toObject();
        if (clip.value("track") == "video" && !clip.value("disabled").toBool() &&
            clip.value("videoLane").toString().isEmpty()) clips.append(clip);
    }
    std::sort(clips.begin(), clips.end(), [](const auto &a, const auto &b) {
        return a.value("startMs").toInteger() < b.value("startMs").toInteger();
    });

    qint64 end = 0;
    for (const auto &clip : clips) {
        const auto start = clip.value("startMs").toInteger(-1);
        const auto duration = clip.value("durationMs").toInteger(-1);
        const auto id = clip.value("id").toString();
        require(!id.isEmpty() && start >= end && duration > 0 && start <= 9007199254740991LL - duration,
                "请核对主轨镜头顺序");
        end = start + duration;
    }
    return clips;
}
}

bool Studio::handleTailRequest(const QString &input) {
    if (projectId().isEmpty() || current.value("clips").toArray().isEmpty()) return false;
    auto text = input.trimmed();
    text.remove(QRegularExpression(QStringLiteral("[ \\t　]+")));
    static const QString prefix = QStringLiteral("(?:请|帮我|麻烦|再|只|把|将|主轨的?)*");
    static const QString target = QStringLiteral(
        "(第(?:[1-9][0-9]{0,3}|[一二三四五六七八九十两])|最后一?|当前选中的?|选中的?|当前的?|这|该)"
        "(?:个|段)?(?:镜头|片段|视频)");
    static const QString action = QStringLiteral("(?:缩短|剪短|缩尾)");
    // Do not take over unrelated requests such as shortening a subtitle.
    static const QRegularExpression candidate(QStringLiteral("^(?:不要|别)?") + prefix +
        "(?:" + target + "(?:的)?(?:尾部|末尾|结尾)?(?:再)?(?:缩短|剪短|缩尾|短一点|延长)|" +
        action + "(?:到|至|半|[一二三四五六七八九十两0-9]|一点|$))");
    // Background commands and pre-existing non-composer routes do not have
    // a live editor to present a confirmation. Leave their dispatch intact.
    if (!candidate.match(text).hasMatch()) return false;
    bool composer = true;
    static const QRegularExpression command("^" + prefix + "(?:" + target + ")?"
        "(?:的)?(?:尾部|末尾|结尾)?(?:再)?" + action +
        "(到|至)?(半|[一二三四五六七八九十两]|[0-9]{1,5}(?:[.][0-9]{1,3})?)(毫秒|秒)"
        "(?:[，,]?(?:(?:其他|其它|其余)(?:地方|内容|片段|镜头)?(?:都)?(?:不要动|别动|不动|保持不变|不变)|(?:别动|不要动)(?:其他|其它|其余)(?:镜头|片段|内容|地方)|保留(?:我改的)?(?:第一句)?字幕))?[。！!]?$");
    bool ready = false;
    safe([&] {
        composer = input == draft();
        if (!composer) return;
        resetTailPreview();
        const auto match = command.match(text);
        require(match.hasMatch() && !input.contains(QRegularExpression(QStringLiteral("[0-9]\\s+[0-9]"))), "请明确单个镜头和缩短时长");
        require(attachments().isEmpty(), "请单独发送修剪指令");
        const auto amount = match.captured(3);
        const bool ms = match.captured(4) == "毫秒";
        require(!ms || (amount != "半" && !amount.contains('.')), "请输入整数毫秒");
        const double value = amount == "半" ? .5 : amount.front().isDigit() ? amount.toDouble() : numeral(amount);
        const int milliseconds = qRound(value * (ms ? 1 : 1000));
        const auto clips = primaryClips(manualEditDocument);
        const auto locator = match.captured(1);
        int index = -1;
        if (locator.startsWith("第")) index = numeral(locator.mid(1)) - 1;
        else if (locator.startsWith("最后")) index = int(clips.size()) - 1;
        else {
            require(clipSelection.size() == 1, "请选择一个主轨镜头");
            for (int i = 0; i < clips.size(); ++i)
                if (clips.at(i).value("id") == clipSelection.first()) index = i;
        }
        require(index >= 0 && index < clips.size(), "找不到指定主轨镜头");
        const auto clip = clips.at(index);
        const auto length = clip.value("durationMs").toInteger();
        const auto shorten = match.captured(2).isEmpty() ? milliseconds : length - milliseconds;
        require(milliseconds > 0 && shorten > 0 && shorten < length && shorten <= 86400000,
                "请核对缩短时长和原片范围");
        auto proposal = prepareTailTrim(int(shorten), clip.value("id").toString(), input);
        if (proposal.isEmpty()) return;
        proposal["ordinal"] = index + 1;
        ready = true;
        emit tailRequestReady(proposal);
    });
    if (!composer) return false;
    Diagnostics::record("edit.tail_request", {{"result",ready ? "ready" : "rejected"},
                        {"reason",ready ? QString{} : Diagnostics::errorCode(errorText)}});
    return true;
}
