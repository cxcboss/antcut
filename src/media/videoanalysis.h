#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>

namespace VideoAnalysis {
struct Window { qint64 start, end; };
QList<Window> windows(const QJsonArray &ranges, qint64 duration);
QJsonArray observations(const QString &text, Window window);
QString instructions(qint64 duration, bool sound, const QString &quality);
QJsonObject responseBody(const QString &fileId, qint64 duration, bool sound, const QString &quality);
QString hostedAnswer(const QJsonObject &reply, const QString &fileId, qint64 duration);
bool attachMeasurements(QJsonObject &analysis, const QJsonObject &measured);

struct CodexReply {
    QString clip, sourceRef, answer, error;
    bool viewed = false, completed = false;
    QJsonObject usage;
    void read(const QJsonObject &event);
};

struct Result {
    QJsonObject analysis, usage;
    QString reason, error;
    bool fallback = false;
};

// This object lives on the Studio event loop. No work is dispatched from a
// blocking child, and every new upload/model request checks the live owner.
class Task final : public QObject {
public:
    using Current = std::function<bool()>;
    using Stage = std::function<void(const QString &)>;
    using Done = std::function<void(Result)>;
    Task(QObject *parent, QJsonObject request, QString helper, Current current, Stage stage,
         Done done, QNetworkAccessManager *transport = nullptr);
    ~Task() override;
    void start();
    void cancel();

private:
    QJsonObject request, connection, runtime;
    QString helper, route, fileId;
    Current current;
    Stage stage;
    Done done;
    QTemporaryDir temp;
    QList<Window> chunks;
    qsizetype index = 0;
    Result result;
    QJsonArray segments;
    CodexReply videoReply;
    QNetworkAccessManager *http;
    QPointer<QNetworkReply> pending;
    QPointer<QProcess> child;
    QTimer deadline;
    bool sound = false;
    bool live();
    void stopChild();
    void process(const QString &program, const QStringList &args, const QByteArray &input, int timeout,
                 std::function<void(QByteArray, int)> finished, bool isCodex = false);
    void findCodex();
    void codex();
    void prepare();
    void upload();
    void analyze();
    void watch(QNetworkReply *reply, std::function<void(QJsonObject)> success);
    void cleanup();
    void accept(const QString &answer);
    void charge(const QJsonObject &usage);
    void finish(QString reason = {}, QString message = {}, bool fallback = false);
};
}
