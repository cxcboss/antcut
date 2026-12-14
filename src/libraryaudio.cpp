#include "studio.h"
#include "derivedaudioauthority.h"
#include "audiocatalog.h"
#include "common.h"
#include "core/edits.h"
#include "media/mediaengine.h"
#include "platform/voiceplayer.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QTimer>
#include <cmath>

void Studio::initializeAudioLibrary() {
    audioCatalog = new AudioCatalog(directory, db, this);
    audioPlayer = new VoicePlayer(this);
    refreshAudioCache();
    connect(audioPlayer, &VoicePlayer::finished, this, [this](const QString &error) {
        stopLibraryAudio();
        if (!error.isEmpty()) failure(error);
    });
    connect(media, &MediaEngine::playingChanged, this, [this] {
        if (media->playing()) stopLibraryAudio();
    });
}

void Studio::refreshAudioCache() { audioCachedRows = audioCatalog->cached().toVariantList(); }
QVariantList Studio::cachedLibraryAudio() const { return audioCachedRows; }

void Studio::searchLibraryAudio(const QString &kind, const QString &query, bool more) {
    if (kind != "music" && kind != "effect") return;
    if (more && (audioSearching || !audioHasMore)) return;
    const auto revision = ++audioSearchRevision;
    const int page = more ? audioPage + 1 : 1;
    if (!more) {
        audioRows = {};
        audioHasMore = false;
    }
    audioSearching = true;
    audioStatus.clear();
    emit libraryAudioChanged();
    audioCatalog->search(kind, query, page, [this, revision, page](const QJsonArray &rows, bool next, const QString &error) {
        if (revision != audioSearchRevision) return;
        audioSearching = false;
        audioStatus = error;
        if (error.isEmpty()) {
            audioPage = page;
            audioHasMore = next;
            QSet<QString> known;
            for (const auto &entry : audioRows) known.insert(entry.toObject()["id"].toString());
            for (const auto &entry : rows)
                if (!known.contains(entry.toObject()["id"].toString())) audioRows.append(entry);
        }
        emit libraryAudioChanged();
    });
}

QJsonObject Studio::findLibraryAudio(const QString &id) const {
    if (id.isEmpty()) return {};
    for (const auto &entry : audioRows) {
        const auto row = entry.toObject();
        if (row["id"] == id) return row;
    }
    return audioCatalog->cachedEntry(id);
}

void Studio::stopLibraryAudio() {
    ++audioPreviewRevision;
    if (audioPreviewId.isEmpty()) return;
    audioPreviewId.clear();
    audioPlayer->stop();
    emit libraryAudioChanged();
}

void Studio::previewLibraryAudio(const QString &id) {
    const bool stopping = id == audioPreviewId;
    stopLibraryAudio();
    if (stopping) return;
    safe([&] {
        const auto row = findLibraryAudio(id);
        require(!row.isEmpty(), "这条音频已离开当前列表");
        if (media->playing()) media->playPause();
        stopVoicePreview();
        audioPreviewId = id;
        const auto revision = audioPreviewRevision;
        emit libraryAudioChanged();
        audioCatalog->fetch(row, [this, revision](const QJsonObject &asset, const QString &error) {
            refreshAudioCache();
            emit libraryAudioChanged();
            if (revision != audioPreviewRevision) return;
            const auto result = error.isEmpty() ? audioPlayer->play(asset["path"].toString()) : error;
            if (!result.isEmpty()) {
                stopLibraryAudio();
                failure(result);
            } else {
                QTimer::singleShot(30000, this, [this, revision] {
                    if (revision == audioPreviewRevision) stopLibraryAudio();
                });
            }
        });
    });
}

void Studio::addLibraryAudio(const QString &id, qint64 at) {
    safe([&] {
        guardManual();
        if (audioAdding.contains(id)) return;
        const auto row = findLibraryAudio(id);
        require(!row.isEmpty(), "这条音频已离开当前列表");
        const auto projectId = scope();
        audioAdding.insert(id);
        emit libraryAudioChanged();
        audioCatalog->fetch(row, [this, id, projectId, at, row](const QJsonObject &asset, const QString &error) {
            audioAdding.remove(id);
            refreshAudioCache();
            emit libraryAudioChanged();
            safe([&] {
                require(error.isEmpty(), error);
                require(!isLocked(projectId), "AI 正在修改该草稿，请稍后添加");
                const auto doc = db.get("documents", projectId);
                require(!doc.isEmpty() && doc["trashedAt"].toString().isEmpty(), "草稿已移到最近删除");
                QJsonObject args{{"asset", asset}, {"kind", row["kind"]}, {"startMs", at}};
                const auto picture = Edit::videoTimelineRanges(doc);
                const auto pictureEnd = picture.isEmpty() ? 0 : picture.last().second;
                if (at < pictureEnd) args["durationMs"] = pictureEnd - at;
                edit(projectId, "placeLibraryAudio", args);
                if (scope() == projectId) {
                    stopLibraryAudio();
                    const auto clips = current["clips"].toArray();
                    if (!clips.isEmpty()) setSelectedClipId(clips.last().toObject()["id"].toString());
                }
            });
        });
    });
}

void Studio::copyLibraryAudioCredit(const QString &id) {
    safe([&] {
        auto row = findLibraryAudio(id);
        if (row.isEmpty()) {
            for (const auto &entry : current["assets"].toArray()) {
                const auto meta = entry.toObject()["audioLibrary"].toObject();
                if (meta["id"] == id) { row = meta; break; }
            }
        }
        require(!row.isEmpty(), "找不到这条素材的授权信息");
        auto credit = QStringLiteral("《%1》").arg(row["title"].toString());
        if (!row["creator"].toString().isEmpty()) credit += " — " + row["creator"].toString();
        credit += "\n" + row["pageUrl"].toString() + "\n" + row["license"].toString() + " · " + row["licenseUrl"].toString();
        if (row["requiresCredit"].toBool()) credit += "\n用于视频配乐并经剪辑。";
        QGuiApplication::clipboard()->setText(credit);
        feedback("已复制音频署名");
    });
}

void Studio::executeLibraryAudio(const QJsonObject &job, const QJsonObject &command, const QString &step,
                                 const std::function<void()> &done) {
    const auto id = job["id"].toString(), pid = job["projectId"].toString();
    const auto kind = command["kind"].toString(), query = command["query"].toString().simplified();
    const auto original= db.get("documents",pid);
    const auto owner=job["prompt"].toString(),intentAtDispatch=editIntent(job);
    require(DerivedAudioAuthority::commandAllowed(DerivedAudioAuthority::ownerAuthority(owner,intentAtDispatch),command,original),
        "本轮未授权新增库音频");
    const auto audioId = command["audioId"].toString();
    require(!pid.isEmpty(), "请先打开要配乐的草稿");
    require(kind == "music" || kind == "effect", "音频类型必须为音乐或音效");
    require(query.size() <= 160 && (!query.isEmpty() || !audioId.isEmpty()), "请指定音频名称或场景");
    require(command["startMs"].isDouble() && command["startMs"].toInteger(-1) >= 0 &&
            command["startMs"].toInteger() <= 86400000, "音频起点无效");
    require(!command.contains("durationMs") || (command["durationMs"].isDouble() &&
            command["durationMs"].toInteger() > 0 && command["durationMs"].toInteger() <= 86400000), "音频时长无效");
    const auto gain = command["volumeDb"].toDouble(-100);
    require(!command.contains("volumeDb") || (std::isfinite(gain) && gain >= -60 && gain <= 6), "音频音量无效");
    const auto epoch = epochs.value(id);
    const auto active = [this, id, epoch] { return epochs.value(id) == epoch && activeJobs.contains(id); };
    const auto at = command["startMs"].toInteger();
    const auto picture = Edit::videoTimelineRanges(db.get("documents", pid));
    const auto pictureEnd = picture.isEmpty() ? 0 : picture.last().second;
    auto duration = command["durationMs"].toInteger(kind == "effect" ? 0 : qMax<qint64>(0, pictureEnd - at));
    if (at < pictureEnd)
        duration = duration > 0 ? qMin(duration, pictureEnd - at) : pictureEnd - at;
    const auto defaultEffectLength = command.contains("durationMs") ? duration : qint64(5000);
    const auto commit = [this, id, pid, step, command, done, active, kind, at, duration, defaultEffectLength, original, owner, intentAtDispatch, scopeId=job["scope"].toString()]
                        (const QJsonObject &asset, const QString &error) {
        if (!active()) return;
        if (!error.isEmpty()) {
            auto pending = db.get("jobs", id);
            const auto review = pending["editReview"].toObject();
            if ((review["continuous"].toBool() || review["expert"].toBool() ||
                 containsAny(pending["prompt"].toString(), {"找不到", "可以先剪", "先剪"})) &&
                !Edit::videoTimelineRanges(db.get("documents", pid)).isEmpty()) {
                auto notes = pending["audioNotices"].toArray();
                const auto note = (kind == "music" ? QStringLiteral("配乐未添加 · ") : QStringLiteral("音效未添加 · ")) + error;
                if (!notes.contains(note)) notes.append(note);
                pending["audioNotices"] = notes;
                updateJob(pending);
                db.markApplied(step);
                done();
            } else failJob(id, error);
            return;
        }
        try {
            const auto currentJob=db.get("jobs",id);
            require(currentJob["projectId"]==pid&&currentJob["scope"]==scopeId&&currentJob["prompt"]==owner&&editIntent(currentJob)==intentAtDispatch&&
                db.get("documents",pid)==original&&
                DerivedAudioAuthority::commandAllowed(DerivedAudioAuthority::ownerAuthority(owner,intentAtDispatch),command,original),
                "新增音频期间草稿或授权已变化");
            QJsonObject args{{"asset", asset}, {"kind", kind}, {"startMs", at}};
            auto length = duration;
            if (kind == "effect") length = length > 0 ? qMin(length, defaultEffectLength) : defaultEffectLength;
            if (length > 0) args["durationMs"] = length;
            if (command.contains("volumeDb")) args["volumeDb"] = command["volumeDb"];
            // "Add a soundtrack" grants a new row. It is never authority
            // to reuse an old cue by changing its gain or deleting duplicates.
            // Job-step idempotency remains handled by the native applied receipt.
            args["reuseMusic"]=false;
            const auto verifyNewRow=[&](const QJsonObject&after){
                const auto old=original["clips"].toArray(),rows=after["clips"].toArray();
                require(rows.size()==old.size()+1,"新增音频不能改变原草稿行数");
                QSet<QString> oldIds;
                for(auto v:old){const auto r=v.toObject();const auto cid=r["id"].toString();
                    require(!cid.isEmpty()&&!oldIds.contains(cid)&&ScopeEvidence::referenceRow(after,cid)==r,
                        "新增音频会改变已有片段");oldIds.insert(cid);}
                const auto oldAssets=original["assets"].toArray(),newAssets=after["assets"].toArray();
                for(auto v:oldAssets){const auto a=v.toObject();const auto i=indexOfId(newAssets,a["id"].toString());
                    require(i>=0&&newAssets[i]==a,"新增音频会改变已有素材");}
                QJsonObject placed;
                for(auto v:rows){const auto r=v.toObject();if(oldIds.contains(r["id"].toString()))continue;
                    require(placed.isEmpty()&&r["track"]=="audio"&&r["libraryAudioKind"]==kind&&
                        r["startMs"]==args["startMs"]&&r["inMs"].toInteger()==0,"新增音频位置待核对");
                    placed=r;
                }
                require(!placed.isEmpty(),"新增音频缺少实际片段");
            };
            auto shadow=original;Edit::apply(shadow,"placeLibraryAudio",args);verifyNewRow(shadow);
            const bool changed=edit(pid,"placeLibraryAudio",args,"AI",id,step);
            require(changed,"新增音频未保存");
            verifyNewRow(db.get("documents",pid));
            refreshAudioCache();
            emit libraryAudioChanged();
            const auto metadata = asset["audioLibrary"].toObject();
            auto j = db.get("jobs", id);
            if (!changed && kind == "music") j["reusedMusicStep"] = step;
            auto audio = j["libraryAudioDelivered"].toArray();
            audio.append(QJsonObject{{"title", metadata["title"]}, {"kind", kind},
                                     {"requiresCredit", metadata["requiresCredit"]}});
            j["libraryAudioDelivered"] = audio;
            updateJob(j);
            done();
        } catch (const std::exception &err) {
            failJob(id, QString::fromUtf8(err.what()));
        }
    };
    if (!audioId.isEmpty()) {
        const auto cached = audioCatalog->cachedEntry(audioId);
        if (cached["kind"] == kind) {
            audioCatalog->fetch(cached, commit);
            return;
        }
        if (query.isEmpty()) {
            commit({}, "指定的缓存音频不可用");
            return;
        }
    }
    QJsonArray cached;
    for (const auto &entry : audioCatalog->cached())
        if (entry.toObject()["kind"] == kind) cached.append(entry);
    const auto terms = AudioCatalog::searchTerms(kind, query);
    const auto matches = AudioCatalog::ranked(cached, terms, duration, true);
    if (!matches.isEmpty()) {
        audioCatalog->fetch(matches.first().toObject(), commit);
        return;
    }
    audioCatalog->search(kind, query, 1, [this, active, commit, terms, duration](QJsonArray rows, bool, const QString &error) {
        if (!active()) return;
        if (!error.isEmpty()) { commit({}, error); return; }
        const auto ranked = AudioCatalog::ranked(rows, terms, duration, false);
        if (ranked.isEmpty()) { commit({}, "在线库没有找到匹配音频，请换个场景或名称"); return; }
        audioCatalog->fetch(ranked.first().toObject(), [this, active, commit, ranked](const QJsonObject &asset, const QString &failure) {
            if (!active()) return;
            if (failure.isEmpty() || ranked.size() < 2) { commit(asset, failure); return; }
            audioCatalog->fetch(ranked.at(1).toObject(), commit);
        });
    });
}
