#include "edits.h"
#include "core/transitions.h"
#include "core/exportselection.h"
#include "core/projectnaming.h"
#include <QDebug>
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QDir>
#include <stdexcept>
#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        if (!(expression))                                                                                   \
            throw std::runtime_error(#expression);                                                           \
    } while (false)
QJsonObject asset(QString id, QString kind, int n) {
    return {{"id", id},       {"kind", kind}, {"path", "/tmp/" + id}, {"durationMs", n}, {"width", 720},
            {"height", 1280}, {"fps", 24}};
}
int main() {
    auto fresh = Edit::newDocument("草稿"), d = fresh;
    auto v = asset("v", "video", 1000), w = asset("w", "video", 2000), a = asset("a", "audio", 3000);
    {
        CHECK(!ExportSelection::options({{"directory", "/tmp"}}, "导出到「/tmp/clips/finished」").contains("directory"));
        CHECK(!ExportSelection::options({{"directory", "/"}}, "导出到「/tmp/clips/finished」").contains("directory"));
        CHECK(ExportSelection::options({}, "导出到 ~/Desktop")["directory"] == QDir::home().filePath("Desktop"));
        CHECK(ExportSelection::name({{"name", "测试{序号}"}}, {}, {}, "{项目名}-{序号}", 3) == "测试{序号}-03");
        CHECK(ProjectNaming::videoTitle("项目名：《🏂 滑雪·初体验（完整版）》.mp4") == "滑雪初体验");
        CHECK(ProjectNaming::videoTitle("画面中可以看到雪山和人物") == "");
        CHECK(ProjectNaming::videoTitle("蓝色背景与方块") == "");
        CHECK(ProjectNaming::videoTitle("标题设计入门") == "标题设计入门");
        const auto frame = [](int time, const QString &description) {
            return QJsonObject{{"sampleMs", time}, {"description", description}};
        };
        const auto picture = [](const QString &id, int start, int in, int duration, bool disabled) {
            return QJsonObject{{"assetId", id}, {"track", "video"}, {"startMs", start}, {"inMs", in},
                               {"durationMs", duration}, {"disabled", disabled}};
        };
        const QJsonObject cut{{"clips", QJsonArray{picture("end", 1000, 500, 1000, false),
            picture("deleted", 0, 0, 1000, true), picture("opening", 0, 1000, 1000, false)}}};
        const auto evidence = [](const QString &id, const QJsonArray &frames) {
            return QJsonObject{{"assetId", id}, {"analysis", QJsonObject{{"segments", frames}}}};
        };
        const auto observations = ProjectNaming::timelineObservations(cut, {
            evidence("end", {frame(600, "教学示范滑雪转弯"), frame(1300, "滑雪结束")}),
            evidence("deleted", {frame(0, "露营"), frame(500, "帐篷")}),
            evidence("opening", {frame(200, "露营画面"), frame(1100, "穿上滑雪板开始练习")})
        });
        CHECK(observations.size() == 3);
        CHECK(observations.first().toObject()["timeMs"] == 100);
        CHECK(observations.last().toObject()["timeMs"] == 1800);
        CHECK(ProjectNaming::localVideoTitle(observations) == "滑雪记录");
        CHECK(ProjectNaming::localVideoTitle({QJsonObject{{"timeMs", 100}, {"description", "滑雪板特写"}},
               QJsonObject{{"timeMs", 900}, {"description", "画面偏暗"}},
               QJsonObject{{"timeMs", 1700}, {"description", "蓝色背景"}}}).isEmpty());
    }
    {
        auto project = fresh;
        QTemporaryFile original;
        CHECK(original.open());
        auto source = asset("unused", "video", 10000);
        source["path"] = original.fileName();
        Edit::apply(project, "importAssets", {{"assets", QJsonArray{source}}, {"append", false}});
        const auto before = project;
        const auto shot = [](int from) {
            return QJsonArray{QJsonObject{{"assetId", "unused"}, {"inMs", from}, {"durationMs", 1500}}};
        };
        Edit::apply(project, "assembleVideo", {{"segments", shot(4000)}});
        CHECK(project["clips"].toArray().first().toObject()["inMs"] == 4000);
        bool rejected = false;
        try { Edit::apply(project, "assembleVideo", {{"segments", shot(1000)}}); }
        catch (const std::exception &) { rejected = true; }
        CHECK(rejected);
        CHECK(Edit::replay(project, Edit::diff(before, project), true) == 0 && project == before);
    }
    {
        auto montage = fresh;
        auto first = asset("first", "video", 75000);
        auto second = asset("second", "video", 72000);
        Edit::apply(montage, "importAssets", {{"assets", QJsonArray{first, second}}});
        const auto before = montage;
        const QJsonArray cuts{QJsonObject{{"assetId", "first"}, {"inMs", 15000}, {"durationMs", 4000}},
                              QJsonObject{{"assetId", "second"}, {"inMs", 34000}, {"durationMs", 3000}}};
        Edit::apply(montage, "assembleVideo", {{"segments", cuts}});
        CHECK(Edit::videoGaps(montage).isEmpty());
        const auto shots = montage["clips"].toArray();
        CHECK(shots.size() == 2 && shots.at(1).toObject()["startMs"].toInt() == 4000);
        Edit::apply(montage, "setTransition", {{"atMs", 4000}, {"transitionId", "dissolve"}, {"durationMs", 320}});
        CHECK(montage["clips"].toArray().at(1).toObject()["transition"].toObject()["id"] == "dissolve");
        CHECK(Edit::videoTimelineRanges(montage).last().second == 7000);
        Edit::alignBeatCuts(montage, {{"beatsMs", QJsonArray{4050}}});
        CHECK(montage["clips"].toArray().at(1).toObject()["startMs"] == 4050);
        CHECK(Edit::videoTimelineRanges(montage).last().second == 7000);
        CHECK(Edit::videoGaps(montage).isEmpty());
        Edit::apply(montage, "setTransition", {{"atMs", 4050}, {"transitionId", "camera-move"}, {"durationMs", 320},
            {"motion", QJsonObject{{"zoom", .22}, {"x", -.08}, {"y", -.06}}}});
        const auto travel = Transition::cuts(montage).first();
        CHECK(travel.kind == Transition::Kind::CameraMove && qAbs(travel.camera.x + .08) < .001);
        const auto incoming = Transition::frame(travel, 4050);
        CHECK(incoming.zoom > 1.2 && incoming.x > 0 && incoming.y > 0);
        CHECK(Edit::videoTimelineRanges(montage).last().second == 7000);
        CHECK(Edit::replay(montage, Edit::diff(before, montage), true) == 0 && montage == before);
    }
    {
        auto tail = fresh;
        tail["clips"] = QJsonArray{
            QJsonObject{{"id", "picture"}, {"track", "video"}, {"startMs", 0}, {"durationMs", 2000}},
            QJsonObject{{"id", "music"}, {"track", "audio"}, {"startMs", 250}, {"durationMs", 6000},
                {"speed", 1.5}, {"sourceDurationMs", 9000}, {"inMs", 100}, {"audioFadeOutMs", 300}},
            QJsonObject{{"id", "voice"}, {"track", "voice"}, {"startMs", 1700}, {"durationMs", 600}},
            QJsonObject{{"id", "captions"}, {"track", "subtitle"}, {"startMs", 1800}, {"durationMs", 300}},
            QJsonObject{{"id", "sticker"}, {"track", "sticker"}, {"startMs", 2000}, {"durationMs", 1200}},
            QJsonObject{{"id", "overlay"}, {"track", "video"}, {"videoLane", "upper"},
                {"startMs", 1500}, {"durationMs", 1200}},
            QJsonObject{{"id", "disabled"}, {"track", "video"}, {"disabled", true},
                {"startMs", 3500}, {"durationMs", 5500}}
        };
        const auto before = tail;
        CHECK(Edit::filmEnd(tail) == 2000 && Edit::videoCueDuration(tail, 1700, 600) == 300);
        CHECK(ExportSelection::range(tail, {{"inMs", 1000}, {"outMs", 9000}})["outMs"] == 2000);
        CHECK(Edit::trimFilmTail(tail) == 6 && Edit::trimFilmTail(tail) == 0);
        const auto kept = tail["clips"].toArray();
        CHECK(kept.size() == 5 && kept.at(1).toObject()["durationMs"] == 1750 &&
              kept.at(1).toObject()["sourceDurationMs"] == 2625 && kept.at(1).toObject()["inMs"] == 100 &&
              kept.at(1).toObject()["audioFadeOutMs"] == 300);
        for (const auto &value : kept) {
            const auto clip = value.toObject();
            CHECK(clip["startMs"].toInteger() + clip["durationMs"].toInteger() <= 2000);
        }
        CHECK(Edit::replay(tail, Edit::diff(before, tail), true) == 0 && tail == before);
        tail["clips"] = QJsonArray{before["clips"].toArray().at(1)};
        CHECK(Edit::filmEnd(tail) == 6250 && Edit::trimFilmTail(tail) == 0);
    }
    auto mixed = fresh;
    auto high = asset("high", "video", 2000);
    high["fps"] = 60;
    Edit::apply(mixed, "importAssets", {{"assets", QJsonArray{v, high}}, {"append", false}});
    Edit::apply(mixed, "addClip", {{"assetId", "high"}});
    CHECK(mixed["fps"] == 60);
    Edit::apply(mixed, "resize", {{"fps", 30}});
    Edit::apply(mixed, "addClip", {{"assetId", "v"}});
    CHECK(mixed["fps"] == 30);
    Edit::apply(mixed, "resize", {{"fpsAutomatic", true}});
    CHECK(mixed["fps"] == 60);
    Edit::apply(d, "importAssets", {{"assets", QJsonArray{v, w, a}}});
    auto all = d;
    CHECK(d["width"] == 720 && d["fps"] == 24 && d["clips"].toArray().size() == 3);
    Edit::apply(d, "importAssets", {{"assets", QJsonArray{v, w, a}}});
    CHECK(d == all);
    auto clips = d["clips"].toArray();
    auto one = clips[0].toObject();
    auto two = clips[1].toObject();
    auto reframed = d;
    Edit::apply(reframed, "resize", {{"width", 1080}, {"height", 1080}});
    Edit::apply(reframed, "framePicture", {{"clipId", one["id"]}, {"mode", "fill"}});
    CHECK(reframed["clips"].toArray().first().toObject()["scaleX"].toDouble() > 1.7);
    Edit::apply(reframed, "framePicture", {{"clipId", one["id"]}, {"mode", "fit"}});
    CHECK(reframed["clips"].toArray().first().toObject()["scaleX"] == 1.);
    CHECK(two["startMs"] == 1000 && clips[2].toObject()["startMs"] == 0);
    Edit::apply(d, "move", {{"clipId", one["id"]}, {"startMs", 1000}});
    CHECK(d["clips"].toArray()[0].toObject()["startMs"] == 2000);
    CHECK(d["clips"].toArray()[1].toObject()["startMs"] == 0);
    // A trimmed, retimed video's detached sound retains its exact source mapping and mixer values.
    auto sourceDoc = all;
    Edit::apply(sourceDoc, "trim", {{"clipId", one["id"]}, {"inMs", 200}, {"durationMs", 600}});
    Edit::apply(sourceDoc, "setSpeed", {{"clipId", one["id"]}, {"speed", 1.5}});
    Edit::apply(sourceDoc, "volume", {{"clipId", one["id"]}, {"volume", .3}});
    Edit::apply(sourceDoc, "setAudioFade", {{"clipId", one["id"]}, {"audioFadeInMs", 50}});
    auto detached = sourceDoc;
    Edit::apply(detached, "detachAudio", {{"clipId", one["id"]}});
    const auto loose = detached["clips"].toArray().last().toObject();
    CHECK(detached["assets"] == sourceDoc["assets"] && loose["separatedFrom"] == one["id"]);
    CHECK(loose["track"] == "audio" && loose["inMs"] == 200 && loose["durationMs"] == 400 &&
          loose["sourceDurationMs"] == 600 && loose["speed"] == 1.5 && loose["volume"] == .3 && loose["audioFadeInMs"] == 50);
    CHECK(detached["clips"].toArray().first().toObject()["audioDetached"].toBool());
    auto detachedUndo = detached;
    CHECK(Edit::replay(detachedUndo, Edit::diff(sourceDoc, detached), true) == 0 && detachedUndo == sourceDoc);
    const auto vocal = asset("voc", "audio", 1000), backing = asset("back", "audio", 1000);
    for (const QString keep : {QString("both"), QString("vocals"), QString("backing")}) {
        auto splitSound = detached;
        QJsonObject options{{"clipId", loose["id"]}, {"expectedClip", loose}, {"keep", keep},
                            {"vocalsAsset", vocal}, {"backingAsset", backing}};
        Edit::apply(splitSound, "separateVocals", options);
        const auto separated = splitSound["clips"].toArray();
        CHECK(separated.size() == detached["clips"].toArray().size() + (keep == "both"));
        int stems = 0;
        for (const auto &entry : separated) {
            auto c = entry.toObject();
            if (!c.contains("audioStem")) continue;
            ++stems;
            CHECK(c["durationMs"] == 400 && c["inMs"] == 200 && c["speed"] == 1.5 && c["volume"] == .3);
            CHECK((c["audioStem"] == "vocals") == (c["track"] == "voice"));
        }
        CHECK(stems == (keep == "both" ? 2 : 1));
        CHECK(Edit::replay(splitSound, Edit::diff(detached, splitSound), true) == 0 && splitSound == detached);
    }
    auto moved = d;
    Edit::apply(d, "split", {{"clipId", two["id"]}, {"atMs", 800}});
    auto split = d;
    auto delta = Edit::diff(moved, split);
    CHECK(Edit::replay(d, delta, true) == 0 && d == moved);
    CHECK(Edit::replay(d, delta, false) == 0 && d == split);
    Edit::apply(d, "subtitle", {{"text", "原字幕"}, {"durationMs", 1000}, {"startMs", 0}});
    auto baseline = d;
    auto s = d["clips"].toArray().last().toObject();
    Edit::apply(d, "subtitle", {{"clipId", s["id"]}, {"text", "AI字幕"}, {"durationMs", 900}});
    auto ai = Edit::diff(baseline, d);
    Edit::apply(d, "subtitle", {{"clipId", s["id"]}, {"text", "人工修订"}});
    CHECK(Edit::replay(d, ai, true) == 1);
    auto final = d["clips"].toArray().last().toObject();
    CHECK(final["text"] == "人工修订" && final["durationMs"] == 1000);
    auto imports = Edit::diff(fresh, all);
    auto changed = all;
    Edit::apply(changed, "addClip", {{"assetId", "a"}});
    CHECK(Edit::replay(changed, imports, true) == 1 && changed["assets"].toArray().size() == 1 &&
          changed["clips"].toArray().size() == 1);
    Edit::apply(d, "rename", {{"name", "用户名称"}});
    Edit::apply(d, "rename", {{"name", "助手名称"}, {"manual", false}});
    CHECK(d["name"] == "用户名称");
    try {
        Edit::apply(d, "trim", {{"clipId", one["id"]}, {"durationMs", 9000}});
        return 1;
    } catch (std::runtime_error &) {
    }
    auto manualTail = split;
    auto tail = manualTail["clips"].toArray().at(2).toObject();
    Edit::apply(manualTail, "volume", {{"clipId", tail["id"]}, {"volume", 0.5}});
    CHECK(Edit::replay(manualTail, delta, true) >= 1);
    CHECK(manualTail["clips"].toArray().at(1).toObject()["durationMs"] == 800);
    CHECK(manualTail["clips"].toArray().at(2).toObject()["volume"] == 0.5);
    Edit::apply(d, "setStyleDimensions", {{"writingStyleId", "w"}, {"voiceStyleId", "v"}});
    CHECK(d["writingStyleId"] == "w" && d["voiceStyleId"] == "v");
    Edit::apply(d, "trashProject", {});
    CHECK(!d["trashedAt"].toString().isEmpty());
    Edit::apply(d, "restoreProject", {});
    CHECK(!d.contains("trashedAt"));
    Edit::apply(d, "resize", {{"width", 1080}, {"height", 1920}, {"fps", 60}});
    CHECK(d["width"] == 1080 && d["height"] == 1920 && d["fps"] == 60);
    auto stable = d;
    try {
        Edit::apply(d, "resize", {{"width", 101}});
        return 2;
    } catch (std::runtime_error &) {
    }
    CHECK(d == stable);
    auto imported = all;
    auto wipe = Edit::diff(all, fresh);
    CHECK(Edit::replay(imported, wipe, false) == 0 && imported == fresh);
    CHECK(Edit::replay(imported, wipe, true) == 0 && imported == all);
    auto next = d;
    next["updatedAt"] = "a";
    next["revision"] = 100;
    CHECK(Edit::diff(d, next).isEmpty());
    auto beforeFailed = d;
    try {
        Edit::apply(d, "importAssets", {{"assets", QJsonArray{asset("new", "video", 100), QJsonObject{}}}});
        return 3;
    } catch (std::runtime_error &) {
    }
    CHECK(d == beforeFailed);
    auto captionBefore = d["clips"].toArray().last().toObject();
    Edit::apply(d, "split", {{"clipId", one["id"]}, {"atMs", 2500}});
    CHECK(d["clips"].toArray().last().toObject() == captionBefore);
    auto voices = Edit::newDocument("配音");
    auto firstVoice = asset("voice1", "audio", 1800), secondVoice = asset("voice2", "audio", 2200);
    QJsonObject voiceArgs{
        {"startMs", 120}, {"durationMs", 1400}, {"caption", true}, {"text", "第一版"}, {"asset", firstVoice}};
    Edit::apply(voices, "voiceClip", voiceArgs);
    auto vc = voices["clips"].toArray().at(0).toObject(), sc = voices["clips"].toArray().at(1).toObject();
    CHECK(!vc["pairId"].toString().isEmpty() && vc["pairId"] == sc["pairId"]);
    Edit::apply(voices, "volume", {{"clipId", vc["id"]}, {"volume", .4}});
    Edit::apply(voices, "subtitle", {{"clipId", sc["id"]}, {"text", "保留手改"}});
    voiceArgs["asset"] = secondVoice;
    voiceArgs["text"] = "新配音";
    voiceArgs["durationMs"] = 1700;
    Edit::apply(voices, "voiceClip", voiceArgs);
    CHECK(voices["clips"].toArray().size() == 2);
    auto newVoice = voices["clips"].toArray().at(0).toObject(),
         newSub = voices["clips"].toArray().at(1).toObject();
    CHECK(newVoice["id"] == vc["id"] && newVoice["assetId"] == "voice2" && newVoice["volume"] == .4);
    CHECK(newSub["id"] == sc["id"] && newSub["text"] == "保留手改" && newSub["durationMs"] == 1700);
    Edit::apply(voices, "remove", {{"clipId", sc["id"]}});
    Edit::apply(voices, "voiceClip", voiceArgs);
    CHECK(voices["clips"].toArray().size() == 1);

    const auto beforeParagraph = voices;
    const QJsonArray cues{QJsonObject{{"text", "开头一句"}, {"startMs", 0}, {"endMs", 760}},
                          QJsonObject{{"text", "接着说完"}, {"startMs", 760}, {"endMs", 1700}}};
    QJsonObject paragraph{{"text", "开头一句，接着说完。"}, {"asset", asset("paragraph", "audio", 1700)},
        {"startMs", 120}, {"durationMs", 1700}, {"replaceVoiceClipIds", QJsonArray{newVoice["id"]}},
        {"alignedCaptions", cues}};
    Edit::apply(voices, "voiceClip", paragraph);
    const auto paragraphClips = voices["clips"].toArray();
    CHECK(paragraphClips.size() == 3);
    const auto combined = paragraphClips.at(0).toObject();
    CHECK(combined["track"] == "voice" && combined["durationMs"] == 1700 && combined["id"] != newVoice["id"]);
    CHECK(combined["volume"] == .4);
    CHECK(paragraphClips.at(1).toObject()["paragraphVoiceId"] == combined["id"]);
    CHECK(paragraphClips.at(2).toObject()["paragraphVoiceId"] == combined["id"]);
    CHECK(paragraphClips.at(2).toObject()["startMs"] == 880 && paragraphClips.at(2).toObject()["text"] == "接着说完");
    auto restoredVoices = voices;
    Edit::replay(restoredVoices, Edit::diff(beforeParagraph, voices), true);
    CHECK(Edit::diff(beforeParagraph, restoredVoices).isEmpty());

    auto audioDoc = Edit::newDocument("配乐复用");
    QJsonObject music{{"kind", "music"}, {"asset", a}, {"startMs", 0}, {"durationMs", 1200}};
    Edit::apply(audioDoc, "placeLibraryAudio", music);
    const auto originalMusic = audioDoc["clips"].toArray().first().toObject();
    Edit::apply(audioDoc, "placeLibraryAudio", music);
    CHECK(audioDoc["clips"].toArray().size() == 2);
    music["reuseMusic"] = true;
    music["volumeDb"] = -20;
    Edit::apply(audioDoc, "placeLibraryAudio", music);
    CHECK(audioDoc["clips"].toArray().size() == 1);
    CHECK(audioDoc["clips"].toArray().first().toObject()["id"] == originalMusic["id"]);
    CHECK(qAbs(audioDoc["clips"].toArray().first().toObject()["volume"].toDouble() - .1) < .0001);
    music["startMs"] = 1200;
    Edit::apply(audioDoc, "placeLibraryAudio", music);
    CHECK(audioDoc["clips"].toArray().size() == 2);

    QTemporaryDir legacyDir;
    CHECK(legacyDir.isValid());
    QDir root(legacyDir.path());
    CHECK(root.mkpath("generated/run1") && root.mkpath("generated/run2"));
    auto legacy = Edit::newDocument("旧配音工程");
    auto oldAudio = asset("legacy1", "audio", 1400);
    oldAudio["path"] = root.filePath("generated/run1/a.wav");
    oldAudio["name"] = "旧句";
    CHECK(!Edit::isImportedAsset(oldAudio));
    auto oldImport = oldAudio;
    oldImport["size"] = 1024;
    CHECK(Edit::isImportedAsset(oldImport));
    CHECK(!Edit::isImportedAsset({{"kind", "audio"}, {"generated", true}}));
    CHECK(!Edit::isImportedAsset({{"kind", "audio"}, {"audioLibrary", QJsonObject{}}}));
    CHECK(!Edit::isImportedAsset({{"kind", "video"}, {"motion", QJsonObject{}}}));
    QJsonObject oldArgs{
        {"startMs", 300}, {"durationMs", 1400}, {"text", "旧句"}, {"caption", true}, {"asset", oldAudio}};
    Edit::apply(legacy, "voiceClip", oldArgs);
    auto legacyClips = legacy["clips"].toArray();
    for (int i = 0; i < legacyClips.size(); ++i) {
        auto old = legacyClips.at(i).toObject();
        old.remove("generatedState");
        old.remove("generatedCaption");
        old.remove("pairId");
        if (old["track"] == "subtitle")
            old["text"] = "旧项目中的手改字幕";
        legacyClips[i] = old;
    }
    legacy["clips"] = legacyClips;
    auto newAudio = asset("legacy2", "audio", 1700);
    newAudio["path"] = root.filePath("generated/run2/b.wav");
    newAudio["name"] = "再配";
    oldArgs["asset"] = newAudio;
    oldArgs["text"] = "再配";
    oldArgs["durationMs"] = 1700;
    Edit::apply(legacy, "voiceClip", oldArgs);
    CHECK(legacy["clips"].toArray().size() == 2 &&
          legacy["clips"].toArray().first().toObject()["assetId"] == "legacy2");
    CHECK(legacy["clips"].toArray().last().toObject()["text"] == "旧项目中的手改字幕");
    auto edits = all;
    QTemporaryFile local;
    CHECK(local.open());
    Edit::apply(edits, "setProxy", {{"assetId", "v"}, {"proxyPath", local.fileName()}});
    auto replacement = v;
    replacement["path"] = local.fileName();
    replacement["id"] = "ignored";
    Edit::apply(edits, "relinkAsset", {{"assetId", "v"}, {"asset", replacement}});
    CHECK(edits["assets"].toArray().first().toObject()["id"] == "v" && edits["clips"] == all["clips"]);
    CHECK(!edits["assets"].toArray().first().toObject().contains("proxyPath"));
    replacement["durationMs"] = 100;
    try {
        Edit::apply(edits, "relinkAsset", {{"assetId", "v"}, {"asset", replacement}});
        return 4;
    } catch (std::runtime_error &) {
    }
    auto beforeLook = edits;
    Edit::apply(edits, "setLook", {{"clipId", one["id"]}, {"preset", "warm"}, {"saturation", 1.2}});
    auto lookPatch = Edit::diff(beforeLook, edits);
    Edit::apply(edits, "setLook", {{"clipId", one["id"]}, {"contrast", 1.2}});
    CHECK(Edit::replay(edits, lookPatch, true) == 0);
    CHECK(edits["clips"].toArray().first().toObject()["look"].toObject() == QJsonObject({{"contrast", 1.2}}));
    Edit::apply(edits, "setFade", {{"clipId", one["id"]}, {"fadeInMs", 300}, {"fadeOutMs", 300}});
    try {
        Edit::apply(edits, "setFade", {{"clipId", one["id"]}, {"fadeOutMs", 1000}});
        return 5;
    } catch (std::runtime_error &) {
    }
    auto migrationDoc = beforeLook;
    Edit::apply(migrationDoc,"setLook",{{"clipId",one["id"]},{"preset","warm"},{"brightness",.2},{"contrast",1.2}});
    Edit::apply(migrationDoc,"setAdjustments",{{"clipId",one["id"]},{"brightness",0}});
    auto migrated = migrationDoc["clips"].toArray().first().toObject();
    CHECK(migrated["brightness"]==0 && !migrated["look"].toObject().contains("brightness") &&
          migrated["look"].toObject()["preset"]=="warm" && migrated["look"].toObject()["contrast"]==1.2);
    auto speedDoc = all;
    auto originals = speedDoc;
    Edit::apply(speedDoc, "setSpeed", {{"clipId", one["id"]}, {"speed", 2}});
    auto fast = speedDoc["clips"].toArray().first().toObject();
    CHECK(fast["durationMs"].toInteger() * 2 == one["durationMs"].toInteger());
    auto speedPatch = Edit::diff(originals, speedDoc);
    CHECK(Edit::replay(speedDoc, speedPatch, true) == 0 && speedDoc["clips"] == originals["clips"]);
    CHECK(Edit::replay(speedDoc, speedPatch, false) == 0);
    Edit::apply(speedDoc, "split", {{"clipId", one["id"]}, {"atMs", 100}});
    auto right = speedDoc["clips"].toArray().at(1).toObject();
    CHECK(right["inMs"].toInteger() == 200 &&
          right["sourceDurationMs"].toInteger() == one["durationMs"].toInteger() - 200);
    auto stickerDoc = fresh;
    Edit::apply(stickerDoc, "addSticker", {{"stickerId", "tag-note"}, {"startMs", 300}, {"durationMs", 1500}});
    const auto sticker = stickerDoc["clips"].toArray().first().toObject();
    CHECK(sticker["track"] == "sticker" && sticker["assetId"].toString().isEmpty());
    CHECK(sticker["startMs"] == 300 && sticker["durationMs"] == 1500);
    auto stickerBefore = stickerDoc;
    Edit::apply(stickerDoc, "setSticker", {{"clipId", sticker["id"]}, {"stickerX", .2}, {"stickerY", .8},
                 {"stickerScale", 1.6}, {"stickerRotation", -25}, {"stickerColor", "#228866"},
                 {"stickerText", "可编辑"}, {"stickerPadding", 17}, {"stickerWidth", 150}, {"durationMs", 2100}});
    const auto styledSticker = stickerDoc["clips"].toArray().first().toObject();
    CHECK(styledSticker["stickerAutoSize"] == true && styledSticker["stickerPadding"] == 17 && styledSticker["stickerWidth"] == 150);
    CHECK(styledSticker["stickerText"] == "可编辑" && styledSticker["stickerColor"] == "#228866" &&
          styledSticker["stickerScale"] == 1.6 && styledSticker["stickerRotation"] == -25);
    for (auto args : {QJsonObject{{"stickerMotion",7}},QJsonObject{{"stickerMotionMs",0}},
                      QJsonObject{{"stickerText",QString(33,'a')}},QJsonObject{{"stickerWidth",999}}}) {
        args["clipId"]=sticker["id"];
        bool rejected=false;
        try { Edit::apply(stickerDoc,"setSticker",args); }
        catch(const std::exception &) { rejected=true; }
        CHECK(rejected && stickerDoc["clips"].toArray().first().toObject()==styledSticker);
    }
    auto stickerPatch = Edit::diff(stickerBefore, stickerDoc);
    CHECK(Edit::replay(stickerDoc, stickerPatch, true) == 0 && stickerDoc == stickerBefore);
    CHECK(Edit::replay(stickerDoc, stickerPatch, false) == 0 &&
          stickerDoc["clips"].toArray().first().toObject() == styledSticker);
    Edit::apply(stickerDoc, "split", {{"clipId", sticker["id"]}, {"atMs", 800}});
    CHECK(stickerDoc["clips"].toArray().last().toObject()["inMs"] == 500);
    Edit::apply(stickerDoc, "trim", {{"clipId", sticker["id"]}, {"durationMs", 700}});
    CHECK(stickerDoc["clips"].toArray().first().toObject()["durationMs"] == 700);
    try {
        Edit::apply(stickerDoc, "addSticker", {{"stickerId", "missing-template"}});
        return 6;
    } catch (const std::runtime_error &) {
    }
    auto linkedDoc = all;
    const auto soundId = linkedDoc["clips"].toArray().at(2).toObject()["id"].toString();
    Edit::apply(linkedDoc, "subtitle", {{"text", "识别结果"}, {"startMs", 200}, {"durationMs", 350}});
    Edit::apply(linkedDoc, "subtitle", {{"text", "手动字幕"}, {"startMs", 100}, {"durationMs", 300}});
    auto linkedClips = linkedDoc["clips"].toArray();
    auto linkedCaption = linkedClips.at(3).toObject();
    linkedCaption["transcribedFrom"] = soundId;
    auto snapshot = linkedCaption;
    snapshot.remove("id");
    linkedCaption["transcriptionOriginal"] = snapshot;
    linkedCaption["text"] = "修正识别文字";
    linkedClips[3] = linkedCaption;
    linkedDoc["clips"] = linkedClips;
    Edit::apply(linkedDoc, "move", {{"clipId", soundId}, {"startMs", 600}});
    linkedClips = linkedDoc["clips"].toArray();
    CHECK(linkedClips.at(3).toObject()["startMs"] == 800 &&
          linkedClips.at(3).toObject()["transcriptionOriginal"].toObject()["startMs"] == 800 &&
          linkedClips.at(3).toObject()["text"] == "修正识别文字" && linkedClips.at(4).toObject()["startMs"] == 100);
    qInfo() << "编辑：去重、纵向尺寸、重排、分割、撤销与重复、字段冲突、素材引用和手动名称保护均通过";
}
