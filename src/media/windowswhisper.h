#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <filesystem>
#include <stdexcept>

namespace WindowsWhisper {
// The prebuilt CLI uses narrow argv and streams. All callers write their work files in a private directory.
inline QString compatibleModel(const QString &model, const QDir &work, const QString &fileName) {
    if (model.toLatin1() == model.toUtf8()) return model;
    const auto alias = work.filePath(fileName);
    if (!QFileInfo::exists(alias)) {
        std::error_code error;
        std::filesystem::create_hard_link(QFileInfo(model).filesystemFilePath(), QFileInfo(alias).filesystemFilePath(), error);
        if (error && !QFile::copy(model, alias))
            throw std::runtime_error("无法在临时目录准备语音识别模型");
    }
    return fileName;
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
