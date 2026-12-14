#pragma once
#include <QJsonObject>
#include <QString>
#include <atomic>
#include <memory>

namespace ProposalSourceProof {
struct Monitor {
    // Optional immutable digest of an independently accepted owner claim.
    // Existing source readers use the empty default; never serialized.
    explicit Monitor(const QString&admission={},const QString&project={},const QString&connection={},
                     const QString&model={},const QJsonObject&config={}):
        ownerProject(project),ownerConnection(connection),ownerModel(model),
        ownerEffectiveConnection(config),ownerAdmissionHash(admission){}
    // GUI-thread-only comparison; this private in-memory configuration is
    // never serialized, logged, exposed to a helper or used as a credential hash.
    const QString ownerProject,ownerConnection,ownerModel;
    const QJsonObject ownerEffectiveConnection;
    const QString ownerAdmissionHash;
    std::atomic_bool cancelled{false};
    std::atomic<qint64> bytesRead{0};
};
// Hash real original bytes incrementally; cancellation is checked at every
// bounded read. No GUI, database, provider, or source write is involved.
// Strict opt-in requires the host's expected objectStamp and bytes in each
// descriptor; match them against path/opened descriptor before any read. It adds objectStamp and bytes
// solely to that call's result; legacy consumers keep their original shape.
QJsonObject hash(const QJsonObject &descriptors,const std::shared_ptr<Monitor>&monitor,
                 qint64 maxBytes=2LL*1024*1024*1024,bool strictObject=false);
// Metadata-only native path identity, never a substitute for fresh SHA.
QString nativeFileStamp(const QString &path);
// Identical native metadata stamp from an already held OS file handle
// (HANDLE represented as qintptr on Win, descriptor on POSIX). No reopen.
QString nativeHeldFileStamp(qintptr nativeHandle);
// Hold the actually identified object through the caller's native DB
// transaction. The handle is opaque; no bytes are read on the GUI thread.
// POSIX holds identity but not an exclusive writer lock. Windows requests
// read-only sharing; that behavior requires true Windows qualification.
struct LiveFile;
std::shared_ptr<LiveFile> holdNativeFile(const QString &path,const QString &expectedStamp);
bool nativeFileCurrent(const std::shared_ptr<LiveFile>&file,const QString &path,const QString &expectedStamp);
// Strict new opt-in proof of precisely one original file. The worker reads
// the actual LiveFile handle and transfers it to the host; no reopen between
// hash and native transaction. No previous consumer's contract is changed.
struct HeldHash {
    QJsonObject result;
    std::shared_ptr<LiveFile> file;
};
HeldHash hashHeld(const QJsonObject &descriptor,const std::shared_ptr<Monitor>&monitor,
                  qint64 maxBytes=2LL*1024*1024*1024);

}
