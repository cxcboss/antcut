#pragma once
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QImage>
#include <QByteArrayView>
#include <QProcessEnvironment>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

// Private one-batch local IPC. No Store, provider, editor routing, or authority.
// Fully unregistered until a host independently proves frozen owner/source
// lease, helper identity, offline sandbox, and overall <=16/2 batch budget.
namespace SelectedReviewFrameProcess {
inline constexpr qsizetype maxRaw=6*1024*1024,maxErr=256*1024,maxJpeg=512*1024;
inline constexpr qint64 maxClock=600000,maxTicks=9007199254740991LL;
inline constexpr int hardMs=75000;
inline bool keys(const QJsonObject&o,const QSet<QString>&k){
    if(o.size()!=k.size())return false;
    for(auto it=o.constBegin();it!=o.constEnd();++it)if(!k.contains(it.key()))return false;
    return true;
}
inline bool number(const QJsonValue&v,qint64&n,qint64 cap=maxClock){
    if(!v.isDouble())return false;
    n=v.toInteger(-1);return n>=0&&n<=cap&&v==n;
}
inline bool digest(const QString&s){
    if(s.size()!=64)return false;
    for(auto c:s)if(!(c>='0'&&c<='9')&&!(c>='a'&&c<='f'))return false;
    return true;
}
inline QString sha(const QByteArray&b){return QString::fromLatin1(QCryptographicHash::hash(b,QCryptographicHash::Sha256).toHex());}
struct Cell {qint64 begin=-1,end=-1,target=-1;};
struct Batch {
    QString stagedPath;
    qint64 begin=-1,end=-1;
    QList<Cell> cells;
};
inline QJsonObject cellJson(const Cell&c){return {{"startMs",c.begin},{"endMs",c.end},{"targetMs",c.target}};}
inline QJsonObject request(const Batch&b){
    if(b.stagedPath.size()>4096||!QDir::isAbsolutePath(b.stagedPath)||
       b.begin<0||b.begin>maxClock||b.end<b.begin||b.end>maxClock||
       b.cells.isEmpty()||b.cells.size()>8)return {};
    // Both endpoints are now bounded nonnegative and ordered before
    // subtraction; arbitrary qint64 inputs cannot overflow this check.
    const auto duration=b.end-b.begin;
    if(duration<250||duration>30000)return {};
    const QFileInfo file(b.stagedPath);
    if(!file.isFile()||file.isSymLink()||file.canonicalFilePath()!=QDir::cleanPath(b.stagedPath)||
       file.size()<=0||file.size()>1024LL*1024*1024||file.suffix().compare("mp4",Qt::CaseInsensitive)!=0)return {};
    qint64 previous=b.begin;
    QJsonArray cells;
    for(const auto&c:b.cells){
        if(c.begin<previous||c.end> b.end||c.begin>=c.end||c.target<c.begin||c.target>=c.end)return {};
        previous=c.end;cells.append(cellJson(c));
    }
    return {{"op","selectedReviewFrames"},{"version",1},{"path",b.stagedPath},
            {"selectedRange",QJsonObject{{"startMs",b.begin},{"endMs",b.end}}},{"cells",cells}};
}
// Qt collapses duplicate object keys. Scan actual raw text including decoded
// escaped key spellings. Enforce bounded nesting, then exact schema.
inline QJsonObject strictRaw(const QByteArray&raw){
    if(raw.isEmpty()||raw.size()>maxRaw)return {};
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(raw,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject())return {};
    struct Frame {char delimiter;QSet<QString> names;};
    QList<Frame> stack;
    for(qsizetype i=0;i<raw.size();++i){
        const char c=raw[i];
        if(c=='{'||c=='['){stack.append(Frame{c,{}});if(stack.size()>12)return {};}
        else if(c=='}'||c==']'){if(stack.isEmpty())return {};stack.removeLast();}
        else if(c=='"'){
            const auto begin=i;
            for(++i;i<raw.size()&&raw[i]!='"';++i)if(raw[i]=='\\')++i;
            if(i>=raw.size())return {};
            auto j=i+1;while(j<raw.size()&&(raw[j]==' '||raw[j]=='\t'||raw[j]=='\r'||raw[j]=='\n'))++j;
            if(j<raw.size()&&raw[j]==':'){
                if(stack.isEmpty()||stack.last().delimiter!='{')return {};
                auto key=QJsonDocument::fromJson(QByteArray("[")+raw.mid(begin,i-begin+1)+"]");
                if(!key.isArray()||key.array().size()!=1||!key.array().first().isString())return {};
                const auto name=key.array().first().toString();
                if(stack.last().names.contains(name))return {};
                stack.last().names.insert(name);
            }
        }
    }
    return stack.isEmpty()?doc.object():QJsonObject{};
}
struct Point {
    Cell cell;
    qint64 sampleMs=-1,pts=-1,numerator=0,denominator=0;
    QByteArray jpeg; // private in-memory evidence only, never a provider payload
    QString jpegHash,pixelHash; // normalized decoded RGB, not semantic observation
    QSize dimensions;
    bool exact=false;
};
struct Parsed {bool valid=false;QList<Point> points;};
inline Parsed parse(const Batch&batch,const QByteArray&raw){
    const auto wanted=request(batch),obj=strictRaw(raw);
    if(wanted.isEmpty()||!keys(obj,{"version","coverage","frames"})||obj.value("version")!=1||
       obj.value("coverage")!="sample_points_only"||!obj.value("frames").isArray())return {};
    const auto frames=obj.value("frames").toArray();
    if(frames.size()!=batch.cells.size())return {};
    Parsed out;
    for(qsizetype i=0;i<frames.size();i++){
        const auto row=frames.at(i).toObject();Point p;p.cell=batch.cells.at(i);
        if(row.value("index")!=qint64(i)||row.value("cell")!=cellJson(p.cell))return {};
        if(row.value("status")=="missing"){
            if(!keys(row,{"index","cell","status"}))return {};
            out.points.append(p);continue;
        }
        if(row.value("status")!="exact"||!keys(row,{"index","cell","status","sampleMs","timestamp","jpegSha256","jpegBase64"})||
           !number(row.value("sampleMs"),p.sampleMs)||p.sampleMs<p.cell.begin||p.sampleMs>=p.cell.end)return {};
        const auto ts=row.value("timestamp").toObject();
        if((!keys(ts,{"status","pts","timeBaseNumerator","timeBaseDenominator"})&&
            !keys(ts,{"status","pts","timeBaseNumerator","timeBaseDenominator","epoch"}))||
           ts.value("status")!="exact"||(ts.contains("epoch")&&ts.value("epoch")!=0)||
           !number(ts.value("pts"),p.pts,maxTicks)||!number(ts.value("timeBaseNumerator"),p.numerator,1000000000)||
           !number(ts.value("timeBaseDenominator"),p.denominator,1000000000)||p.numerator<=0||p.denominator<=0||
           p.pts>std::numeric_limits<qint64>::max()/p.numerator/1000)return {};
        // Half-open disjoint integer-ms cells make equal rational PTS across
        // two cells impossible. Preserve native ticks and timebase.
        const auto scaled=p.pts*p.numerator*1000;
        if(scaled/p.denominator!=p.sampleMs||scaled<p.cell.begin*p.denominator||scaled>=p.cell.end*p.denominator)return {};
        const auto encoded=row.value("jpegBase64");
        if(!encoded.isString()||encoded.toString().size()>4*((maxJpeg+2)/3))return {};
        const auto b64=encoded.toString().toLatin1();
        p.jpeg=QByteArray::fromBase64(b64);
        p.jpegHash=row.value("jpegSha256").toString();
        if(p.jpeg.isEmpty()||p.jpeg.size()>maxJpeg||p.jpeg.toBase64()!=b64||!digest(p.jpegHash)||
           sha(p.jpeg)!=p.jpegHash||!p.jpeg.startsWith(QByteArray::fromHex("ffd8"))||
           !p.jpeg.endsWith(QByteArray::fromHex("ffd9")))return {};
        QBuffer buffer(&p.jpeg);if(!buffer.open(QIODevice::ReadOnly))return {};
        QImageReader reader(&buffer,"JPEG");p.dimensions=reader.size();
        if(p.dimensions.width()<1||p.dimensions.height()<1||
           p.dimensions.width()>448||p.dimensions.height()>448)return {};
        const auto image=reader.read().convertToFormat(QImage::Format_RGB888);
        if(image.isNull()||image.size()!=p.dimensions)return {};
        // Canonical RGB without row padding; include geometry and color
        // representation tag. This is decoded-JPEG identity, not original
        // uncompressed source pixels or a proof of semantic motion.
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(QByteArray::number(image.width())+"x"+QByteArray::number(image.height())+"|RGB888|");
        for(int y=0;y<image.height();y++)hash.addData(QByteArrayView(reinterpret_cast<const char*>(image.constScanLine(y)),image.width()*3));
        p.pixelHash=QString::fromLatin1(hash.result().toHex());p.exact=true;
        out.points.append(std::move(p));
    }
    out.valid=true;return out;
}

// Frozen private identity must be reconstructed from actual job/owner/Store
// native receipt and independently held original/staged source+helper bytes.
// Never take a model or arbitrary UI claim as this lease.
struct Lease {
    QString project,job,owner,step,actualBindingHash,nativeReceiptHash;
    QString sourceDigest,stagedDigest,profileHash,helperHash,requestHash;
    QString stagedPath,helperPath;
    qint64 revision=-1;
    // Independent selected-frame lease generation starts at 1. It is not
    // Studio::epochs' implicit/default 0; never revive an old generation.
    quint64 epoch=0;
    bool operator==(const Lease&)const=default;
};
struct Config {
    QString helperPath,privateRuntimeRoot;
    QStringList trustedToolDirs;
#ifdef Q_OS_WIN
    QString systemRoot;
#endif
    int remainingMs=hardMs; // original stage deadline, never enlarged
#if defined(Q_OS_MACOS) && defined(ANTCUT_SELECTED_ACQUISITION_NATIVE_TEST)
    // Isolated fixture build only. The actual child is launched by the
    // fixed OS sandbox executable; fixture pins all three byte identities.
    QString testSandboxProfile;
#endif
};
using Current=std::function<std::optional<Lease>()>;
using FastLive=std::function<bool()>;
enum class Status {Ready,Rejected,Stale,Cancelled,Timeout,ChildFailed,OutputLimit,InvalidResponse};
struct Outcome {Status status=Status::Rejected;QList<Point> points;};
using Done=std::function<void(Outcome)>;
inline bool leaseShape(const Lease&l){
    if(l.project.isEmpty()||l.job.isEmpty()||l.owner.isEmpty()||l.step.isEmpty()||l.revision<0||l.epoch==0||l.stagedPath.isEmpty()||l.helperPath.isEmpty())return false;
    for(const auto&s:{l.actualBindingHash,l.nativeReceiptHash,l.sourceDigest,l.stagedDigest,l.profileHash,l.helperHash,l.requestHash})
        if(!digest(s))return false;
    return true;
}
inline bool canonicalDirectory(const QString&path){
    const QFileInfo f(path);
    return QDir::isAbsolutePath(path)&&f.isDir()&&!f.isSymLink()&&f.canonicalFilePath()==QDir::cleanPath(path);
}
inline std::optional<QProcessEnvironment> environment(const Config&c){
    // Start from empty, never inherit API tokens, proxy variables,
    // model/session config, plugin injection, or user's HOME.
    if(!canonicalDirectory(c.privateRuntimeRoot)||c.trustedToolDirs.isEmpty()||c.trustedToolDirs.size()>8)return {};
    for(const auto&dir:c.trustedToolDirs)if(!canonicalDirectory(dir)||dir.contains(QDir::listSeparator()))return {};
    QProcessEnvironment env;
    env.insert("ANTCUT_SELECTED_REVIEW_FRAMES_ENABLE","1");
    env.insert("PATH",c.trustedToolDirs.join(QDir::listSeparator()));
    env.insert("HOME",c.privateRuntimeRoot);env.insert("TMPDIR",c.privateRuntimeRoot);
    env.insert("TEMP",c.privateRuntimeRoot);env.insert("TMP",c.privateRuntimeRoot);
#ifdef Q_OS_WIN
    if(!canonicalDirectory(c.systemRoot))return {};
    env.insert("SystemRoot",c.systemRoot);env.insert("WINDIR",c.systemRoot);
    env.insert("USERPROFILE",c.privateRuntimeRoot);env.insert("APPDATA",c.privateRuntimeRoot);
    env.insert("LOCALAPPDATA",c.privateRuntimeRoot);
#endif
    return env;
}
class Session final:public QObject {
    QProcess *process_=nullptr;
    QTimer timer_;
    QElapsedTimer clock_;
    QByteArray stdout_,stderr_;
    Batch batch_;
    Config config_;
    Lease lease_;
    Current current_;
    FastLive fast_;
    Done done_;
    std::optional<Status> stopping_;
    bool completed_=false;
    bool deadline()const{return clock_.elapsed()>=config_.remainingMs;}
    bool fastLive()const{try{return fast_&&fast_();}catch(...){return false;}}
    bool live()const{
        try{if(!current_||!fastLive())return false;
            const auto now=current_();return now&&*now==lease_&&fastLive();}
        catch(...){return false;}
    }
    void finish(Status status,QList<Point> points={}){
        if(completed_)return;
        completed_=true;timer_.stop();stdout_.clear();stderr_.clear();
        if(status!=Status::Ready)points.clear();
        auto done=std::move(done_);
        // Callback can destroy this session. Do not touch it afterward.
        if(done)done(Outcome{status,std::move(points)});
    }
    void stop(Status reason){
        if(completed_)return;
        if(!stopping_)stopping_=reason;
        stdout_.clear();stderr_.clear();
        if(!process_||process_->state()==QProcess::NotRunning){finish(*stopping_);return;}
        process_->kill(); // actual Windows helper has kill-on-close JobObject
    }
    bool drainChannel(QProcess::ProcessChannel channel,QByteArray&buffer,qsizetype cap){
        if(stopping_)return false;
        process_->setReadChannel(channel);
        while(process_->bytesAvailable()>0){
            const auto remaining=cap-buffer.size();
            const auto bytes=process_->read(qMin<qint64>(65536,remaining+1));
            if(bytes.isEmpty())break;
            if(bytes.size()>remaining){stop(Status::OutputLimit);return false;}
            buffer+=bytes;
        }
        return true;
    }
    bool drain(){
        if(stopping_)return false;
        if(deadline()){stop(Status::Timeout);return false;}
        if(!fastLive()){stop(Status::Stale);return false;}
        if(!drainChannel(QProcess::StandardOutput,stdout_,maxRaw))return false;
        return drainChannel(QProcess::StandardError,stderr_,maxErr);
    }
    void ended(int code,QProcess::ExitStatus exit){
        if(completed_)return;
        if(stopping_){finish(*stopping_);return;}
        if(!drain())return;
        if(exit!=QProcess::NormalExit||code!=0){finish(Status::ChildFailed);return;}
        if(!live()){finish(Status::Stale);return;}
        if(deadline()){finish(Status::Timeout);return;}
        auto parsed=parse(batch_,stdout_);
        if(!parsed.valid){finish(Status::InvalidResponse);return;}
        if(!live()){finish(Status::Stale);return;}
        if(deadline()){finish(Status::Timeout);return;}
        finish(Status::Ready,std::move(parsed.points));
    }
    void begin(){
        if(completed_||stopping_)return;
        const auto input=request(batch_);const auto env=environment(config_);
        const QFileInfo helper(config_.helperPath);
        if(input.isEmpty()||!env||!leaseShape(lease_)||config_.remainingMs<=0||config_.remainingMs>hardMs||
           !QDir::isAbsolutePath(config_.helperPath)||!helper.isFile()||helper.isSymLink()||
           helper.canonicalFilePath()!=QDir::cleanPath(config_.helperPath)){finish(Status::Rejected);return;}
        if(!live()){finish(Status::Stale);return;}
        if(deadline()){finish(Status::Timeout);return;}
        const auto bytes=QJsonDocument(input).toJson(QJsonDocument::Compact);
        if(lease_.stagedPath!=batch_.stagedPath||lease_.helperPath!=config_.helperPath||lease_.requestHash!=sha(bytes)||bytes.size()>65536){finish(Status::Rejected);return;}
        process_=new QProcess(this);
#if defined(Q_OS_MACOS) && defined(ANTCUT_SELECTED_ACQUISITION_NATIVE_TEST)
        const QFileInfo profile(config_.testSandboxProfile),broker("/usr/bin/sandbox-exec");
        if(!config_.testSandboxProfile.isEmpty()){
            if(!profile.isFile()||profile.isSymLink()||profile.canonicalFilePath()!=config_.testSandboxProfile||
               !broker.isExecutable()){finish(Status::Rejected);return;}
            process_->setProgram(broker.filePath());
            process_->setArguments({"-f",config_.testSandboxProfile,config_.helperPath});
        }else
#endif
        {process_->setProgram(config_.helperPath);process_->setArguments({});}
        process_->setWorkingDirectory(config_.privateRuntimeRoot);
        process_->setProcessEnvironment(*env);
        process_->setProcessChannelMode(QProcess::SeparateChannels);
        connect(process_,&QProcess::started,this,[this,bytes]{
            if(deadline()){stop(Status::Timeout);return;}
            if(!fastLive()){stop(Status::Stale);return;}
            if(process_->write(bytes)!=bytes.size()){stop(Status::ChildFailed);return;}
            process_->closeWriteChannel();
        });
        connect(process_,&QProcess::readyReadStandardOutput,this,[this]{(void)drain();});
        connect(process_,&QProcess::readyReadStandardError,this,[this]{(void)drain();});
        connect(process_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus exit){ended(code,exit);});
        connect(process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
            if(completed_)return;
            if(error==QProcess::FailedToStart){finish(stopping_.value_or(Status::ChildFailed));return;}
            stop(Status::ChildFailed);
        });
        timer_.setTimerType(Qt::PreciseTimer);timer_.setInterval(20);
        connect(&timer_,&QTimer::timeout,this,[this]{
            if(completed_)return;
            if(stopping_){if(process_->state()==QProcess::NotRunning)finish(*stopping_);else process_->kill();return;}
            if(deadline())stop(Status::Timeout);else if(!fastLive())stop(Status::Stale);
        });
        timer_.start();process_->start();
    }
public:
    Session(QObject *parent,Batch batch,Config config,Lease lease,Current current,FastLive fast,Done done)
        :QObject(parent),batch_(std::move(batch)),config_(std::move(config)),lease_(std::move(lease)),
         current_(std::move(current)),fast_(std::move(fast)),done_(std::move(done)){
        clock_.start();
        QTimer::singleShot(0,this,[this]{begin();});
    }
    ~Session() override{
        // Parent/context teardown cannot deliver an old callback.
        completed_=true;done_={};timer_.stop();
        if(process_&&process_->state()!=QProcess::NotRunning){process_->disconnect(this);process_->kill();process_->waitForFinished(1000);}
    }
    void cancel(){stop(Status::Cancelled);}
    Session(const Session&)=delete;Session&operator=(const Session&)=delete;
};
}
