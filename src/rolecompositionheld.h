#pragma once
#include "rolecompositionplan.h"
#include "typedproposalproof.h"
#include "core/sourceunderstandingcatalog.h"
#include "core/sourceunderstandingtimedtext.h"
#include "media/sourceaudiocache.h"
#include "core/analysisinput.h"
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>

// Generic V2 exact selected original-source holder. Call prepare only on a
// cancellable worker, after native owner authorization/selection freeze.
// Metadata/identity checks in current() are deliberately bounded; the actual
// source receipt/store and owner lease must be separately validated.
namespace SourceUnderstandingMultiRoleDiscovery::RoleUniverse { class HeldAccess; }

namespace RoleCompositionHold {
namespace P=RoleCompositionPlan;
namespace C=SourceUnderstandingCatalog;
namespace PP=ProposalSourceProof;
class Sources {
    QJsonObject sources_,rows_,descriptors_,proof_;
    QHash<QString,std::shared_ptr<PP::LiveFile>> files_;
    QHash<QString,QByteArray> authored_;
    std::shared_ptr<PP::Monitor> monitor_;
    bool currentImpl(const QJsonObject&doc)const{
        if(!monitor_||monitor_->cancelled.load()||sources_.isEmpty()||
           rows_.size()!=sources_.size()||files_.size()!=sources_.size()||
           descriptors_.keys()!=rows_.keys()||proof_.keys()!=rows_.keys())return false;
        for(auto it=sources_.constBegin();it!=sources_.constEnd();++it){
            const auto id=it.key();const auto row=C::assetRow(doc,id),p=proof_.value(id).toObject(),
                desc=descriptors_.value(id).toObject();
            const auto path=desc.value("path").toString();
            if(row.isEmpty()||row!=rows_.value(id)||p.value("ok")!=true||
               p.value("sha256")!=row.value("contentId")||p.value("sha256")!=desc.value("sha256")||
               p.value("objectStamp")!=desc.value("objectStamp")||p.value("bytes")!=desc.value("bytes")||
               p.value("signature")!=desc.value("signature")||QFileInfo(path).isSymLink()||
               !PP::nativeFileCurrent(files_.value(id),path,desc.value("objectStamp").toString())||
               analysisFileSignature(path)!=desc.value("signature")||
               SourceAudioCache::strongFileStamp(path)!=desc.value("strongStamp"))return false;
        }
        return !monitor_->cancelled.load();
    }
    // Private common holding loop. Existing exact-schedule public gate
    // remains unchanged; only the independent universe discovery friend
    // may invoke this after actual native source receipt qualification.
    friend class SourceUnderstandingMultiRoleDiscovery::RoleUniverse::HeldAccess;
    static std::shared_ptr<const Sources> prepareSelected(const QJsonObject&doc,const QJsonObject&sources,
        const std::shared_ptr<PP::Monitor>&monitor){
        if(!monitor||monitor->cancelled.load()||sources.isEmpty()||sources.size()>P::maxSources)return {};
        auto h=std::make_shared<Sources>();h->monitor_=monitor;
        h->sources_=sources;
        qint64 total=0;
        constexpr qint64 bytesBudget=2*C::maxSourceBytes;
        for(auto it=h->sources_.constBegin();it!=h->sources_.constEnd();++it){
            if(monitor->cancelled.load())return {};
            const auto id=it.key();const auto row=C::assetRow(doc,id);const auto path=row.value("path").toString();
            const QFileInfo f(path);const auto n=f.size(),declared=row.value("size").toInteger(-1);
            const auto sha=row.value("contentId").toString(),sig=analysisFileSignature(path),
                stamp=PP::nativeFileStamp(path),strong=SourceAudioCache::strongFileStamp(path);
            if(row.isEmpty()||!QStringList{"video","audio","subtitle"}.contains(row.value("kind").toString())||
               P::sourceRow(row,row.value("kind").toString(),it.value().toObject().value("receipt").toString())!=it.value()||
               !f.isAbsolute()||!f.isFile()||f.isSymLink()||f.canonicalFilePath()!=path||
               row.value("imported")!=true||n<=0||n>bytesBudget-total||n>C::maxSourceBytes||n!=declared||
               !SourceUnderstanding::fingerprint(sha)||sig.isEmpty()||sig!=row.value("contentSignature")||
               stamp.isEmpty()||strong.isEmpty())return {};
            total+=n;
            QJsonObject desc{{"path",path},{"sha256",sha},{"signature",sig},{"objectStamp",stamp},{"bytes",n}};
            auto actual=PP::hashHeld(desc,monitor,C::maxSourceBytes);
            if(!actual.file||actual.result.value("ok")!=true||monitor->cancelled.load()||
               SourceAudioCache::strongFileStamp(path)!=strong)return {};
            desc["strongStamp"]=strong;h->rows_[id]=row;h->descriptors_[id]=desc;
            h->proof_[id]=actual.result;h->files_[id]=actual.file;
            if(row.value("kind")=="subtitle"){
                if(n>AuthoredTimedText::maxFileBytes)return {};
                QFile raw(path);if(!raw.open(QIODevice::ReadOnly))return {};
                const auto bytes=raw.read(AuthoredTimedText::maxFileBytes+1);
                if(raw.error()!=QFileDevice::NoError||!raw.atEnd()||bytes.size()!=n||
                   QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()!=sha.toLatin1()||
                   !PP::nativeFileCurrent(actual.file,path,stamp)||SourceAudioCache::strongFileStamp(path)!=strong)return {};
                h->authored_[id]=bytes;
            }
        }
        if(!h->currentImpl(doc))return {};
        return h;
    }
public:
    Sources()=default;
    static std::shared_ptr<const Sources> prepare(const QJsonObject&doc,const QJsonObject&grant,
        const std::shared_ptr<PP::Monitor>&monitor){
        if(!monitor||monitor->cancelled.load()||!P::validate(doc,grant))return {};
        return prepareSelected(doc,grant.value("sources").toObject(),monitor);
    }
    bool current(const QJsonObject&doc,const QJsonObject&grant)const{
        // After commit document revision/clip rows can legitimately change;
        // exact selected original asset rows and frozen granted source set
        // remain same. Current owner/post-commit validity is caller-owned.
        return grant.value("sources")==sources_&&currentImpl(doc);
    }
    bool bound(const QJsonObject&row,const QJsonObject&proof)const{
        const auto id=row.value("id").toString();const auto desc=descriptors_.value(id).toObject();
        if(id.isEmpty()||!rows_.contains(id)||!sources_.contains(id)||row!=rows_.value(id)||proof!=sources_.value(id)||!monitor_||monitor_->cancelled.load())return false;
        const auto path=desc.value("path").toString();
        return !QFileInfo(path).isSymLink()&&PP::nativeFileCurrent(files_.value(id),path,desc.value("objectStamp").toString())&&
            SourceAudioCache::strongFileStamp(path)==desc.value("strongStamp")&&analysisFileSignature(path)==desc.value("signature");
    }
    QByteArray authoredBytes(const QJsonObject&row)const{
        const auto id=row.value("id").toString();
        return bound(row,sources_.value(id).toObject())?authored_.value(id):QByteArray{};
    }
    QString proofHash()const{
        return SourceUnderstanding::hash(QJsonObject{{"sources",sources_},{"descriptors",descriptors_},{"actual",proof_}});
    }
};
}
