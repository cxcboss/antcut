#include "studio.h"
#include "common.h"
#include "core/edits.h"
#include "derivedaudioauthority.h"
#include "providerwholescope.h"
#include "media/audiomix.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"
#include <QFutureWatcher>
#include <QtConcurrent>
#include <algorithm>

namespace {
struct PictureSample {
    double light = 0, warmth = 0, tint = 0;
};
PictureSample sample(const QImage &image) {
    const auto small = image.convertToFormat(QImage::Format_RGB32).scaled(44, 44, Qt::KeepAspectRatio);
    QList<double> levels, redBlue, green;
    for (int y = small.height() / 8; y < small.height() * 7 / 8; ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(small.constScanLine(y));
        for (int x = small.width() / 8; x < small.width() * 7 / 8; ++x) {
            const auto rgb = row[x];
            const auto r = qRed(rgb) / 255., g = qGreen(rgb) / 255., b = qBlue(rgb) / 255.;
            const auto y = .2126 * r + .7152 * g + .0722 * b;
            if (y < .045 || y > .98) continue;
            levels.append(y);
            if (qMax(r, qMax(g, b)) - qMin(r, qMin(g, b)) < .26) {
                redBlue.append(r - b);
                green.append(g - (r + b) / 2);
            }
        }
    }
    const auto middle = [](QList<double> values) {
        if (values.isEmpty()) return 0.;
        auto mid = values.begin() + values.size() / 2;
        std::nth_element(values.begin(), mid, values.end());
        return *mid;
    };
    return {middle(levels), middle(redBlue), middle(green)};
}

QJsonArray pictureMatch(const QJsonObject &document, bool fill) {
    QJsonArray result;
    QList<QJsonObject> clips;
    QList<qint64> times;
    if (!fill) {
        for (const auto &entry : document["clips"].toArray()) {
            const auto clip = entry.toObject();
            if (clip["track"] != "video" || !clip["videoLane"].toString().isEmpty() || clip["disabled"].toBool()) continue;
            clips.append(clip);
        }
        std::stable_sort(clips.begin(), clips.end(), [](const auto &left, const auto &right) {
            return left["startMs"].toInteger() < right["startMs"].toInteger();
        });
        if (clips.size() > 24) clips.resize(24);
        for (const auto &clip : clips)
            times.append(clip["startMs"].toInteger() + clip["durationMs"].toInteger() / 2);
        const auto frames = MediaEngine::reviewFrames(document, times);
        for (qsizetype i = 1; i < frames.size() && i < clips.size(); ++i) {
            const auto current = sample(frames[i]);
            const auto neighbor = sample(frames[i - 1]);
            if (current.light <= 0 || neighbor.light <= 0 || qAbs(current.light - neighbor.light) > .28) continue;
            auto clip = clips[i];
            const auto delta = [](double difference, double sensitivity, int limit) {
                return qBound(-limit, qRound(difference * sensitivity), limit);
            };
            const auto brightness = delta(neighbor.light - current.light, 85, 12);
            const auto temperature = delta(neighbor.warmth - current.warmth, 62, 10);
            const auto tint = delta(neighbor.tint - current.tint, 52, 8);
            if (brightness == 0 && temperature == 0 && tint == 0) continue;
            result.append(QJsonObject{{"type", "setAdjustments"}, {"clipId", clip["id"]},
                {"brightness", qBound(-100, clip["brightness"].toInt() + brightness, 100)},
                {"temperature", qBound(-100, clip["temperature"].toInt() + temperature, 100)},
                {"tint", qBound(-100, clip["tint"].toInt() + tint, 100)}});
        }
    } else {
        for (const auto &entry : document["clips"].toArray()) {
            const auto clip = entry.toObject();
            if (clip["track"] == "video" && clip["videoLane"].toString().isEmpty() && !clip["disabled"].toBool())
                result.append(QJsonObject{{"type", "framePicture"}, {"clipId", clip["id"]}, {"mode", "fill"}});
        }
    }
    return result;
}
}

void Studio::technicalEdit(const QString &type) {
    safe([&] {
        require(QStringList{"autoMixAudio", "unifyPicture"}.contains(type), "找不到这个处理工具");
        guardManual();
        const auto id = newId(), pid = scope(), label = type == "autoMixAudio" ? QStringLiteral("平衡全片声音") : QStringLiteral("匹配画面色调");
        const auto message = newId();
        recordMessage(pid, {{"id", message}, {"text", label}, {"role", "user"},
                            {"status", "running"}, {"createdAt", nowISO()}});
        QJsonObject job{{"id", id}, {"projectId", pid}, {"scope", pid}, {"messageId", message}, {"prompt", label},
            {"status", "queued"}, {"stage", "execute"}, {"index", 0}, {"name", current["name"]}, {"phase", label},
            {"connectionId", "local"}, {"manualTechnical", true}, {"createdAt", nowISO()},
            {"commands", QJsonArray{QJsonObject{{"type", type}, {"stepId", newId()}}}}};
        updateJob(job);
        pump();
    });
}

void Studio::executeFinishing(const QJsonObject &job, const QJsonObject &command, const QString &step,
                              const std::function<void()> &done) {
    const auto id = job["id"].toString(), pid = job["projectId"].toString();
    const auto actor = job["manualTechnical"].toBool() ? QStringLiteral("用户") : QStringLiteral("AI");
    const bool mixing = command["type"] == "autoMixAudio";
    const bool cameraDialogue = command["prioritizeDialogue"].toBool() ||
        job["editorSkill"].toObject()["id"] == "interview";
    const auto doc = db.get("documents",pid);
    require(!doc.isEmpty(),"找不到要处理的草稿");
    const auto ownerText=job["prompt"].toString(),intentAtDispatch=editIntent(job);
    const bool userTechnical=job["manualTechnical"].toBool();
    const bool certifiedAppearance=!mixing&&ProviderWholeScope::pending(job);
    if(certifiedAppearance){
        const auto proof=ProviderWholeScope::current(db,job,doc);
        require(proof.value("constraints").toObject().value("appearanceMatch").toBool()&&
            command.value("mode").toString().isEmpty(),"本轮画面匹配要求待核对");
    }
    if(mixing&&!userTechnical)
        require(DerivedAudioAuthority::ownerAuthority(ownerText,intentAtDispatch).mix,"本轮未授权全片混音");
    const auto epoch = epochs.value(id);
    auto watcher = new QFutureWatcher<QJsonArray>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [=, this] {
        watcher->deleteLater();
        if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
        try {
            if(mixing&&!userTechnical){
                const auto currentJob=db.get("jobs",id);
                require(currentJob["projectId"]==pid&&currentJob["scope"]==job["scope"]&&
                    currentJob["prompt"]==ownerText&&editIntent(currentJob)==intentAtDispatch&&DerivedAudioAuthority::ownerAuthority(ownerText,intentAtDispatch).mix&&
                    db.get("documents",pid)==doc,"混音期间草稿或授权已变化");
            }
            const auto values = watcher->result();
            if(certifiedAppearance){
                const auto currentJob=db.get("jobs",id),actual=db.get("documents",pid);
                const auto spec=ProviderWholeScope::nativeConstraints(db,currentJob,actual);
                require(currentJob.value("prompt")==ownerText&&currentJob.value("projectId")==pid&&actual==doc&&
                    !spec.isEmpty()&&spec.value("appearanceMatch").toBool(),"画面匹配期间草稿或授权已变化");
                auto shadow=actual;
                if(!values.isEmpty())Edit::applyTimelineAction(shadow,"applyPictureMatch",{{"changes",values}});
                WholePurpose::verifyPicture(spec,actual,shadow);
            }
            const bool changed = !values.isEmpty() &&
                edit(pid, mixing ? "applyAudioMix" : "applyPictureMatch", {{"changes", values}}, actor, id, step);
            if (!db.applied(step)) db.markApplied(step);
            auto result = db.get("jobs", id);
            auto details = result["audioNotices"].toArray();
            const bool ducked = mixing && std::any_of(values.cbegin(), values.cend(), [](const auto &value) {
                return !value.toObject()["mixEnvelope"].toArray().isEmpty();
            });
            const auto notice = changed ?
                (ducked ? QStringLiteral("已校准各轨音量，在对白或配音段压低背景") :
                    (mixing ? QStringLiteral("已校准各轨音量") : QStringLiteral("已匹配相邻镜头的画面"))) :
                (mixing ? QStringLiteral("没有需要再调整的音轨") : QStringLiteral("未发现需匹配的相邻镜头"));
            if (!details.contains(notice)) details.append(notice);
            result["audioNotices"] = details;
            updateJob(result);
            done();
        } catch (const std::exception &error) {
            failJob(id, QString::fromUtf8(error.what()));
        }
    });
    watcher->setFuture(QtConcurrent::run([doc, mixing, command, cameraDialogue] {
        if (!mixing) return pictureMatch(doc, command["mode"] == "fill");
        QJsonObject measurements;
        for (const auto &entry : doc["clips"].toArray()) {
            if (measurements.size() >= 24) break;
            const auto clip = entry.toObject();
            const auto track = clip["track"].toString(), id = clip["id"].toString();
            if (clip["disabled"].toBool() || (track != "video" && track != "audio" && track != "voice")) continue;
            try {
                const auto source = Edit::transcriptionSource(doc, id);
                const auto values = AudioTiming::measure(source);
                if (!values.isEmpty()) measurements[id] = values;
            } catch (const std::exception &) {}
        }
        return AudioMix::layout(doc, measurements, cameraDialogue);
    }));
}
