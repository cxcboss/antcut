#include "media/mediaengine.h"
#include "studio.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <stdexcept>

namespace {
void check(bool pass, const QString &message) {
  if (!pass)
    throw std::runtime_error(message.toStdString());
}
QByteArray run(const QString &program, const QStringList &args) {
  const auto executable = QStandardPaths::findExecutable(program);
  check(!executable.isEmpty(), "找不到 " + program);
  QProcess process;
  process.start(executable, args);
  check(process.waitForStarted(), process.errorString());
  check(process.waitForFinished(90000), program + " 超时");
  check(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
        program + " 失败：" +
            QString::fromUtf8(process.readAllStandardError()));
  return process.readAllStandardOutput();
}
QByteArray digest(const QString &path) {
  QFile file(path);
  check(file.open(QIODevice::ReadOnly), "无法校验 " + path);
  QCryptographicHash hash(QCryptographicHash::Sha256);
  check(hash.addData(&file), "读取原片失败");
  return hash.result();
}
QVariantList matching(const QVariantList &items, const QString &key,
                      const QVariant &value) {
  QVariantList matches;
  for (const auto &item : items)
    if (item.toMap().value(key) == value)
      matches << item;
  return matches;
}
QVariantList clips(const Studio &studio, const QString &track) {
  return matching(studio.project().value("clips").toList(), "track", track);
}
QVariantMap message(const Studio &studio, const QString &text) {
  const auto items = matching(studio.messages(), "text", text);
  return items.isEmpty() ? QVariantMap{} : items.last().toMap();
}
QVariantMap jobFor(const Studio &studio, const QString &prompt) {
  for (const auto &item : matching(studio.jobs(), "prompt", prompt))
    if (!item.toMap().value("manager").toBool()) return item.toMap();
  return {};
}
void waitFor(Studio &studio, const QString &label,
             const std::function<bool()> &ready, int timeout = 120000) {
  QElapsedTimer elapsed;
  elapsed.start();
  while (!ready()) {
    check(studio.error().isEmpty(), label + "：" + studio.error());
    for (const auto &item : studio.jobs()) {
      const auto job = item.toMap();
      check(job.value("status") != "failed",
            label + "：" + job.value("error").toString());
    }
    check(elapsed.elapsed() < timeout,
          "等待超时：" + label + " / " + studio.status() + " / " +
              QString::fromUtf8(QJsonDocument::fromVariant(studio.jobs())
                                    .toJson(QJsonDocument::Compact))
                  .left(1600));
    QEventLoop events;
    QTimer::singleShot(12, &events, &QEventLoop::quit);
    events.exec();
  }
  check(studio.error().isEmpty(), label + "：" + studio.error());
}
QStringList makeInputs(const QString &directory, const QString &original) {
  const QStringList colors{"0x3e5472", "0xb39460", "0x627e68", "0x845876",
                           "0x4f7f87"};
  QStringList result;
  for (int i = 0; i < 5; ++i) {
    const auto path =
        QDir(directory).filePath(QString("片段 %1.mp4").arg(i + 1));
    QStringList args{"-nostdin", "-loglevel", "error", "-n"};
    if (original.isEmpty())
      args << "-f" << "lavfi" << "-i"
           << "color=c=" + colors[i] + ":s=384x216:r=24";
    else
      args << "-stream_loop" << "-1" << "-i" << original;
    // A silent source makes decoded audio energy in the final export
    // independent evidence of narration.
    args << "-map" << "0:v:0" << "-an" << "-t" << "4" << "-vf"
         << QString("scale=384:216:force_original_aspect_ratio=decrease,pad="
                    "384:216:(ow-iw)/2:(oh-ih)/"
                    "2,fps=24,drawbox=x=%1:y=55:w=84:h=80:color=white:t=fill")
                .arg(24 + i * 42)
         << "-c:v" << "libx264" << "-preset" << "veryfast" << "-pix_fmt"
         << "yuv420p" << path;
    run("ffmpeg", args);
    result << path;
  }
  return result;
}
void verifyOutput(const QString &path, const QString &output) {
  check(QFileInfo(path).canonicalPath() ==
            QFileInfo(output).canonicalFilePath(),
        "导出位置错误：" + path);
  const auto raw = run(
      "ffprobe", {"-v", "error", "-show_entries",
                  "stream=codec_type,codec_name,width,height:format=duration",
                  "-of", "json", path});
  const auto info = QJsonDocument::fromJson(raw).object();
  bool video = false, audio = false;
  for (const auto &entry : info["streams"].toArray()) {
    const auto stream = entry.toObject();
    if (stream["codec_type"] == "video")
      video = stream["width"].toInt() == 384 && stream["height"].toInt() == 216;
    if (stream["codec_type"] == "audio")
      audio = true;
  }
  const double seconds =
      info["format"].toObject()["duration"].toString().toDouble();
  check(video && audio && std::abs(seconds - 4.0) < .25,
        "导出音视频流或时长异常：" + QString::fromUtf8(raw));
  const auto pcm = run("ffmpeg", {"-nostdin", "-loglevel", "error", "-i", path,
                                  "-map", "0:a:0", "-ac", "1", "-ar", "8000",
                                  "-f", "s16le", "pipe:1"});
  double sum = 0;
  int peak = 0;
  for (qsizetype i = 0; i + 1 < pcm.size(); i += 2) {
    const int sample = qFromLittleEndian<qint16>(pcm.constData() + i);
    peak = qMax(peak, std::abs(sample));
    sum += double(sample) * sample;
  }
  const double rms = std::sqrt(sum / qMax<qsizetype>(1, pcm.size() / 2));
  check(rms > 10 && peak > 100, "导出旁白没有可解码音量：" + path);
  qInfo().noquote() << "成片通过" << QFileInfo(path).fileName() << seconds
                    << "秒；PCM RMS" << qRound(rms);
}
} // namespace

int main(int argc, char **argv) {
  QGuiApplication application(argc, argv);
  application.setQuitOnLastWindowClosed(false);
  try {
    const auto args = application.arguments();
    const QString batchPrompt = "整个文件夹五条视频每条分别剪辑，添加字幕和旁白"
                                "，旁白说「画面测试」，每条单独导出。";
    if (args.size() == 3 && args[1] == "--interrupt-batch") {
      const QDir base(args[2]);
      check(base.dirName().startsWith("studio-flow-") &&
                base.exists("inputs") && base.exists("library/library.sqlite3"),
            "仅可使用独立的验收草稿目录");
      MediaEngine media;
      Studio studio(base.filePath("library"), &media);
      studio.resumeAfterOpen();
      studio.goHome();
      studio.attachUrls({QUrl::fromLocalFile(base.filePath("inputs"))});
      check(studio.attachments().size() == 1 &&
                studio.attachments().first().toMap().value("kind") ==
                    "directory",
            "目录附件类型错误");
      studio.send(batchPrompt);
      waitFor(studio, "建立五条批量任务", [&] {
        const auto batch = jobFor(studio, batchPrompt).value("batchId");
        return !batch.toString().isEmpty() && matching(studio.jobs(), "batchId", batch).size() == 5;
      });
      const auto firstJob = jobFor(studio, batchPrompt);
      const auto batch = firstJob.value("batchId").toString();
      check(!batch.isEmpty(), "五个任务缺少批次关联");
      studio.pauseBatch(batch);
      check(matching(matching(studio.jobs(), "batchId", batch), "status",
                     "paused")
                    .size() == 5,
            "按批暂停没有覆盖五个任务");
      studio.resumeBatch(batch);
      waitFor(
          studio, "前两项完成且后续项正在配音",
          [&] {
            const auto group = matching(studio.jobs(), "batchId", batch);
            if (matching(group, "status", "completed").size() < 2)
              return false;
            for (const auto &item : group) {
              const auto j = item.toMap();
              if (j["status"] == "running" &&
                  j["phase"].toString().startsWith("生成旁白"))
                return true;
            }
            return false;
          },
          240000);
      qInfo() << "前两项已导出，后续项正在真实配音；模拟进程突然退出";
      std::_Exit(86);
    }
    const QString original = args.size() > 1 && args[1] != "-"
                                 ? QFileInfo(args[1]).canonicalFilePath()
                                 : QString();
    if (args.size() > 1 && args[1] != "-")
      check(QFileInfo(original).isFile(), "输入原片不存在");
    const QString parent = args.size() > 2
                               ? QFileInfo(args[2]).absoluteFilePath()
                               : QDir::tempPath();
    check(QDir().mkpath(parent), "无法创建验收目录");
    QTemporaryDir area(QDir(parent).filePath("studio-flow-XXXXXX"));
    check(area.isValid(), "无法创建独立验收目录");
    area.setAutoRemove(false);
    const QDir base(area.path());
    qInfo().noquote() << "验收目录" << area.path();
    for (const auto name : {"inputs", "library", "exports"})
      check(base.mkdir(name), "验收目录已存在");
    const auto sourceHash =
        original.isEmpty() ? QByteArray{} : digest(original);
    const auto inputs = makeInputs(base.filePath("inputs"), original);
    QMap<QString, QByteArray> hashes;
    for (const auto &path : inputs)
      hashes.insert(path, digest(path));
    const auto library = base.filePath("library"),
               output = base.filePath("exports");
    QString projectId;
    QVariantList manualClips;
    {
      MediaEngine media;
      Studio studio(library, &media);
      studio.resumeAfterOpen();
      check(studio.project().isEmpty(), "重启后应显示项目管理");
      check(studio.projects().isEmpty(), "新库已有示例项目");
      studio.saveStyle({{"id", "plain"}, {"voicePreset", "system"}});
      studio.newProject("手动草稿");
      projectId = studio.project().value("id").toString();
      check(!projectId.isEmpty(), "创建草稿失败");
      studio.importUrls({QUrl::fromLocalFile(inputs.first())});
      waitFor(studio, "导入",
              [&] { return clips(studio, "video").size() == 1; });
      const auto first = clips(studio, "video").first().toMap();
      studio.perform("split", {{"clipId", first["id"]}, {"atMs", 2000}});
      manualClips = studio.project().value("clips").toList();
      check(clips(studio, "video").size() == 2 && media.durationMs() == 4000,
            "播放头分割产生了错误时长");
      studio.undo();
      check(clips(studio, "video").size() == 1, "撤销分割失败");
      studio.redo();
      check(studio.project().value("clips").toList() == manualClips,
            "重做分割失败");
      const auto secondClip =
          clips(studio, "video").last().toMap().value("id").toString();
      studio.setSelectedClipId(secondClip);
      const QString lookInstruction = "把选段变黑白";
      studio.send(lookInstruction);
      waitFor(studio, "按发送时选区调整滤镜", [&] {
        return jobFor(studio, lookInstruction).value("status") == "completed";
      });
      const auto graded = clips(studio, "video");
      check(graded.first().toMap().value("look").toMap().value("preset") !=
                    "mono" &&
                graded.last().toMap().value("look").toMap().value("preset") ==
                    "mono",
            "助手将滤镜应用到了错误的片段");
      studio.undoRound();
      check(studio.project().value("clips").toList() == manualClips,
            "滤镜的按轮撤销未还原原片");
      studio.setSelectedClipId({});
      const QString instruction = "开头旁白说「开始测试」，后半段旁白说「继续送件」，并添加对应字幕。";
      studio.send(instruction);
      waitFor(studio, "可追加引导的真实操作计划", [&] {
        const auto active = jobFor(studio, instruction);
        return active.value("phase") == "准备执行" &&
               active.value("status") == "running";
      });
      const QString quick = "语速快一点", ending = "结尾语速慢一点";
      for (const auto &text : {quick, ending}) {
        studio.send(text);
        const auto msg = message(studio, text);
        check(msg.value("status") == "queued", "连续引导未排队：" + text);
        studio.steer(msg.value("id").toString());
      }
      waitFor(studio, "两条引导按顺序确认", [&] {
        return message(studio, quick).value("status") == "received" &&
               message(studio, ending).value("status") == "received";
      });
      Store audit(library);
      const auto commands = audit
                                .get("jobs", jobFor(studio, instruction)
                                                 .value("id")
                                                 .toString())["commands"]
                                .toArray()
                                .toVariantList();
      check(commands.size() >= 2, "引导后的计划没有两个配音操作");
      check(commands.first().toMap().value("rateWPM").toInt() == 235 &&
                commands.last().toMap().value("rateWPM").toInt() == 145,
            "连续引导没有分别应用整体和末句语速");
      waitFor(studio, "第一句真实旁白",
              [&] { return !clips(studio, "voice").isEmpty(); });
      const QString guidance = "最后一句改成「结束测试」";
      studio.send(guidance);
      auto queued = message(studio, guidance);
      check(queued.value("status") == "queued", "任务期间的消息未进入队列");
      studio.steer(queued.value("id").toString());
      waitFor(studio, "引导确认及本轮完成", [&] {
        return message(studio, guidance).value("status") == "received" &&
               jobFor(studio, instruction).value("status") == "completed";
      });
      check(clips(studio, "voice").size() == 2 &&
                clips(studio, "subtitle").size() == 2,
            "实际旁白和字幕数量不符");
      check(!matching(clips(studio, "subtitle"), "text", "结束测试").isEmpty(),
            "引导没有实际修改最后一句");
      for (const auto &c : clips(studio, "voice")) {
        auto rows = matching(studio.assets(), "id", c.toMap().value("assetId"));
        check(rows.size() == 1 &&
                  QFileInfo(rows.first().toMap().value("path").toString())
                          .size() > 44,
              "配音没有音频文件");
      }
      studio.perform("rename", {{"name", "我手动命名的项目"}});
      studio.undoRound();
      check(studio.project().value("name") == "我手动命名的项目" &&
                studio.project().value("clips").toList() == manualClips,
            "按轮撤销影响了手动编辑");
      const QString stopped = "为这段视频重新生成旁白和字幕";
      studio.send(stopped);
      waitFor(studio, "可停止的活动任务", [&] {
        return jobFor(studio, stopped).value("status") == "running";
      });
      const QString pendingGuide = "只调整最后一段";
      studio.send(pendingGuide);
      studio.steer(message(studio, pendingGuide).value("id").toString());
      studio.stopTask();
      check(message(studio, pendingGuide).value("status") == "stopped", "暂停后追加要求仍显示正在引导");
      check(!studio.busy() &&
                jobFor(studio, stopped).value("status") == "paused",
            "停止没有解除项目编辑锁");
      studio.perform("rename", {{"name", "停止后可手动编辑"}});
      studio.setDraft("重启后保留的未发消息");
      studio.setOutputDirectory(output);
      check(studio.error().isEmpty(), studio.error());
      qInfo() << "导入、分割、撤销重做、本机旁白与字幕、定向引导、按轮撤销和停"
                 "止通过";
    }
    {
      MediaEngine media;
      Studio studio(library, &media);
      studio.resumeAfterOpen();
      check(studio.project().isEmpty(), "重启后应显示项目管理");
      studio.openProject(projectId);
      check(studio.project().value("id") == projectId &&
                studio.project().value("name") == "停止后可手动编辑",
            "重启后没有恢复草稿");
      check(studio.project().value("clips").toList() == manualClips &&
                studio.draft() == "重启后保留的未发消息",
            "时间线或输入草稿未持久保存");
      check(studio.outputDirectory() == output && !studio.history().isEmpty(),
            "历史或导出目录没有恢复");
      studio.resumeQueue();
      studio.goHome();
    }
    QProcess interrupted;
    interrupted.setProcessChannelMode(QProcess::MergedChannels);
    interrupted.start(QCoreApplication::applicationFilePath(),
                      {"--interrupt-batch", area.path()});
    check(interrupted.waitForStarted(), "启动批次验收子进程失败");
    check(interrupted.waitForFinished(300000), "中断场景未到达");
    const auto trace = QString::fromUtf8(interrupted.readAll());
    check(interrupted.exitStatus() == QProcess::NormalExit &&
              interrupted.exitCode() == 86,
          "批次子进程未在导出中途退出：" + trace);
    qInfo().noquote() << trace.trimmed();
    {
      MediaEngine media;
      Studio studio(library, &media);
      const auto batch =
          jobFor(studio, batchPrompt).value("batchId").toString();
      const auto finished = matching(matching(studio.jobs(), "batchId", batch),
                                     "status", "completed");
      check(finished.size() >= 2 && finished.size() < 5,
            "恢复前批次没有两个已完成项和未处理项");
      QMap<QString, QPair<QByteArray, QDateTime>> preserved;
      for (const auto &item : finished) {
        auto path = item.toMap().value("outputPath").toString();
        preserved[path] = {digest(path), QFileInfo(path).lastModified()};
      }
      studio.resumeAfterOpen();
      check(matching(matching(studio.jobs(), "batchId", batch),"status","paused").size()==5-finished.size(),
            "重启后未完成的批次应等待用户继续");
      studio.resumeBatch(batch);
      waitFor(
          studio, "五条成片导出",
          [&] {
            return matching(matching(studio.jobs(), "batchId", batch), "status",
                            "completed")
                       .size() == 5;
          },
          360000);
      QSet<QString> paths, projects, sources;
      for (const auto &entry : matching(studio.jobs(), "batchId", batch)) {
        const auto job = entry.toMap();
        const auto path = job.value("outputPath").toString(),
                   id = job.value("projectId").toString();
        paths.insert(path);
        projects.insert(id);
        sources.insert(job.value("sourcePath").toString());
        studio.openProject(id);
        check(!clips(studio, "subtitle").isEmpty() &&
                  !clips(studio, "voice").isEmpty(),
              "批量草稿缺少字幕或配音：" + id);
        verifyOutput(path, output);
      }
      check(paths.size() == 5 && projects.size() == 5 && sources.size() == 5,
            "批量任务错误地复用了草稿、源文件或成片");
      for (auto i = preserved.cbegin(); i != preserved.cend(); ++i)
        check(digest(i.key()) == i->first &&
                  QFileInfo(i.key()).lastModified() == i->second,
              "重启后重复导出了已完成项目：" + i.key());
      check(QDir(output).entryList({"*.mp4"}, QDir::Files).size() == 5,
            "重启后产生了重复成片");
      check(matching(studio.exportTasks(), "status", "completed").size() == 5,
            "导出列表未显示五个已完成的批量成片");
      studio.openProject(projectId);
    }
    for (auto i = hashes.cbegin(); i != hashes.cend(); ++i)
      check(digest(i.key()) == i.value(), "源片被修改：" + i.key());
    if (!original.isEmpty())
      check(digest(original) == sourceHash, "传入的原片被修改");
    qInfo().noquote() << "验收通过；五条原片 SHA-256 相同；草稿库" << library
                      << "；单项目 ID" << projectId;
    if (args.size() <= 2)
      area.setAutoRemove(true);
    return 0;
  } catch (const std::exception &error) {
    qCritical().noquote() << error.what();
    return 1;
  }
}
