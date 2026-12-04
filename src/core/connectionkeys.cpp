#include "connectionkeys.h"
#include "common.h"
#include <QCryptographicHash>
#include <QSaveFile>

namespace {
QString keyDirectory(const QString &library) {
    const auto path = QDir(library).filePath("connection-keys");
    require(!QFileInfo(path).isSymLink(), "连接密钥目录无效");
    return path;
}

QString keyPath(const QString &directory, const QString &connectionId) {
    const auto fileName = QCryptographicHash::hash(connectionId.toUtf8(), QCryptographicHash::Sha256).toHex();
    const auto path = QDir(directory).filePath(QString::fromLatin1(fileName));
    require(!QFileInfo(path).isSymLink(), "连接密钥文件无效");
    return path;
}
}

QString ConnectionKeys::read(const QString &library, const QString &connectionId) {
    QFile file(keyPath(keyDirectory(library), connectionId));
    if (!file.exists()) return {};
    require(file.open(QIODevice::ReadOnly) && file.size() <= 8192, "无法读取本地连接密钥");
    const auto secret = file.readAll();
    require(file.error() == QFileDevice::NoError, "无法读取本地连接密钥");
    return QString::fromUtf8(secret);
}

void ConnectionKeys::write(const QString &library, const QString &connectionId, const QString &secret) {
    const auto directory = keyDirectory(library);
#ifdef Q_OS_UNIX
    constexpr auto directoryPermissions = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
    require(QDir().mkpath(directory) && QFile::setPermissions(directory, directoryPermissions),
            "无法创建本地连接密钥目录");
#else
    require(QDir().mkpath(directory), "无法创建本地连接密钥目录");
#endif
    QSaveFile file(keyPath(directory, connectionId));
    const auto bytes = secret.toUtf8();
    require(bytes.size() <= 8192 && file.open(QIODevice::WriteOnly), "无法保存本地连接密钥");
#ifdef Q_OS_UNIX
    require(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner), "无法限制连接密钥文件的访问权限");
#endif
    require(file.write(bytes) == bytes.size() && file.commit(), "无法保存本地连接密钥");
}

void ConnectionKeys::remove(const QString &library, const QString &connectionId) {
    QFile file(keyPath(keyDirectory(library), connectionId));
    require(!file.exists() || file.remove(), "无法删除本地连接密钥");
}
