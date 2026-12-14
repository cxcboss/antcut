#pragma once
// Deterministic, loopback-only test double for the model transport.
// It never evaluates real media or contacts a remote provider.
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

class JourneyEndpoint {
  public:
    QTcpServer server;
    QHash<int, QPointer<QTcpSocket>> requests;
    QList<QJsonObject> plans;
    QList<QByteArray> rawPosts;
    bool captureRaw=false;
    explicit JourneyEndpoint(bool capture=false) : captureRaw(capture) {
        if (!server.listen(QHostAddress::LocalHost)) qFatal("offline journey endpoint unavailable");
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (auto socket = server.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                QObject::connect(socket, &QTcpSocket::readyRead, socket,
                  [this, socket, buffer = QByteArray(), consumed = false]() mutable {
                    buffer += socket->readAll();
                    if (consumed) return;
                    const auto end = buffer.indexOf("\r\n\r\n");
                    if (end < 0) return;
                    int length = 0;
                    const auto headers = buffer.left(end).split('\n');
                    for (const auto &line : headers)
                        if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toInt();
                    if (headers.first().startsWith("GET ")) {
                        consumed = true;
                        write(socket, {{"data", QJsonArray{QJsonObject{{"id","mimo-journey"}}}}});
                        return;
                    }
                    if (length <= 0 || buffer.size() < end+4+length) return;
                    consumed = true;
                    const auto raw = buffer.mid(end+4,length);
                    if(captureRaw){
                        // This endpoint serves only authored synthetic fixtures.
                        // Capture the actual body before any JSON extraction,
                        // and include review/verify as well as planning requests.
                        rawPosts.append(raw);
                        const auto directory=qEnvironmentVariable("ANTCUT_UI_SCOPED_CAPTURE_DIR");
                        if(!directory.isEmpty()){
                            if(!QDir().mkpath(directory))qFatal("Cannot retain synthetic UI wire directory");
                            QFile f(QDir(directory).filePath(QString("actual-ui-post-%1.json").arg(rawPosts.size())));
                            if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly)||f.write(raw)!=raw.size())
                                qFatal("Cannot retain actual synthetic UI wire");
                        }
                    }
                    const auto payload = QJsonDocument::fromJson(raw).object();
                    const auto content = payload["messages"].toArray().last().toObject()["content"];
                    auto plan = QJsonDocument::fromJson(content.toString().toUtf8()).object();
                    if (plan.isEmpty()) for (auto part : content.toArray())
                        if (part.toObject()["type"]=="text") plan=QJsonDocument::fromJson(part.toObject()["text"].toString().toUtf8()).object();
                    const auto mode=plan["executionMode"].toString("plan");
                    if (mode=="verify") {
                        plans.append(plan);
                        answerObject(socket,{{"completionCheck",QJsonObject{{"status","passed"},{"summary","测试脚本核对"}}}});
                        return;
                    }
                    if (plan["technicalReview"].isObject() && plan["timeline"].isObject()) {
                        answerObject(socket,{{"approved",true},{"summary","测试脚本"},{"fix",""}});
                        return;
                    }
                    plans.append(plan);
                    requests.insert(plans.size(),socket);
                  });
            }
        });
    }
    static void write(QTcpSocket *s, const QJsonObject &data) {
        const auto bytes=QJsonDocument(data).toJson(QJsonDocument::Compact);
        s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "+
            QByteArray::number(bytes.size())+"\r\n\r\n"+bytes);
        s->disconnectFromHost();
    }
    static void answerObject(QTcpSocket *s, QJsonObject payload) {
        write(s,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content",QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact))}}}}}},
                 {"usage",QJsonObject{{"prompt_tokens",10},{"completion_tokens",5}}}});
    }
    bool reply(int ticket, QJsonArray commands, bool fail) {
        const auto s=requests.take(ticket);
        if(!s || s->state()!=QAbstractSocket::ConnectedState) return false;
        if(fail) {
            s->write("HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
            s->disconnectFromHost();
        } else answerObject(s,{{"reply","本轮测试方案"},{"commands",commands}});
        return true;
    }
};
