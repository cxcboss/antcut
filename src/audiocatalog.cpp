#include "audiocatalog.h"
#include "common.h"
#include "core/store.h"
#include "core/edits.h"
#include "media/mediaengine.h"
#include <QDir>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrlQuery>
#include <QtConcurrent>
#include <algorithm>
#include <memory>

namespace {
constexpr qint64 maxAudioBytes = 45 * 1024 * 1024;
const QRegularExpression catalogId(QStringLiteral("^[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}$"));
struct Scene {
    QString label, search;
    QStringList tags;
};
const QList<Scene> &scenes(const QString &kind) {
    static const QList<Scene> music{
        {"轻快", "upbeat instrumental", {"upbeat", "happy", "cheerful", "活泼", "欢快", "愉快", "欢乐", "快乐"}},
        {"舒缓", "calm instrumental", {"calm", "peaceful", "soft", "relaxing", "治愈", "安静", "温柔", "风景", "自然"}},
        {"紧张", "suspense instrumental", {"suspense", "tension", "dark", "thriller", "悬疑", "惊悚", "恐怖", "危机"}},
        {"电影感", "cinematic instrumental", {"cinematic", "filmscore", "epic", "史诗", "壮阔", "开场"}},
        {"温情", "sentimental piano", {"sentimental", "nostalgic", "romantic", "感人", "温暖", "回忆", "感动"}},
        {"动感", "energetic instrumental", {"energetic", "electronic", "sport", "action", "快节奏", "运动", "动作", "追逐"}},
        {"搞笑", "funny instrumental", {"funny", "comic", "quirky", "幽默", "喜剧", "反转", "笑点"}},
        {"钢琴", "piano instrumental", {"piano"}},
        {"吉他", "acoustic guitar", {"guitar"}}
    };
    static const QList<Scene> effects{
        {"转场", "whoosh", {"whoosh", "swoosh", "transition", "呼啸", "掠过", "划过"}},
        {"冲击", "impact hit", {"impact", "punch", "hit", "thud", "撞击", "碰撞", "砸", "击中", "爆点"}},
        {"提示", "notification chime", {"notification", "chime", "提示音", "提示"}},
        {"脚步", "footsteps", {"footstep", "footsteps", "走路", "跑步", "踏步"}},
        {"雨声", "rain", {"rain", "下雨", "雨滴"}},
        {"点按", "button click", {"click", "button", "点击", "按键"}},
        {"掌声", "applause", {"applause", "clapping", "鼓掌"}},
        {"环境", "ambience", {"ambient", "ambience", "atmosphere", "环境音"}},
        {"笑声", "laughter", {"laughter", "laugh", "爆笑"}},
        {"风声", "wind", {"wind", "刮风", "微风"}},
        {"爆炸", "explosion", {"explosion", "爆裂"}},
        {"门声", "door", {"door", "开门", "关门"}}
    };
    return kind == "music" ? music : effects;
}
bool includesTerm(const QString &text, const QString &word) {
    if (word.isEmpty()) return false;
    if (word.front().unicode() > 127) return text.contains(word, Qt::CaseInsensitive);
    const QRegularExpression term("(?<![a-z0-9])" + QRegularExpression::escape(word) + "(?![a-z0-9])",
                                  QRegularExpression::CaseInsensitiveOption);
    return term.match(text).hasMatch();
}
bool matches(const Scene &scene, const QString &text) {
    if (includesTerm(text, scene.label)) return true;
    for (const auto &tag : scene.tags)
        if (includesTerm(text, tag)) return true;
    return false;
}
QString metadata(const QJsonObject &row) {
    QString text = row["title"].toString() + " " + row["creator"].toString();
    for (auto key : {"tags", "scenes"})
        for (const auto &value : row[key].toArray()) text += " " + value.toString();
    return text;
}
bool sourceUrl(const QString &value, const QString &kind, bool media) {
    const QUrl url(value, QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.port(443) != 443 || !url.userInfo().isEmpty()) return false;
    if (kind == "music")
        return media ? url.host() == "prod-1.storage.jamendo.com" : url.host() == "www.jamendo.com";
    return media ? url.host() == "cdn.freesound.org" && url.path().startsWith("/previews/") &&
                   url.path().endsWith(".mp3", Qt::CaseInsensitive) : url.host() == "freesound.org";
}
QNetworkRequest request(const QUrl &url, int timeout) {
    QNetworkRequest result(url);
    result.setHeader(QNetworkRequest::UserAgentHeader, "AntCut audio library (+https://github.com/cxcboss/antcut)");
    result.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    result.setTransferTimeout(timeout);
    return result;
}
QString networkError(QNetworkReply *reply, const QString &operation) {
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 429)
        return QStringLiteral("在线音频库请求较多，请稍后再试");
    return operation + QStringLiteral("失败，请检查网络或稍后重试");
}
}

AudioCatalog::AudioCatalog(const QString &path, Store &database, QObject *parent)
    : QObject(parent), directory(QDir(path).filePath("audio-library")), store(database) {}

QJsonObject AudioCatalog::capabilities() {
    QJsonObject library{{"online", true}, {"musicSource", "Jamendo"}, {"effectSource", "Freesound"}};
    for (const auto &kind : {QStringLiteral("music"), QStringLiteral("effect")}) {
        QJsonArray queries;
        for (const auto &scene : scenes(kind))
            queries.append(QJsonObject{{"scene", scene.label}, {"query", scene.search}});
        library[kind] = queries;
    }
    return library;
}

QString AudioCatalog::searchTerms(const QString &kind, const QString &text) {
    const auto query = text.simplified().left(160);
    if (query.isEmpty()) return kind == "music" ? QStringLiteral("instrumental") : QStringLiteral("sound effect");
    if (kind == "music" && query.contains("vlog", Qt::CaseInsensitive) && query.contains("instrumental", Qt::CaseInsensitive)) {
        for (const auto &scene : scenes(kind)) if (matches(scene, query)) return scene.search;
        return "upbeat instrumental";
    }
    if (query == "背景音乐" || query == "音乐" || query == "配乐" || query == "纯音乐") return "instrumental";
    if (query == "音效" || query == "声音效果") return "sound effect";
    for (const auto &scene : scenes(kind)) {
        if (query == scene.label || (query.contains(QRegularExpression(QStringLiteral("[\\x{3400}-\\x{9fff}]"))) &&
                                      matches(scene, query))) return scene.search;
    }
    return query;
}

QJsonArray AudioCatalog::parseResults(const QJsonArray &results, const QString &kind) {
    QJsonArray rows;
    QSet<QString> seen;
    for (const auto &entry : results) {
        const auto source = entry.toObject();
        const auto id = source["id"].toString(), title = source["title"].toString().simplified().left(200);
        const auto url = source["url"].toString(), landing = source["foreign_landing_url"].toString();
        const auto license = source["license"].toString(), version = source["license_version"].toString();
        const auto creator = source["creator"].toString().simplified().left(160);
        const auto duration = source["duration"].toInteger();
        if (title.isEmpty() || seen.contains(id) || !catalogId.match(id).hasMatch() || duration <= 0 ||
            !sourceUrl(url, kind, true) || !sourceUrl(landing, kind, false) || source["mature"].toBool()) continue;
        if (kind == "music") {
            if (source["source"] != "jamendo" || source["category"] != "music" ||
                (license != "by" && license != "cc0")) continue;
        } else if (source["source"] != "freesound" || source["category"] == "music" || license != "cc0") {
            continue;
        }
        if (license == "by" && (creator.isEmpty() || !QStringList{"2.0", "2.5", "3.0", "4.0"}.contains(version)))
            continue;
        QJsonArray tags;
        for (const auto &tag : source["tags"].toArray()) {
            auto name = tag.toObject()["name"].toString().simplified().left(60);
            if (!name.isEmpty() && tags.size() < 24 && !tags.contains(name)) tags.append(name);
        }
        if (kind == "effect" && (tags.contains("music") || tags.contains("song"))) continue;
        for (const auto &genre : source["genres"].toArray()) {
            auto name = genre.toString().simplified().left(60);
            if (!name.isEmpty() && tags.size() < 32 && !tags.contains(name)) tags.append(name);
        }
        const auto licenseName = license == "by" ? "CC BY " + version : QStringLiteral("CC0 1.0");
        const auto licenseUrl = license == "by" ? "https://creativecommons.org/licenses/by/" + version + "/"
                                                : QStringLiteral("https://creativecommons.org/publicdomain/zero/1.0/");
        QJsonObject row{{"id", id}, {"title", title}, {"creator", creator}, {"kind", kind}, {"source", source["source"]},
                        {"url", url}, {"pageUrl", landing}, {"durationMs", duration}, {"tags", tags},
                        {"license", licenseName}, {"licenseUrl", licenseUrl}, {"requiresCredit", license == "by"}};
        QJsonArray contexts;
        const auto text = metadata(row);
        for (const auto &scene : scenes(kind))
            if (matches(scene, text)) contexts.append(scene.label);
        row["scenes"] = contexts;
        seen.insert(id);
        rows.append(row);
    }
    return rows;
}

QJsonArray AudioCatalog::ranked(QJsonArray rows, const QString &query, qint64 duration, bool requireMatch) {
    QList<QPair<int, QJsonValue>> candidates;
    const auto terms = query.toLower().split(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N}]+")), Qt::SkipEmptyParts);
    for (const auto &entry : rows) {
        const auto row = entry.toObject();
        const auto text = metadata(row);
        const auto kind = row["kind"].toString();
        int score = 0;
        for (const auto &term : terms)
            if (includesTerm(text, term)) score += term == "instrumental" || term == "sound" || term == "effect" ? 1 : 4;
        for (const auto &scene : scenes(kind))
            if (matches(scene, query) && matches(scene, text)) score += 6;
        if (row["title"].toString().compare(query, Qt::CaseInsensitive) == 0) score += 30;
        if (requireMatch && score < 4) continue;
        score *= 10;
        if (kind == "music" && duration > 0 && row["durationMs"].toInteger() >= duration) score += 18;
        if (kind == "effect" && row["durationMs"].toInteger() <= (duration > 0 ? duration : 5000)) score += 4;
        if (kind == "music") {
            const auto tags = row["tags"].toArray();
            if (tags.contains("instrumental")) score += 12;
            if (query.contains("instrumental") && (tags.contains("vocal") || tags.contains("vocals"))) score -= 12;
        }
        candidates.emplaceBack(score, entry);
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QJsonArray result;
    for (const auto &entry : candidates) result.append(entry.second);
    return result;
}

void AudioCatalog::search(const QString &kind, const QString &query, int page, SearchResult finished) {
    QUrl url("https://api.openverse.org/v1/audio/");
    QUrlQuery parameters;
    parameters.addQueryItem("q", searchTerms(kind, query));
    parameters.addQueryItem("source", kind == "music" ? "jamendo" : "freesound");
    parameters.addQueryItem("license", kind == "music" ? "by,cc0" : "cc0");
    if (kind == "music") parameters.addQueryItem("category", "music");
    parameters.addQueryItem("page_size", "20");
    parameters.addQueryItem("page", QString::number(page));
    url.setQuery(parameters);
    auto reply = network.get(request(url, 14000));
    QTimer::singleShot(22000, reply, [reply] { if (reply->isRunning()) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [reply, kind, page, finished = std::move(finished)] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError ||
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
            finished({}, false, networkError(reply, "在线搜索"));
            return;
        }
        const auto data = QJsonDocument::fromJson(reply->readAll()).object();
        if (!data["results"].isArray()) {
            finished({}, false, "在线音频库返回了无效结果");
            return;
        }
        finished(parseResults(data["results"].toArray(), kind), page < data["page_count"].toInt(), {});
    });
}

QString AudioCatalog::cachedPath(const QString &id) const {
    return QDir(directory).filePath(id + ".mp3");
}

QJsonObject AudioCatalog::cachedEntry(const QString &id) const {
    if (!catalogId.match(id).hasMatch()) return {};
    const auto file = QFileInfo(cachedPath(id));
    if (!file.isFile() || file.size() <= 0) return {};
    auto row = store.get("audioLibrary", id);
    if (row["cachedBytes"].toInteger() != file.size()) return {};
    return row;
}

QJsonArray AudioCatalog::cached() const {
    auto rows = store.list("audioLibrary");
    QJsonArray existing;
    for (const auto &entry : rows) {
        const auto row = entry.toObject();
        const auto id = row["id"].toString();
        if (!catalogId.match(id).hasMatch()) continue;
        const auto file = QFileInfo(cachedPath(id));
        if (file.isFile() && row["cachedBytes"].toInteger() == file.size() && file.size() > 0)
            existing.append(row);
    }
    return existing;
}

void AudioCatalog::complete(const QString &id, const QJsonObject &asset, const QString &error) {
    const auto callbacks = downloads.take(id);
    for (const auto &callback : callbacks) callback(asset, error);
}

void AudioCatalog::fetch(const QJsonObject &row, AudioResult finished) {
    const auto id = row["id"].toString(), kind = row["kind"].toString(), url = row["url"].toString();
    const auto assetFor = [this, id](QJsonObject metadata) -> QJsonObject {
        metadata.remove("url");
        metadata.remove("cachedBytes");
        return {{"name", metadata["title"]}, {"kind", "audio"}, {"path", cachedPath(id)},
                {"durationMs", metadata["durationMs"]}, {"hasAudio", true}, {"audioLibrary", metadata}};
    };
    const auto saved = cachedEntry(id);
    if (!saved.isEmpty()) {
        finished(assetFor(saved), {});
        return;
    }
    if (!catalogId.match(id).hasMatch() || !sourceUrl(url, kind, true) || !QDir().mkpath(directory)) {
        finished({}, "无法保存这条音频");
        return;
    }
    auto &callbacks = downloads[id];
    callbacks.append(std::move(finished));
    if (callbacks.size() > 1) return;
    auto temporary = std::make_shared<QTemporaryFile>(QDir(directory).filePath(".incoming-XXXXXX.mp3"));
    if (!temporary->open()) {
        complete(id, {}, "无法写入音频缓存");
        return;
    }
    auto reply = network.get(request(QUrl(url), 24000));
    QTimer::singleShot(95000, reply, [reply] { if (reply->isRunning()) reply->abort(); });
    auto tooLarge = std::make_shared<bool>(false);
    auto writeFailed = std::make_shared<bool>(false);
    const auto consume = [reply, temporary, tooLarge, writeFailed] {
        if (!reply->isOpen()) return;
        const auto data = reply->readAll();
        if (temporary->size() + data.size() > maxAudioBytes) {
            *tooLarge = true;
            reply->abort();
        } else if (temporary->write(data) != data.size()) {
            *writeFailed = true;
            reply->abort();
        }
    };
    connect(reply, &QIODevice::readyRead, this, consume);
    connect(reply, &QNetworkReply::downloadProgress, this, [reply, tooLarge](qint64, qint64 total) {
        if (total <= maxAudioBytes) return;
        *tooLarge = true;
        reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, temporary, row, id, assetFor, tooLarge, writeFailed, consume] {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError) consume();
        const bool flushed = temporary->flush();
        temporary->close();
        if (*tooLarge || *writeFailed || !flushed || reply->error() != QNetworkReply::NoError ||
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200 || temporary->size() <= 0) {
            complete(id, {}, *tooLarge ? QStringLiteral("这条音频超过 45 MB") :
                             *writeFailed || !flushed ? QStringLiteral("无法写入音频缓存") : networkError(reply, "下载音频"));
            return;
        }
        auto watcher = new QFutureWatcher<QJsonObject>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, temporary, row, id, assetFor] {
            watcher->deleteLater();
            try {
                const auto probe = watcher->result();
                require(probe["kind"] == "audio" && probe["durationMs"].toInteger() > 0, "这条音频无法解码");
                const auto target = cachedPath(id);
                if (QFileInfo::exists(target)) require(QFile::remove(target), "无法替换失效的音频缓存");
                require(temporary->rename(target), "无法保存音频缓存");
                temporary->setAutoRemove(false);
                auto savedRow = row;
                savedRow["durationMs"] = probe["durationMs"];
                savedRow["cachedAt"] = nowISO();
                savedRow["cachedBytes"] = QFileInfo(target).size();
                store.put("audioLibrary", id, savedRow);
                complete(id, assetFor(savedRow), {});
            } catch (const std::exception &error) {
                complete(id, {}, QString::fromUtf8(error.what()));
            }
        });
        watcher->setFuture(QtConcurrent::run([temporary] { return MediaEngine::probe(temporary->fileName()); }));
    });
}

QJsonArray AudioCatalog::localCommands(const QString &prompt, const QJsonObject &project, const QString &observations,
                                       qint64 playhead, const QString &selected) {
    QJsonArray commands;
    if (project["id"].toString().isEmpty()) return commands;
    const auto clips = project["clips"].toArray();
    const auto picture = Edit::videoTimelineRanges(project);
    const auto pictureEnd = picture.isEmpty() ? 0 : picture.last().second;
    auto selectedClip = QJsonObject{};
    for (const auto &entry : clips)
        if (const auto item = entry.toObject(); item["id"] == selected && !selected.isEmpty() && item["track"] == "video" && !item["disabled"].toBool())
            selectedClip = item;
    const auto mix = prompt.split(QRegularExpression(QStringLiteral("[，,；;。！!\\n]|然后|顺便|并且|再(?=加)|但是|但(?=要|加)")), Qt::SkipEmptyParts);
    static const QRegularExpression seconds(QStringLiteral(R"((\d+(?:\.\d+)?)\s*秒(?:处|时))"));
    static const QRegularExpression name(QStringLiteral(R"([《「“]([^》」”]{1,120})[》」”])"));
    for (const auto &kind : {QStringLiteral("music"), QStringLiteral("effect")}) {
        const auto noun = kind == "music" ? QStringLiteral("背景音乐|背景音|配乐|背景曲|音乐|BGM")
                                         : QStringLiteral("音效|声音素材|环境音|转场声|脚步声|撞击声|提示音|掌声|雨声|风声");
        const QRegularExpression intent("(?:" + noun + ")", QRegularExpression::CaseInsensitiveOption);
        const QRegularExpression negative("(?:不要|别加|去掉|移除|删除|不加|降[低小]|替换|调音量|静音).{0,9}(?:" + noun + ")",
                                          QRegularExpression::CaseInsensitiveOption);
        const QRegularExpression action(QStringLiteral("加|插入|选用|用一|配个|配上|配点|配一|铺|垫|补|来一|给.{0,8}配"));
        for (const auto &clause : mix) {
            if (!intent.match(clause).hasMatch() || negative.match(clause).hasMatch()) continue;
            if (!action.match(clause).hasMatch() && !clause.contains("配乐")) continue;
            if (clause.contains("音色") || clause.contains("混响") || clause.contains("回声") || clause.contains("声音效果")) continue;
            QString query = name.match(clause).captured(1);
            if (query.isEmpty()) {
                for (const auto &scene : scenes(kind))
                    if (matches(scene, clause)) { query = scene.label; break; }
            }
            if (query.isEmpty() && kind == "music") {
                for (const auto &scene : scenes(kind))
                    if (matches(scene, observations)) { query = scene.label; break; }
            }
            if (query.isEmpty()) query = kind == "music" ? QStringLiteral("舒缓") : QStringLiteral("转场");
            const auto time = seconds.match(clause);
            const bool selection = !selectedClip.isEmpty() && containsAny(clause, {"选中", "本段", "这段"});
            qint64 at = selection ? selectedClip["startMs"].toInteger() : kind == "music" ? 0 : playhead;
            if (time.hasMatch()) at = qRound64(qMin(86400.0, time.captured(1).toDouble()) * 1000);
            if (clause.contains("片尾") && pictureEnd > 0) at = qMax<qint64>(0, pictureEnd - (kind == "music" ? 5000 : 900));
            if (containsAny(clause, {"播放头", "光标"})) at = playhead;
            QJsonObject command{{"type", "addLibraryAudio"}, {"kind", kind}, {"query", query}, {"startMs", at}};
            if (selection) command["durationMs"] = selectedClip["durationMs"];
            commands.append(command);
            if (kind == "music") break;
        }
    }
    return commands;
}
