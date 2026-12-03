#pragma once
#include <QObject>
#include <memory>

class VoicePlayer final : public QObject {
    Q_OBJECT
  public:
    explicit VoicePlayer(QObject *parent);
    ~VoicePlayer() override;
    QString play(const QString &path);
    void stop();
  signals:
    void finished(const QString &error);
  private:
    struct State;
    std::unique_ptr<State> state;
};
