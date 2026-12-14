#include "media/windowswhisper.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <filesystem>

namespace {
QString hash(const QString &path) {
    QFile bytes(path);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    if (!bytes.open(QIODevice::ReadOnly) || !sha.addData(&bytes) || bytes.error()!=QFileDevice::NoError)
        throw std::runtime_error("hash failed");
    return QString::fromLatin1(sha.result().toHex());
}
void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}
QString model(const QString &file, const QDir &work) {
    const auto args = WindowsWhisper::relativeArguments(
        {"-m",file,"-f",work.filePath("测试.wav"),"-of",work.filePath("output"),"-oj"},work);
    check(args.at(args.indexOf("-f")+1)=="测试.wav","audio changed");
    check(args.at(args.indexOf("-of")+1)=="output","output changed");
    return work.filePath(args.at(args.indexOf("-m")+1));
}
void hardlink(const QString &source,const QString &dest) {
    std::error_code error;
    std::filesystem::create_hard_link(QFileInfo(QFileInfo(source).canonicalFilePath()).filesystemFilePath(),QFileInfo(dest).filesystemFilePath(),error);
    check(!error,"must use read-only fixture hardlink; no copying real models");
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    auto a=app.arguments();
    if(a.size()==1)a << qEnvironmentVariable("ANT_SOURCE_WHISPER_MODEL") << qEnvironmentVariable("ANT_WHISPER_MODEL");
    QTextStream out(stdout);
    if((a.size()!=3&&a.size()!=4)||a[1].isEmpty()||a[2].isEmpty()) {out<<"usage: windowswhisper_identity small-model tiny-model\n";return 77;}
    try {
        const auto firstHash=hash(a[1]),secondHash=hash(a[2]);
        check(firstHash=="ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb","unexpected small fixture");
        check(secondHash=="be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21","unexpected tiny fixture");
        QTemporaryDir tmp;
        check(tmp.isValid(),"temporary root failed");
        QDir root(tmp.path());
        check(root.mkdir("模型-1")&&root.mkdir("模型-2")&&root.mkdir("ascii")&&root.mkdir("模型-3"),"fixture directories failed");
        const auto small=root.filePath("模型-1/model.bin"),tiny=root.filePath("模型-2/model.bin");
        const auto ascii=root.filePath("ascii/model.bin"),clone=root.filePath("模型-3/model.bin");
        hardlink(a[1],small); hardlink(a[2],tiny); hardlink(a[1],ascii); hardlink(a[1],clone);
        for(bool reversed:{false,true}) {
            if(a.size()==4&&reversed!=(a[3]=="reverse"))continue;
            QTemporaryDir temp(tmp.filePath("work-XXXXXX"));
            check(temp.isValid(),"temporary workdir failed");
            QDir work(temp.path());
            const auto p=model(reversed?tiny:small,work), q=model(reversed?small:tiny,work);
            const auto expected=reversed?secondHash:firstHash, compare=reversed?firstHash:secondHash;
            const auto actual=hash(p), actual2=hash(q);
            out<<"ORDER "<<(reversed?"tiny-small":"small-tiny")<<" actual primary="<<actual<<" comparison="<<actual2<<" distinct="<<(p!=q)<<"\n";
            out.flush();
            check(actual==expected&&actual2==compare&&p!=q,"different intended model bytes were aliased");
            const auto duplicate=model(reversed?tiny:clone,work);
            check(duplicate==p&&hash(duplicate)==expected,"same-content model alias did not represent same bytes");
            const auto asciiArg=model(ascii,work);
            check(asciiArg==ascii&&hash(asciiArg)==firstHash,"ASCII model path altered");
            // Corrupt only our temporary path, never write to a linked fixture inode.
            check(QFile::remove(p),"unlink temporary alias failed");
            QFile wrong(p);
            check(wrong.open(QIODevice::WriteOnly)&&wrong.write("wrong") == 5,"make wrong-existing alias failed");
            wrong.close();
            bool rejected=false;
            try { (void)model(reversed?tiny:small,work); } catch(const std::exception &) {rejected=true;}
            check(rejected,"wrong-existing alias accepted");
            out<<"PASS same-bytes ASCII wrong-existing\n";
        }
        out<<"PASS portable Qt argv model identity\n";
        return 0;
    } catch (const std::exception &error) {
        out<<"FAIL "<<error.what()<<"\n";
        return 1;
    }
}
