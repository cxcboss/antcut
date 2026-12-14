#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSaveFile>
#include <stdexcept>

namespace NativeAcceptanceCapture {
inline QString folder(const QString&record){
    const auto path=qEnvironmentVariable("ANTCUT_NATIVE_ACCEPTANCE_CAPTURE");
    if(path.isEmpty())return {};
    const QFileInfo root(path);
    if(!root.isAbsolute()||!root.isDir()||root.isSymLink()||root.canonicalFilePath().isEmpty())
        throw std::runtime_error("owned synthetic capture root unavailable");
    QDir dir(root.canonicalFilePath());
    if(dir.exists(record)||!dir.mkdir(record))throw std::runtime_error("synthetic capture must be unique");
    return dir.filePath(record);
}
inline void files(const QString&dir,const QList<QPair<QString,QString>>&sources){
    if(dir.isEmpty())return;
    for(const auto&source:sources){
        if(!QFileInfo(source.first).isFile()||source.second!=QFileInfo(source.second).fileName()||
           !QFile::copy(source.first,QDir(dir).filePath(source.second)))
            throw std::runtime_error("synthetic capture copy failed");
    }
}
inline void json(const QString&dir,const QString&name,const QJsonObject&record){
    if(dir.isEmpty())return;
    const auto target=QDir(dir).filePath(name);
    QSaveFile f(target);f.setDirectWriteFallback(false);
    const auto bytes=QJsonDocument(record).toJson(QJsonDocument::Indented);
    if(QFileInfo::exists(target)||!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size()||!f.commit())
        throw std::runtime_error("synthetic evidence capture failed");
}
}
