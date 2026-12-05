#include "generatedsound.h"
#include "common.h"
#include <QDataStream>
#include <QRandomGenerator>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace GeneratedSound {
namespace {
enum class Kind { Swish, Rise, Pop, Impact, Chime, Click, Wind };
struct Sound { Kind kind; const char *id, *name, *scene; int duration; };
constexpr Sound presets[]{
    {Kind::Swish, "swish", "掠过", "短转场或快速移动", 300},
    {Kind::Rise, "rise", "上升", "小段揭晓、画面进入", 650},
    {Kind::Pop, "pop", "弹出", "贴纸出现、轻松强调", 180},
    {Kind::Impact, "impact", "冲击", "重拍、落地或动作结果", 420},
    {Kind::Chime, "chime", "提示铃", "信息卡、数据或完成", 550},
    {Kind::Click, "click", "点按", "按钮、选择、步骤确认", 125},
    {Kind::Wind, "wind", "低风", "短暂环境铺垫", 1500}
};
}

QJsonArray catalog() {
    QJsonArray rows;
    for (const auto &preset : presets)
        rows.append(QJsonObject{{"id", preset.id}, {"name", preset.name}, {"scene", preset.scene},
                                {"durationMs", preset.duration}});
    return rows;
}

QJsonObject asset(const QJsonObject &command, const QString &path) {
    const auto id = command["soundId"].toString();
    const auto *preset = std::find_if(std::begin(presets), std::end(presets), [&](const auto &item) { return id == item.id; });
    require(preset != std::end(presets), "请从合成音效库选择一种声音");
    const auto duration = command["durationMs"].toInteger(preset->duration);
    const auto intensity = command["intensity"].toDouble(0.6);
    require(duration >= 70 && duration <= 4000 && intensity >= 0.1 && intensity <= 1, "合成音效时长或强度无效");
    constexpr int rate = 48000;
    const auto samples = int(duration * rate / 1000);
    if (!QFileInfo(path).isFile()) {
        require(QDir().mkpath(QFileInfo(path).path()), "无法创建音效目录");
        QSaveFile file(path);
        require(file.open(QIODevice::WriteOnly), "无法保存合成音效");
        QDataStream wav(&file);
        wav.setByteOrder(QDataStream::LittleEndian);
        wav.writeRawData("RIFF", 4);
        wav << quint32(36 + samples * 2);
        wav.writeRawData("WAVEfmt ", 8);
        wav << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(rate * 2) << quint16(2) << quint16(16);
        wav.writeRawData("data", 4);
        wav << quint32(samples * 2);
        QRandomGenerator rng(qHash(path, 0) & 0xffffffffu);
        double phase = 0, filtered = 0, lower = 0;
        for (int i = 0; i < samples; ++i) {
            const double t = double(i) / rate, u = double(i) / samples;
            const double noise = 2 * rng.generateDouble() - 1;
            const double band = .018 + .45 * u * u;
            filtered += band * (noise - filtered);
            lower += .014 * (filtered - lower);
            phase += 2 * std::numbers::pi * (160 + 1100 * u * u) / rate;
            double value = 0;
            switch (preset->kind) {
            case Kind::Swish: value = 1.6 * (filtered - lower) * std::pow(std::sin(std::numbers::pi * u), 2.2); break;
            case Kind::Rise: value = (0.19 * std::sin(phase) + .44 * (filtered - lower)) * std::pow(u, .9); break;
            case Kind::Pop: value = .56 * std::sin(2 * std::numbers::pi * (180 * t + 32 * (1 - std::exp(-16 * t)))) *
                                    std::exp(-10 * u); break;
            case Kind::Impact: value = (.53 * std::sin(2 * std::numbers::pi * (44 * t + 4 * (1 - std::exp(-14 * t))))
                                        + .8 * (filtered - lower)) * std::exp(-7 * u); break;
            case Kind::Chime: value = (.35 * std::sin(2 * std::numbers::pi * 652 * t) +
                                       .2 * std::sin(2 * std::numbers::pi * 978 * t)) * std::exp(-5 * u); break;
            case Kind::Click: value = .52 * (noise + std::sin(2 * std::numbers::pi * 1340 * t)) * std::exp(-27 * u); break;
            case Kind::Wind: value = 4.5 * lower * std::sin(std::numbers::pi * u); break;
            }
            const auto envelope = qMin(1., t / .003) * qMin(1., (samples - i) / (rate * .025));
            wav << qint16(qRound(32767 * std::clamp(value * intensity * envelope, -.92, .92)));
        }
        require(wav.status() == QDataStream::Ok && file.commit(), "合成音效写入失败");
    }
    return {{"name", QStringLiteral("生成音效 · ") + QString::fromUtf8(preset->name)}, {"path", path}, {"kind", "audio"},
            {"hasAudio", true}, {"durationMs", duration}, {"generatedSound", id}};
}
}
