#include "keychain.h"
#include "motion.h"
#include "titlebar.h"
#include "voiceplayer.h"
#include <QAudioOutput>
#include <QFileInfo>
#include <QMediaPlayer>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <stdexcept>
#include <windows.h>
#include <wincrypt.h>

namespace {
const QString keyStore = QStringLiteral("ConnectionKeys");
QSettings settings() {
    return QSettings(QSettings::NativeFormat, QSettings::UserScope, QStringLiteral("AntCut"), keyStore);
}
}

QString Keys::read(const QString &id, bool) {
    auto encrypted = settings().value(id).toByteArray();
    if (encrypted.isEmpty()) return {};
    DATA_BLOB in{DWORD(encrypted.size()), reinterpret_cast<BYTE *>(encrypted.data())}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        throw std::runtime_error("无法解密当前 Windows 账户中的模型密钥");
    const auto result = QString::fromUtf8(reinterpret_cast<const char *>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return result;
}

void Keys::write(const QString &id, const QString &secret) {
    if (secret.isEmpty()) { remove(id); return; }
    auto plain = secret.toUtf8();
    DATA_BLOB in{DWORD(plain.size()), reinterpret_cast<BYTE *>(plain.data())}, out{};
    const bool ok = CryptProtectData(&in, L"AntCut model connection", nullptr, nullptr, nullptr,
                                     CRYPTPROTECT_UI_FORBIDDEN, &out);
    SecureZeroMemory(plain.data(), size_t(plain.size()));
    if (!ok) throw std::runtime_error("无法加密模型密钥");
    auto store = settings();
    store.setValue(id, QByteArray(reinterpret_cast<const char *>(out.pbData), out.cbData));
    LocalFree(out.pbData);
    store.sync();
    if (store.status() != QSettings::NoError) throw std::runtime_error("无法保存模型密钥");
}

void Keys::remove(const QString &id) {
    auto store = settings();
    store.remove(id);
    store.sync();
    if (store.status() != QSettings::NoError) throw std::runtime_error("无法删除模型密钥");
}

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
