#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>

class SampleEndpoint {
public:
    QTcpServer server;
    QList<QJsonObject> captionRequests, studyRequests;

    bool reject = false, singleImageOnly = false;
    QJsonObject narrative;
    bool plannedNarrative = false, reviewedNarrative = false;
    QStringList videoCaptions;
    double outlineRatio = .012;
    QJsonArray nameSuggestions{"轻快手作","俯拍巧作","桌面趣剪"};
    QJsonArray nameContext;
    QString example = QStringLiteral("小纸船出发");
    SampleEndpoint() {
        if (!server.listen(QHostAddress::LocalHost)) qFatal("Could not start reference model fixture");
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, &server, [this, socket, bytes = QByteArray()]() mutable {
                bytes += socket->readAll();
                const auto end = bytes.indexOf("\r\n\r\n");
                if (end < 0) return;
                int length = 0;
                for (const auto &line : bytes.left(end).split('\n'))
                    if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toInt();
                if (bytes.size() < end + 4 + length || length <= 0) return;
                const auto payload = QJsonDocument::fromJson(bytes.mid(end + 4, length)).object();
                const auto message = payload["messages"].toArray().last().toObject().value("content");
                const auto parts = message.toArray();
                const auto input = parts.isEmpty() ? message.toString() : parts.first().toObject()["text"].toString();
                const bool studying = input.contains("referenceText");
                (studying ? studyRequests : captionRequests).append(payload);
                if (reject) {
                    socket->write("HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
                    socket->disconnectFromHost();
                    return;
                }
                const QStringList lines{"小纸船出发", "沿着水面漂", "最后靠岸"};
                QJsonArray captions;
                const auto frames=QJsonDocument::fromJson(input.toUtf8()).object()["frames"].toArray();
                for (int i = 0; i < (videoCaptions.isEmpty() ? 3 : frames.size()); ++i) {
                    const auto line=videoCaptions.isEmpty()?lines.at(i):
                        videoCaptions.value(frames.at(i).toObject()["atMs"].toInt()/2000);
                    captions.append(QJsonObject{
                        {"frame", i}, {"text", line}, {"lineCount", 1}, {"role", "dialogue"}, {"direction", "horizontal"},
                        {"box", QJsonObject{{"left", .47}, {"right", .85}, {"top", .73}, {"bottom", .81}}},
                        {"color", "#ffe063"}, {"outlineColor", "#783566"}, {"outlineEnabled", true},
                        {"outlineWidthRatio", outlineRatio}});
                }
                QJsonObject answer = studying ? QJsonObject{{"summary", "固定构图的手工演示"},
                    {"captions", captions}, {"writingRules", QJsonArray{"先说操作再展示结果"}}, {"writingExample", example}, {"rateWPM", 175},
                    {"editingRules", QJsonArray{"保持展示画面的可读性"}},
                    {"examples", QJsonArray{QJsonObject{{"frame", 0}, {"scene", "固定下方文字"}, {"reason", "文字避开画面主体"}}}}}
                    : QJsonObject{{"captions", captions}};
                if (studying && !narrative.isEmpty()) answer["narrative"]=narrative;
                const auto task=QJsonDocument::fromJson(input.toUtf8()).object();
                if (!studying && task.contains("sources") && task.contains("allowVoice")) {
                    plannedNarrative = !narrative.isEmpty() && task["narrative"].toObject()==narrative;
                    answer={{"shots",QJsonArray{
                        QJsonObject{{"source",1},{"inMs",0},{"durationMs",4000},{"voice","我来剪纸。"}},
                        QJsonObject{{"source",1},{"inMs",4000},{"durationMs",4000},{"beat",true},{"voice","叶子哥来了。"}}}}};
                } else if (!studying && task.contains("events") && task.contains("draft")) {
                    reviewedNarrative = !narrative.isEmpty() && task["reference"].toObject()["narrative"].toObject()==narrative;
                    const auto events=task["events"].toArray();
                    int change=-1;
                    for (const auto &v:events) if (v.toObject()["atMs"].toInteger()==4000) change=v.toObject()["frame"].toInt();
                    answer={{"cues",QJsonArray{QJsonObject{{"frame",0},{"text","我先来。"}},
                        QJsonObject{{"frame",change},{"text","叶子哥接手。"}}}}};
                } else if (!studying && parts.size()>1 && !task.contains("referenceText")) {
                    QJsonArray descriptions,segments;
                    for (int i=1;i<parts.size();++i) {
                        descriptions.append("手工演示，画面有纸张和叶子相关的操作提示。");
                        segments.append(QJsonObject{{"description",descriptions.last()}});
                        if(singleImageOnly)break;
                    }
                    answer={{"descriptions",descriptions},{"segments",segments},{"captions",captions}};
                }
                const auto catalog=QJsonDocument::fromJson(input.toUtf8()).object().value("existingStyleNames");
                if(studying && catalog.isArray()){
                    nameContext=catalog.toArray();
                    answer["styleNameCandidates"]=nameSuggestions;
                }
                const auto content = QString::fromUtf8(QJsonDocument(answer).toJson(QJsonDocument::Compact));
                const auto response = QJsonDocument(QJsonObject{
                    {"choices", QJsonArray{QJsonObject{{"message", QJsonObject{{"content", content}}}}}},
                    {"usage", QJsonObject{{"prompt_tokens", 29}, {"completion_tokens", 10}}}})
                                          .toJson(QJsonDocument::Compact);
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: " +
                              QByteArray::number(response.size()) + "\r\n\r\n" + response);
                socket->disconnectFromHost();
            });
        });
    }
};
