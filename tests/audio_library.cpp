#include "audiocatalog.h"
#include "core/edits.h"
#include "editplan.h"
#include "media/audiomix.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QDebug>
#include <cmath>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    auto document = Edit::newDocument("Audio library");
    const QJsonObject asset{{"kind", "audio"}, {"name", "Scene music"}, {"path", "/library/cache/music.mp3"},
                            {"durationMs", 12000}, {"audioLibrary", QJsonObject{{"license", "CC BY 4.0"}}}};
    const auto original = document;
    try {
        Edit::apply(document, "placeLibraryAudio", {{"asset", asset}, {"startMs", 800}, {"durationMs", 15000},
                                                   {"volumeDb", -18}, {"kind", "music"}});
    } catch (const std::exception &error) {
        qCritical() << error.what();
        return 1;
    }
    const auto clip = document["clips"].toArray().first().toObject();
    if (clip["track"] != "audio" || clip["startMs"].toInt() != 800 || clip["durationMs"].toInt() != 12000 ||
        clip["videoLane"].toString().isEmpty() || clip["audioFadeOutMs"].toInt() <= 0 ||
        std::abs(clip["volume"].toDouble() - std::pow(10.0, -18.0 / 20.0)) > 0.001) return 2;
    const auto updated = document;
    const auto patch = Edit::diff(original, updated);
    Edit::replay(document, patch, true);
    if (!document["assets"].toArray().isEmpty() || !document["clips"].toArray().isEmpty()) return 3;
    Edit::replay(document, patch, false);
    if (document["assets"] != updated["assets"] || document["clips"] != updated["clips"]) return 4;
    Edit::apply(document, "placeLibraryAudio", {{"asset", asset}, {"startMs", 13000}, {"kind", "music"}});
    if (document["assets"].toArray().size() != 1 || document["clips"].toArray().size() != 2) return 5;
    if (document["clips"].toArray().last().toObject()["videoLane"] != clip["videoLane"]) return 6;

    const QJsonObject track{{"id", "caedef22-483e-4fcd-82f4-dabd915a5a45"}, {"title", "Soft piano"},
                            {"creator", "Test musician"}, {"duration", 18000}, {"license", "by"},
                            {"license_version", "3.0"}, {"category", "music"}, {"source", "jamendo"},
                            {"url", "https://prod-1.storage.jamendo.com/?trackid=1&format=mp32"},
                            {"foreign_landing_url", "https://www.jamendo.com/track/1"},
                            {"tags", QJsonArray{QJsonObject{{"name", "calm"}}, QJsonObject{{"name", "instrumental"}}}}};
    auto restricted = track;
    restricted["license"] = "by-nc";
    auto invalidUrl = track;
    invalidUrl["url"] = "https://prod-1.storage.jamendo.com.example.com/track.mp3";
    const auto entries = AudioCatalog::parseResults({restricted, invalidUrl, track, track}, "music");
    if (entries.size() != 1 || entries.first().toObject()["license"] != "CC BY 3.0" ||
        !entries.first().toObject()["scenes"].toArray().contains("舒缓")) return 7;
    if (AudioCatalog::ranked(entries, AudioCatalog::searchTerms("music", "舒缓"), 7000, true).size() != 1 ||
        !AudioCatalog::ranked(entries, AudioCatalog::searchTerms("music", "紧张"), 7000, true).isEmpty()) return 8;

    const auto instruction = AudioCatalog::localCommands("加一段轻快的配乐，再加脚步音效", document, {}, 2800, {});
    if (instruction.size() != 2 || instruction.at(0).toObject()["query"] != "轻快" ||
        instruction.at(1).toObject()["query"] != "脚步" ||
        instruction.at(1).toObject()["startMs"].toInt() != 2800 ||
        !AudioCatalog::localCommands("不要加音乐", document, {}, 0, {}).isEmpty()) return 9;

    const auto selected = EditPlan::namedMusic("用已缓存的 Quand je serai grand 配乐",
        {QJsonObject{{"id", "selected"}, {"kind", "music"}, {"title", "Quand je serai grand - INSTRUMENTAL VERSION"}}});
    const auto preferred = EditPlan::preferNamedMusic(
        {QJsonObject{{"type", "addLibraryAudio"}, {"kind", "music"}, {"query", "other track"}, {"startMs", 100}}},
        selected);
    if (selected["id"] != "selected" || preferred.size() != 1 || preferred.first().toObject()["audioId"] != "selected" ||
        preferred.first().toObject().contains("query")) return 10;
    const auto prompt = QStringLiteral("剪得像轻快滑雪 vlog，成片约 11 秒，配乐时长可短一些。");
    if (!EditPlan::montage(prompt) || EditPlan::durationGoal(prompt) != qMakePair(qint64(9900), qint64(12100)) ||
        EditPlan::durationGoal("把转场时长调整成 2 秒").second > 0) return 11;
    auto timeline = Edit::newDocument("Editing targets");
    Edit::apply(timeline, "importAssets", {{"assets", QJsonArray{
        QJsonObject{{"id", "picture"}, {"kind", "video"}, {"path", "/test/picture.mp4"}, {"durationMs", 18000}}}}});
    bool rejected = false;
    const auto arrange = [](int duration) {
        return QJsonObject{{"type", "assembleVideo"}, {"segments", QJsonArray{
            QJsonObject{{"assetId", "picture"}, {"inMs", 0}, {"durationMs", duration}}}}};
    };
    try { EditPlan::prepare(timeline, {arrange(16000)}, prompt, true, 0); }
    catch (const std::exception &) { rejected = true; }
    const auto valid = EditPlan::prepare(timeline, {arrange(11000)}, prompt, true, 0);
    const auto ranges = Edit::videoTimelineRanges(timeline);
    if (!rejected || valid.first().toObject() != arrange(11000) || ranges.isEmpty() || ranges.last().second != 18000) {
        qCritical() << "Duration preflight" << rejected << valid << ranges;
        return 12;
    }
    const auto fitted = EditPlan::prepare(timeline, {arrange(9300)}, prompt, true, 0, true, true);
    if (fitted.first().toObject() != arrange(11000)) return 15;
    Edit::apply(timeline, "importAssets", {{"assets", QJsonArray{
        QJsonObject{{"id", "second"}, {"kind", "video"}, {"path", "/test/second.mp4"}, {"durationMs", 7000}}}}});
    auto shifted = arrange(6000);
    auto segments = shifted["segments"].toArray();
    segments.append(QJsonObject{{"assetId", "second"}, {"inMs", 19000}, {"durationMs", 5000}});
    shifted["segments"] = segments;
    const auto repaired = EditPlan::prepare(timeline, {shifted}, prompt, true, 0, true, true);
    if (repaired.first().toObject()["segments"].toArray().last().toObject()["inMs"].toInt() != 1000) return 17;

    const QJsonObject audioDoc{{"assets", QJsonArray{QJsonObject{{"id", "media"}, {"kind", "video"}, {"hasAudio", true}}}},
        {"clips", QJsonArray{QJsonObject{{"id", "original"}, {"assetId", "media"}, {"track", "video"},
                                       {"durationMs", 5000}, {"volume", .8}},
                             QJsonObject{{"id", "music"}, {"assetId", "media"}, {"track", "audio"},
                                       {"durationMs", 5000}, {"libraryAudioKind", "music"}},
                             QJsonObject{{"id", "voice"}, {"assetId", "media"}, {"track", "voice"},
                                       {"startMs", 1500}, {"durationMs", 1000}},
                             QJsonObject{{"id", "muted"}, {"assetId", "media"}, {"track", "audio"},
                                       {"durationMs", 5000}, {"volume", 0}}}}};
    const QJsonObject measures{{"original", QJsonObject{{"rmsDb", -9}, {"peakDb", -1}}},
        {"voice", QJsonObject{{"rmsDb", -23}, {"peakDb", -12}}}};
    const auto corrections = AudioMix::layout(audioDoc, measures);
    if (corrections.size() != 3 || corrections[0].toObject()["mixDb"].toDouble() >= 0 ||
        corrections[2].toObject()["mixDb"].toDouble() <= 0) return 13;
    auto louderDoc = audioDoc;
    auto louderClips = louderDoc["clips"].toArray();
    auto louderVoice = louderClips[2].toObject();
    louderVoice["volume"] = 1.25;
    louderClips[2] = louderVoice;
    louderDoc["clips"] = louderClips;
    const auto boosted = AudioMix::layout(louderDoc, measures);
    louderVoice["mixDb"] = boosted[2].toObject()["mixDb"];
    if (AudioMix::gain(louderVoice) <= AudioMix::gain(corrections[2].toObject()) * 1.20) return 32;
    const auto adjusted = corrections[1].toObject();
    if (AudioMix::duck(adjusted, 1300) != 1 || AudioMix::duck(adjusted, 1700) > .41 ||
        AudioMix::duck(adjusted, 3000) != 1) return 14;
    const auto revision = QStringLiteral("图表出现时自己合成一个轻提示音，不要额外下载音效，保留原来的配乐。");
    const QJsonObject synth{{"type", "generateSound"}, {"soundId", "chime"}, {"startMs", 900}};
    if (EditPlan::requestsMusic(revision) || EditPlan::prepare(document, {synth,
            QJsonObject{{"type", "addLibraryAudio"}, {"kind", "music"}, {"query", "other track"}},
            QJsonObject{{"type", "addLibraryAudio"}, {"kind", "effect"}, {"query", "other effect"}}},
            revision, true, 0) != QJsonArray{synth}) return 16;
    auto reviewed = timeline;
    Edit::apply(reviewed, "assembleVideo", {{"segments", repaired.first().toObject()["segments"]}});
    Edit::apply(reviewed, "placeLibraryAudio", {{"asset", asset}, {"startMs", 0}, {"durationMs", 11000}, {"kind", "music"}});
    const auto firstClip = reviewed["clips"].toArray().first().toObject()["id"].toString();
    rejected = false;
    try {
        EditPlan::prepare(reviewed, {QJsonObject{{"type", "trim"}, {"clipId", firstClip}, {"durationMs", 2000}}},
            "改变第一个镜头", true, 0, false, false, prompt);
    } catch (const std::exception &) { rejected = true; }
    if (!rejected || !Edit::videoGaps(reviewed).isEmpty()) return 18;
    const QJsonArray scores{QJsonObject{{"label", "A"}, {"value", 8}}, QJsonObject{{"label", "B"}, {"value", 6}}};
    const QJsonObject chartSpec{{"kind", "bar"}, {"title", "评分"}, {"data", scores}};
    const QJsonObject bar{{"type", "createGraphic"}, {"startMs", 4200}, {"durationMs", 4000}, {"graphic", chartSpec}};
    const auto anchored = EditPlan::anchorGraphicsAndEffects(reviewed, {bar}, "2 到 6 秒放一个条形图");
    const auto chart = anchored.first().toObject();
    if (chart["startMs"].toInt() != 2000 || chart["durationMs"].toInt() != 4000) return 19;
    Edit::apply(reviewed, "createGraphic", chart);
    const auto withSound = EditPlan::anchorGraphicsAndEffects(reviewed, {synth},
        "图表出来时给一个合成的提示音");
    if (withSound.first().toObject()["startMs"].toInt() != 2000) return 20;
    return 0;
}
