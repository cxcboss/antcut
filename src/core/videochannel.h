#pragma once
#include <QJsonObject>
#include <QUrl>

namespace VideoChannel {
inline const QString model = QStringLiteral("gpt-6.3-astra");

// Only the selected model may opt in. A similarly named proxy, or an image
// model left in the catalog from a previous selection, cannot receive video.
inline QString route(const QJsonObject &connection) {
    const auto id = connection.value("model").toString().trimmed();
    if (connection.value("kind") == "codex" && id.isEmpty()) return "codex_default";
    if (id != model) return {};
    if (connection.value("kind") == "codex") return "codex_video";
    if (connection.value("kind") != "api") return {};
    const QUrl url(connection.value("endpoint").toString(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.host() != "api.openai.com" ||
        url.port(443) != 443 || url.authority().contains('@') || url.hasQuery() || url.hasFragment()) return {};
    const auto path = url.path(QUrl::FullyEncoded);
    if (path != "/v1" && path != "/v1/" && path != "/v1/chat/completions") return {};
    return "openai_video";
}
}
