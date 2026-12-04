#include "motion.h"
#include "titlebar.h"
#include "voiceplayer.h"
#include <QAudioOutput>
#include <QFileInfo>
#include <QMediaPlayer>
#include <QTimer>
#include <QUrl>
#include <windows.h>

void hideNativeTitle(QWindow *) {}

void observeReducedMotion(QObject *owner, std::function<void(bool)> changed) {
    auto timer = new QTimer(owner);
    timer->setInterval(3000);
    const auto refresh = [changed = std::move(changed)] {
        BOOL enabled = TRUE;
        if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
            changed(!enabled);
    };
    QObject::connect(timer, &QTimer::timeout, owner, refresh);
    refresh();
    timer->start();
}

struct VoicePlayer::State {
    QAudioOutput output;
    QMediaPlayer player;
    bool active = false;
};

VoicePlayer::VoicePlayer(QObject *parent) : QObject(parent), state(std::make_unique<State>()) {
    state->player.setAudioOutput(&state->output);
    connect(&state->player, &QMediaPlayer::mediaStatusChanged, this, [this](auto status) {
        if (state->active && status == QMediaPlayer::EndOfMedia) {
            stop();
            emit finished({});
        }
    });
    connect(&state->player, &QMediaPlayer::errorOccurred, this, [this](auto, const auto &error) {
        if (!state->active) return;
        stop();
        emit finished(error.isEmpty() ? QStringLiteral("无法播放试听音频") : error);
    });
}

VoicePlayer::~VoicePlayer() = default;

QString VoicePlayer::play(const QString &path) {
    stop();
    if (!QFileInfo(path).isFile()) return QStringLiteral("找不到试听音频");
    state->active = true;
    state->player.setSource(QUrl::fromLocalFile(path));
    state->player.play();
    return {};
}

void VoicePlayer::stop() {
    state->active = false;
    state->player.stop();
    state->player.setSource({});
}
