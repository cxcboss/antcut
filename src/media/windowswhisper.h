#pragma once
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <filesystem>
#include <stdexcept>

namespace WindowsWhisper {
inline QString fileDigest(const QString &path) {
    QFile file(path);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !sha.addData(&file) || file.error() != QFileDevice::NoError)
        throw std::runtime_error("无法核对语音识别模型");
    return QString::fromLatin1(sha.result().toHex());
}

// The prebuilt CLI uses narrow argv and streams. All callers write their work files in a private directory.
// Multiple models can be used in the same directory; the alias is bound to the actual bytes,
// never simply to the first model opened in a session.
inline QString compatibleModel(const QString &model, const QDir &work, const QString &fileName) {
    if (model.toLatin1() == model.toUtf8()) return model;
    const auto digest = fileDigest(model);
    const QFileInfo name(fileName);
    const auto aliasName = name.completeBaseName() + "-" + digest + "." + name.suffix();
    const auto alias = work.filePath(aliasName);
    if (!QFileInfo::exists(alias)) {
        std::error_code error;
        std::filesystem::create_hard_link(QFileInfo(model).filesystemFilePath(), QFileInfo(alias).filesystemFilePath(), error);
        if (error && !QFile::copy(model, alias))
            throw std::runtime_error("无法在临时目录准备语音识别模型");
    }
    if (fileDigest(alias) != digest)
        throw std::runtime_error("语音识别模型临时文件不匹配");
    return aliasName;
}

inline QStringList relativeArguments(QStringList args, const QDir &work) {
    for (const QString &option : {QStringLiteral("-f"), QStringLiteral("-of")}) {
        const auto index = args.indexOf(option) + 1;
        args[index] = work.relativeFilePath(args.at(index));
    }
    const auto index = args.indexOf("-m") + 1;
    args[index] = compatibleModel(args.at(index), work, "whisper-model.bin");
    return args;
}
}
