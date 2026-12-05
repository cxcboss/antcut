#include "common.h"
#include "core/edits.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"
#include "media/motiongraphics.h"
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <stdexcept>

namespace {
void check(bool passed, const QString &message) {
    if (!passed) throw std::runtime_error(message.toUtf8().constData());
}

QByteArray ffmpeg(const QStringList &arguments) {
    QProcess process;
    process.start(AudioTiming::executable("ffmpeg"), arguments);
    check(process.waitForStarted() && process.waitForFinished(45000) &&
        process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
        "FFmpeg: " + QString::fromUtf8(process.readAllStandardError()));
    return process.readAllStandardOutput();
}

bool redAtCorner(const QImage &frame) {
    if (frame.isNull()) return false;
    const auto pixel = frame.pixel(16,16);
    return qRed(pixel)>165 && qGreen(pixel)<65 && qBlue(pixel)<65;
}

bool hasGraphic(const QImage &frame) {
    if (frame.isNull()) return false;
    const auto pixel = frame.pixel(frame.width()/2, frame.height()*7/10);
    return qRed(pixel)<140 && qBlue(pixel)>35;
}
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    if (qEnvironmentVariableIsEmpty("ANT_MOTION_RUNTIME")) return 77;
    try {
        QTemporaryDir work;
        check(work.isValid(), "无法建立测试目录");
        auto fixture = [&](const QString &color) {
            const auto path = work.filePath(color + " 测试.mp4");
            ffmpeg({"-nostdin","-v","error","-f","lavfi","-i",
                "color="+color+":s=640x360:r=30:d=3","-c:v","mpeg4",path});
            return MediaEngine::probe(path);
        };
        auto doc = Edit::newDocument("动效往返");
        Edit::apply(doc,"importAssets",{{"assets",QJsonArray{fixture("red"),fixture("blue")}}});
        const auto original = doc["clips"].toArray();
        const auto next = original.at(1).toObject().value("id").toString();
        Edit::apply(doc,"setTransition",{{"atMs",3000},{"durationMs",300},{"transitionId","dissolve"}});
        const auto preMotion = doc;
        auto cancel = std::make_shared<std::atomic_bool>(false);
        QJsonObject design{{"kind","bars"},{"title","三条路线 · 用时对比"},{"subtitle","完整往返"},{"theme","technical"},
            {"items",QJsonArray{QJsonObject{{"label","北坡"},{"value",24}},QJsonObject{{"label","松林"},{"value",38}}}}};
        QJsonObject command{{"atMs",400},{"durationMs",2100},{"motion",design}};
        auto overlay = MotionGraphics::render(doc,MotionGraphics::plan(doc,command),work.path(),cancel);
        check(overlay["alpha"].toBool() && QFileInfo::exists(overlay["path"].toString()), "叠层动效未生成");
        Edit::apply(doc,"placeMotionClip",{{"command",command},{"asset",overlay}});
        const auto overlayId = doc["clips"].toArray().last().toObject().value("id").toString();
        check(!doc["clips"].toArray().last().toObject()["videoLane"].toString().isEmpty(), "叠层必须单独占轨");
        QJsonObject insert{{"atMs",3000},{"durationMs",1500},{"motion",QJsonObject{
            {"mode","insert"},{"kind","chapter"},{"title","第二站 · 雪线以上"},{"theme","documentary"}}}};
        const auto chapter = MotionGraphics::render(doc,MotionGraphics::plan(doc,insert),work.path(),cancel);
        Edit::apply(doc,"placeMotionClip",{{"command",insert},{"asset",chapter}});
        const auto after = doc["clips"].toArray();
        const auto shifted = after.at(indexOfId(after,next)).toObject();
        check(shifted["startMs"]==4500 && !shifted.contains("transition") && Edit::videoGaps(doc).isEmpty(),
            "主轨章节没有正确顺移原片");
        check(Edit::videoTimelineRanges(doc).last().second==7500,"章节必须计入成片时长");

        Edit::apply(doc,"setTransform",{{"clipId",overlayId},{"scaleX",1.04}});
        const auto beforeRevision = doc;
        QJsonObject revision{{"clipId",overlayId},{"motion",QJsonObject{{"title","更新后的路线"}}}};
        const auto revised = MotionGraphics::render(doc,MotionGraphics::plan(doc,revision),work.path(),cancel);
        Edit::apply(doc,"placeMotionClip",{{"command",revision},{"asset",revised}});
        const auto revisedClips = doc["clips"].toArray();
        const auto revisedClip = revisedClips.at(indexOfId(revisedClips,overlayId)).toObject();
        const auto oldClips = beforeRevision["clips"].toArray();
        auto oldClip = oldClips.at(indexOfId(oldClips,overlayId)).toObject();
        oldClip["assetId"] = revisedClip["assetId"];
        check(oldClip==revisedClip && revised["path"]!=overlay["path"], "继续编辑时动效覆盖了手调属性");
        const auto undo = Edit::diff(preMotion,doc);
        auto restored = doc;
        check(Edit::replay(restored,undo,true)==0 && restored==preMotion,"撤销未还原章节前的时间线");

        const auto frames = MediaEngine::reviewFrames(doc,{100,1200,3600,5100});
        check(frames.size()==4 && redAtCorner(frames.at(0)) && redAtCorner(frames.at(1)) &&
            hasGraphic(frames.at(1)) && !frames.at(2).isNull() && !redAtCorner(frames.at(2)) &&
            !frames.at(3).isNull() && qBlue(frames.at(3).pixel(16,16))>160,
            "审片抽帧中叠层未透出原片或章节不在正确位置");
        MediaEngine media;
        QString error;
        bool finished = false;
        QObject::connect(&media,&MediaEngine::exportFinished,&media,[&](const QString &,const QString &reason) {
            error=reason;
            finished=true;
        });
        const auto output = work.filePath("动效成片.mp4");
        media.exportProject(doc,output);
        QElapsedTimer clock;
        clock.start();
        while (!finished && clock.elapsed()<55000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents,20);
            QThread::msleep(8);
        }
        check(finished && error.isEmpty(),"透明叠层成片导出失败 " + error);
        const auto exported = QImage::fromData(ffmpeg({"-nostdin","-v","error","-ss","1.2","-i",output,
            "-frames:v","1","-c:v","png","-f","image2pipe","pipe:1"}));
        check(redAtCorner(exported) && hasGraphic(exported),"成片没有保留透明区域及图表");
        qInfo("Animated chart, standalone chapter, ripple, manual revision, undo, review frames and final export passed.");
    } catch (const std::exception &error) {
        qCritical("%s",error.what());
        return 1;
    }
}
