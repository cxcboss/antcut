#pragma once
#include "sourceunderstandingplan.h"
#include "sourceunderstandingcatalog.h"
#include "sourceunderstandingtimedtextstore.h"
#include "captioncomparisonreview.h"
#include "../media/sourcemultirolew48proof.h"
#include "../media/speechevidence.h"
#include <QMap>

// Host-private composition proposal v1. No provider, transaction, queue or
// native edit integration here. The host must freeze a separate explicit
// editable-owner permit; recognition consent alone never grants these roles.
namespace SourceUnderstandingMultiRole {
namespace P=UnderstandingProviderProjection;
namespace B=SourceUnderstandingPlan;
namespace C=SourceUnderstandingCatalog;
namespace U=SourceUnderstanding;
namespace T=TimelineUnderstandingProjection;
namespace S=SourceUnderstandingSlice;
inline constexpr int version=1;
enum class OrdinaryTextIssue { None, TooShort, TooLong, Unsafe, Original, Unavailable, CandidatePointMismatch };
// Uniform, local-only display label; the ordinal is the current project's
// full asset-array index, never a provider alias or an index into a subset.
inline QString ordinaryDisplayName(const QJsonObject&row,qsizetype index){
    const auto name=row["name"].toString();
    if(index<0||index>=20000||name.trimmed().isEmpty())return {};
    for(const auto c:name){
        const auto kind=c.category();
        if(kind==QChar::Other_Control||kind==QChar::Other_Format||
           kind==QChar::Separator_Line||kind==QChar::Separator_Paragraph)return {};
    }
    const auto label=QString::number(qint64(index)+1)+QStringLiteral(". ")+name;
    return T::safeText(label,256)?label:QString{};
}
struct Video {QString asset; QList<T::Interval> ranges;};
struct LocalRole {
    QString asset,role; // exactly external_audio or authored_caption
    QString queueReceipt; // private current local catalog receipt
    qint64 startMs=-1,inMs=-1,durationMs=0;
    double gain=0; // linear, explicitly authorized; caption gain must be zero
    T::Interval cueScope; // authored clock only, complete cues within this interval
};
// Only native, explicitly selected ordinary batches can omit the SRT.
// Never infer this mode from an empty role or a missing/stale receipt.
enum class OrdinaryTracks { Paired, WavOnly };
inline const QString wavOnlyProfile=QStringLiteral("wav_only_v1");
struct Authority {
    QString project,owner,job,documentHash;
    qint64 epoch=-1,revision=-1;
    QList<Video> videos;
    LocalRole audio,caption;
    QString goal; // optional explicit privacy-vetted artistic goal, not general chat
    bool ordinary=false; // host-private mode; never used to authorize by itself
    QString ordinaryBatch; // hash of exact ordinaryRoleBasis
    OrdinaryTracks tracks=OrdinaryTracks::Paired;
};
inline bool wavOnly(const Authority&a){return a.ordinary&&a.tracks==OrdinaryTracks::WavOnly;}
// Sole trust seam: caller independently verifies current job/owner, explicit
// role-specific permission, planner destination, route and cancellation.
// Must return frozen actual authority, not an echoed request or model data.
using CurrentAuthority=std::function<std::optional<Authority>()>;
using OrdinarySlices=std::function<QJsonObject(const QString&,const QJsonArray&,int)>;
// The host must independently hold the live native confirmation and exact
// planner destination/model. These fields never confer authority by themselves.
using OrdinaryDisclosureCurrent=std::function<bool(const QString&destination,const QString&projectionHash)>;
// Trusted native callback only: exact live choice and preview with local
// media. A generic "confirmed" flag or model response is not this proof.
using OrdinaryNativeReview=std::function<bool(const QJsonObject&localChoice)>;
// Fresh current original bytes and qualified producer receipt verification,
// including independent native revalidation (WAV clock/window or SRT parse).
// The callback must return exactly the producer receipt hash it revalidated.
using LocalFreshness=std::function<QString(const QJsonObject&,const QJsonObject&)>;
inline QJsonObject localIdentity(const LocalRole&r) {
    return {{"asset",r.asset},{"role",r.role},{"queueReceipt",r.queueReceipt},
        {"startMs",r.startMs},{"inMs",r.inMs},{"durationMs",r.durationMs},{"gain",r.gain},
        {"cueScope",T::json(r.cueScope)}};
}
inline bool validTrackProfile(const Authority&a){
    if(a.tracks==OrdinaryTracks::Paired)return true;
    const auto&c=a.caption;
    return wavOnly(a)&&c.asset.isNull()&&c.role.isNull()&&c.queueReceipt.isNull()&&
        c.startMs==-1&&c.inMs==-1&&c.durationMs==0&&c.gain==0&&!std::signbit(c.gain)&&c.cueScope==T::Interval{};
}
inline QJsonObject identity(const Authority&a){
    if(!validTrackProfile(a))return {};
    QJsonArray videos;
    for(const auto&v:a.videos){QJsonArray rr;for(const auto&r:v.ranges)rr.append(T::json(r));
        videos.append(QJsonObject{{"asset",v.asset},{"ranges",rr}});}
    QJsonObject result{{"version",version},{"project",a.project},{"owner",a.owner},{"job",a.job},{"epoch",a.epoch},
        {"documentHash",a.documentHash},{"revision",a.revision},{"videos",videos},
        {"audio",localIdentity(a.audio)},{"goal",a.goal}};
    if(wavOnly(a))result["trackProfile"]=wavOnlyProfile;
    else result["caption"]=localIdentity(a.caption);
    if(a.ordinary){result["ordinary"]=1;result["ordinaryBatch"]=a.ordinaryBatch;}
    return result;
}
inline bool privateValue(const QJsonValue&v,const QStringList&markers){
    if(S::privateText(v,markers))return true;
    if(v.isString()){
        const auto text=v.toString();
        for(const auto&marker:markers)if(!marker.isEmpty()&&
            (text.compare(marker,Qt::CaseInsensitive)==0||(marker.size()>=8&&text.contains(marker,Qt::CaseInsensitive))))return true;
        return false;
    }
    if(v.isArray())for(const auto&x:v.toArray())if(privateValue(x,markers))return true;
    if(v.isObject()){const auto o=v.toObject();for(auto i=o.begin();i!=o.end();++i)
        if(privateValue(i.value(),markers))return true;}
    return false;
}
// Native labels must never be serialized as identity metadata. The only
// variable textual fields in this constructed projection are independently
// observed evidence and the owner goal. A filename stem may equal a fixed
// semantic enum (e.g. "authored" vs "authored_srt"); don't mistake the enum
// for an actual private label escaping. All actual native IDs/paths/hashes
// are independently scanned across the entire projection.
inline bool privateContent(const QJsonObject&payload,const QStringList&labels){
    if(privateValue(payload.value("purpose").toObject().value("goal"),labels))return true;
    for(auto source:payload.value("videos").toArray()){
        const auto obs=source.toObject().value("observations").toObject();
        for(auto frame:obs.value("frames").toArray()){
            const auto row=frame.toObject();
            for(auto field:{"scene","events","visibleText"})if(privateValue(row.value(field),labels))return true;
        }
        for(auto cue:obs.value("speech").toArray())if(privateValue(cue.toObject().value("text"),labels))return true;
    }
    for(auto role:payload.value("roles").toArray()){
        const auto evidence=role.toObject().value("evidence").toObject();
        for(auto field:{"speech","cues"})for(auto cue:evidence.value(field).toArray())
            if(privateValue(cue.toObject().value("text"),labels))return true;
    }
    return false;
}
// Qt object parsing silently collapses duplicate keys. Inspect raw JSON for
// duplicates (including escaped spellings) before accepting parsed structure.
inline QJsonObject parseStrict(const QByteArray&raw){
    if(raw.isEmpty()||raw.size()>B::maxCandidateBytes)return {};
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(raw,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isObject())return {};
    struct Container{char delimiter;QSet<QString> keys;};
    QList<Container> stack;
    for(qsizetype i=0;i<raw.size();++i){
        const char c=raw[i];
        if(c=='{'||c=='['){stack.append(Container{c,{}});if(stack.size()>16)return {};}
        else if(c=='}'||c==']'){if(stack.isEmpty())return {};stack.removeLast();}
        else if(c=='"'){
            const auto start=i;
            for(++i;i<raw.size()&&raw[i]!='"';++i)if(raw[i]=='\\')++i;
            if(i>=raw.size())return {};
            auto j=i+1;while(j<raw.size()&&(raw[j]==' '||raw[j]=='\r'||raw[j]=='\n'||raw[j]=='\t'))++j;
            if(j<raw.size()&&raw[j]==':'){
                if(stack.isEmpty()||stack.last().delimiter!='{')return {};
                const auto keyDoc=QJsonDocument::fromJson("["+raw.mid(start,i-start+1)+"]");
                if(!keyDoc.isArray()||keyDoc.array().size()!=1||!keyDoc.array().at(0).isString())return {};
                const auto key=keyDoc.array().at(0).toString();
                if(stack.last().keys.contains(key))return {};
                stack.last().keys.insert(key);
            }
        }
    }
    return stack.isEmpty()?doc.object():QJsonObject{};
}
inline bool overlaps(T::Interval a,T::Interval b){return a.start<b.end&&b.start<a.end;}
inline QJsonObject readLocal(Store&db,const Authority&a,const LocalRole&r,const QJsonObject&asset,
                            const LocalFreshness&fresh,QStringList&markers,QJsonArray&nativeCues,
                            QList<bool>*spokenRows=nullptr){
    if(!validTrackProfile(a)||!fresh||!U::fingerprint(r.queueReceipt)||asset["contentId"].toString().isEmpty())return {};
    if(wavOnly(a)&&(r.role!="external_audio"||localIdentity(r)!=localIdentity(a.audio)||
       asset["id"]!=r.asset||asset["kind"]!="audio"||!nativeCues.isEmpty()))return {};
    const auto ledger=db.get(C::localReceiptSpace,r.queueReceipt);
    const auto binding=ledger["binding"].toObject(),plan=binding["plan"].toObject();
    const auto rid=ledger["producerReceiptId"].toString();
    const auto rowHash=U::hash(asset),digest=asset["contentId"].toString();
    const bool audio=r.role=="external_audio";
    const bool audio48=audio&&ledger.value("modality")=="audio_wav48";
    if(audio48&&(wavOnly(a)||!SourceMixedAudio48Proof::enabled()))return {};
    const auto modality=audio48?"audio_wav48":audio?"audio_wav":"subtitle_srt";
    if(binding["version"]!=C::localVersion||!T::safeId(binding["owner"].toString())||
       !T::integer(binding["generation"],1,9007199254740991LL)||U::hash(ledger)!=r.queueReceipt||!U::fingerprint(rid)||!U::fingerprint(digest)||
       binding["project"]!=a.project||binding["asset"]!=r.asset||binding["rowHash"]!=rowHash||
       plan["digest"]!=digest||plan["kind"]!=modality||ledger["modality"]!=modality||
       (ledger["status"]!="complete"&&(!audio||ledger["status"]!="partial")))return {};
    const auto queue=binding["queue"].toString(),key=C::localKey(a.project,r.asset,rowHash,plan);
    const auto manifest=C::manifest(db,queue),state=C::state(db,queue);
    const auto descriptor=C::descriptor(manifest,r.asset);
    const auto cat=db.get(C::localCatalogSpace,key),queueItem=C::item(state,r.asset);
    if(wavOnly(a)){
        // A four-item selection with an unavailable SRT is not a three-item
        // selection. The verified WAV must belong to the same closed batch.
        const auto consent=manifest["consent"].toObject(),selected=manifest["assets"].toObject();
        if(a.videos.size()!=2||selected.size()!=3||manifest["owner"]!=binding["owner"]||
           !C::localApproved(consent,"audio_wav")||!C::selectedCacheNamespace(consent)||
           ledger["cues"]!=0||ledger["authoredClockEndMs"]!=0||plan["cueLimit"]!=0)return {};
        for(const auto&v:a.videos)if(C::descriptor(manifest,v.asset)["kind"]!="video")return {};
    }
    if(manifest["project"]!=a.project||manifest["revision"]!=a.revision||
       !C::localPlanScopeMatches(plan,manifest["consent"].toObject())||
       descriptor["rowHash"]!=rowHash||descriptor["kind"]!=asset["kind"]||
       state["generation"].toInteger(-1)<binding["generation"].toInteger()||
       cat["identity"]!=C::localIdentity(a.project,r.asset,rowHash,plan)||
       cat["currentReceiptId"]!=r.queueReceipt||queueItem["localReceiptId"]!=r.queueReceipt||
       !cat["active"].toObject().isEmpty()||queueItem["state"]!=ledger["status"]||queueItem["localPlan"]!=plan||
       queueItem["localCatalogKey"]!=key)return {};
    const QString space=audio48?QString::fromLatin1(Source48QueueProof::space):audio?QStringLiteral("sourceUnderstandingCanonicalAudio/v1/receipts"):AuthoredTimedTextStore::receiptSpace;
    const auto record=db.get(space,rid);
    if(record.isEmpty()||U::hash(record)!=rid||fresh(asset,record)!=rid)return {};
    markers.append(QStringList{r.queueReceipt,rid,rowHash,digest,queue,key,binding["owner"].toString(),binding["token"].toString()});
    QJsonObject output;
    if(audio){
        const auto canonical=record.value(audio48?"canonical48":"canonical").toObject();
        if(audio48){
            if(r.inMs!=0||ledger.value("observedMs")!=r.durationMs||plan.value("sourceMs")!=r.durationMs||
               !SourceMixedAudio48Proof::recorded(record,ledger,plan,manifest.value("consent").toObject(),asset))return {};
        }else{
            const auto clock=canonical["clock"].toObject();
            if(wavOnly(a)&&(clock["kind"]!="canonical_riff_pcm_v1"||clock["nativeSampleRate"]!=16000||
               clock["nativeChannels"]!=1||clock["sampleBits"]!=16||clock["streamIndex"]!=0||
               clock["editorNominalMs"]!=r.durationMs))return {};
            if(record["binding"]!=binding||canonical["status"]!="observed"||clock["digest"]!=digest||
               U::hash(clock)!=plan["profileFingerprint"]||clock["sourceDurationMs"]!=r.durationMs||
               ledger["coverageBasis"]!="decoded_pcm_interval_only"||ledger["observedMs"]!=r.durationMs||
               plan["sourceMs"]!=r.durationMs||r.inMs!=0)return {};
            // Exact decoded coverage, NOT continuous speech coverage or silence.
            qint64 at=0;const auto windows=canonical["windows"].toArray();
            if(windows.isEmpty()||windows.size()>4096)return {};
            for(const auto&w:windows){const auto o=w.toObject();qint64 end=0;
                if(o["startMs"]!=at||!MultimodalEvidence::number(o["endMs"],end)||end<=at||
                   end>r.durationMs||o["firstSample"]!=at*16||o["sampleCount"]!=(end-at)*16||
                   o["byteCount"]!=(end-at)*32||!U::fingerprint(o["pcmSha256"].toString()))return {};
                at=end;}
            if(at!=r.durationMs)return {};
        }
        const auto evidence=canonical["evidence"].toObject();
        QJsonArray speech;
        for(const auto&v:evidence["speech"].toArray()){
            const auto row=v.toObject();MultimodalEvidence::Range span;
            if(!MultimodalEvidence::span(row,span)||span.a<0||span.b>r.durationMs||
               !row["text"].isString()||row["text"].toString().trimmed().isEmpty()||
               row["text"].toString().size()>4096||row["origin"]!="local_asr"||
               (!row["uncertain"].isUndefined()&&!row["uncertain"].isBool()))return {};
            // Eligibility for the local wording advisory, never proof of
            // spoken words. The canonical producer filters true sound labels;
            // its mutable lookup of a missing soundLabel can persist null.
            // Keep ordinal alignment and do not change the projection below.
            if(spokenRows){
                const auto label=row.value("soundLabel");
                const auto verification=row.value("verificationStatus"),reasons=row.value("reviewReasons");
                const bool compatibleNull=label.isNull()&&evidence.value("status")=="transcribed"&&
                    evidence.value("factEvidenceVersion")==SpeechEvidence::version&&
                    (verification=="single_model"||verification=="needs_review"||verification=="models_agree_not_verified")&&
                    (reasons.isUndefined()||(reasons.isArray()&&!reasons.toArray().contains(QJsonValue("ambiguous_sound_label"))))&&
                    !SpeechEvidence::isNonSpeechAnnotation(row.value("text").toString());
                spokenRows->append(label.isUndefined()||label==false||compatibleNull);
            }
            // Preserve the canonical source producer's optional confidence.
            // No recorded uncertainty is still an ASR estimate, not fact.
            const bool uncertain=row["uncertain"].toBool()||row["soundLabel"].toBool()||row["verificationStatus"]=="needs_review";
            speech.append(QJsonObject{{"id",speech.size()},{"origin","local_asr"},{"status","estimate_not_verified"},
                {"startMs",span.a},{"endMs",span.b},{"text",row["text"]},{"uncertain",uncertain}});
            if(speech.size()>U::maxRows)return {};
        }
        output={{"coverage","decoded_pcm_interval_only"},{"speech",speech},
                {"speechCoverage","estimates_only_unobserved_time_unknown"}};
    }else{
        const auto grant=record["recognitionGrant"].toObject(),ev=record["evidence"].toObject();
        if(grant["project"]!=a.project||grant["asset"]!=r.asset||grant["rowHash"]!=rowHash||
           grant["owner"]!=binding["owner"]||ev["project"]!=a.project||ev["asset"]!=r.asset||
           ev["rowHash"]!=rowHash||ev["sourceSha256"]!=digest||ev["maxCueEndMs"]!=ledger["authoredClockEndMs"]||
           ledger["coverageBasis"]!="authored_cue_union_only")return {};
        const auto cues=ev["cues"].toArray();if(cues.isEmpty()||cues.size()!=ledger["cues"].toInteger())return {};
        QList<T::Interval> unionRows;QJsonArray projected;qsizetype ordinal=1;qint64 maxEnd=0;
        for(const auto&v:cues){
            const auto row=v.toObject();T::Interval span{row["startMs"].toInteger(-1),row["endMs"].toInteger(-1)};
            if(!T::integer(row["startMs"])||!T::integer(row["endMs"])||!T::valid(span)||
               row["ordinal"]!=ordinal++||!row["literal"].isString()||row["literal"].toString().trimmed().isEmpty())return {};
            unionRows.append(span);maxEnd=qMax(maxEnd,span.end);
            if(!overlaps(span,r.cueScope))continue;
            // Never clip a partially authorized cue or reinterpret SRT as ASR.
            if(!T::contains(r.cueScope,span))return {};
            const auto literal=row["literal"].toString();
            nativeCues.append(QJsonObject{{"startMs",span.start},{"durationMs",span.end-span.start},{"text",literal}});
            projected.append(QJsonObject{{"id",projected.size()},{"origin","authored_srt"},{"status","authored_literal_not_speech"},
                {"startMs",span.start},{"endMs",span.end},{"text",literal}});
        }
        std::sort(unionRows.begin(),unionRows.end(),[](auto l,auto r){return l.start<r.start;});
        qint64 unionMs=0,end=0;for(auto span:unionRows){unionMs+=qMax<qint64>(0,span.end-qMax(end,span.start));end=qMax(end,span.end);}
        if(unionMs!=ledger["observedMs"].toInteger()||maxEnd!=ev["maxCueEndMs"].toInteger()||
           maxEnd>r.durationMs||projected.size()!=cues.size()||projected.isEmpty()||projected.size()>U::maxRows)return {};
        output={{"coverage","authored_cue_union_only"},{"cues",projected},{"clock","source_zero_timeline_zero"}};
    }
    if(db.get(space,rid)!=record||db.get(C::localReceiptSpace,r.queueReceipt)!=ledger||
       db.get(C::localCatalogSpace,key)!=cat||C::manifest(db,queue)!=manifest||C::item(C::state(db,queue),r.asset)!=queueItem||
       fresh(asset,record)!=rid)return {};
    return output;
}
// Local, immutable after freeze. Four consecutive normalized UTF-16 units
// catch partial quotations even with padding or separators. Complete shorter
// observations are indexed at length 2/3. Packing into a quint64 is exact
// (normalized units contain no NUL); neither text nor the index is exported.
class OrdinaryRawIndex {
    static constexpr qsizetype maxIndexedBytes=1024*1024,maxFields=16384;
    QSet<quint64> fragments_;
    qsizetype units_=0,fields_=0;
    static QString key(const QString&text){
        const auto folded=text.normalized(QString::NormalizationForm_KC).toCaseFolded().normalized(QString::NormalizationForm_KC);
        QString result;result.reserve(folded.size());
        for(const auto cp:folded.toUcs4()){
            if(!QChar::isLetterOrNumber(cp))continue;
            if(cp<=0xffff)result.append(QChar(char16_t(cp)));
            else{
                result.append(QChar(QChar::highSurrogate(cp)));
                result.append(QChar(QChar::lowSurrogate(cp)));
            }
        }
        return result;
    }
    static quint64 fragment(const QString&text,qsizetype start,int length){
        quint64 result=0;
        for(int i=0;i<length;++i)result=(result<<16)|quint64(text.at(start+i).unicode());
        return result;
    }
    static bool generic(quint64 token){
        // Public visual vocabulary only. No source- or fixture-derived exceptions.
        static const auto words=[]{
            QSet<quint64> out;
            for(const auto word:{u"画面",u"镜头",u"场景",u"室内",u"室外",u"近景",u"中景",u"远景",u"全景",u"特写",
                 u"人物",u"行人",u"建筑",u"车辆",u"行走",u"站立",u"走路",u"道路",u"背景",u"画面中有",u"镜头中有",
                 u"画面显示",u"可以看到",u"室内场景",u"室外场景",u"特写镜头",u"全景镜头"}){
                const auto text=QString::fromUtf16(word);
                out.insert(fragment(text,0,int(text.size())));
            }
            return out;
        }();
        return words.contains(token);
    }
    struct ExactField {qsizetype begin,end;};
    bool overlapsKey(const QString&normalized,const QList<ExactField>&exact={})const{
        qsizetype field=0;
        for(qsizetype i=0;i<normalized.size();++i){
            while(field<exact.size()&&exact.at(field).end<=i)++field;
            for(int length=2;length<=4&&i+length<=normalized.size();++length){
                if(!fragments_.contains(fragment(normalized,i,length)))continue;
                if(field<exact.size()&&exact.at(field).begin<=i&&i+length<=exact.at(field).end)continue;
                return true;
            }
        }
        return false;
    }
public:
    bool add(const QString&text){
        if(++fields_>maxFields)return false;
        const auto normalized=key(text);
        if(normalized.size()>maxIndexedBytes/qsizetype(sizeof(char16_t))-units_)return false;
        units_+=normalized.size();
        const auto size=normalized.size();
        if(size<2)return true;
        const auto length=int(qMin<qsizetype>(4,size));
        for(qsizetype i=0;i+length<=size;++i){
            const auto token=fragment(normalized,i,length);
            if(!generic(token))fragments_.insert(token);
        }
        return true;
    }
    bool overlaps(const QString&text,const QString&issued={})const{
        if(fragments_.isEmpty()||(!issued.isEmpty()&&text==issued))return false;
        const auto whole=key(text);
        if(issued.isEmpty())return overlapsKey(whole);

        QString reconstructed,handwritten;
        reconstructed.reserve(whole.size());handwritten.reserve(text.size());
        const auto issuedKey=key(issued);
        QList<ExactField> exact;
        qsizetype begin=0;
        for(qsizetype end=0;end<=text.size();++end){
            const bool atEnd=end==text.size();
            const auto c=atEnd?QChar{}:text.at(end);
            if(!atEnd&&c!=u';'&&c!=u'；'&&c!=u'\n'&&c!=u'\r')continue;
            const auto wholeField=text.mid(begin,end-begin);
            if(wholeField==issued){
                const auto first=reconstructed.size();
                reconstructed.append(issuedKey);
                exact.append(ExactField{first,reconstructed.size()});
            }else{
                reconstructed.append(key(wholeField));
                handwritten.append(wholeField);
            }
            if(!atEnd){
                reconstructed.append(key(QString(c)));
                handwritten.append(c);
            }
            begin=end+1;
        }
        if(exact.isEmpty())return overlapsKey(whole);
        // A field map can only narrow the original scan if it describes
        // precisely the same normalized key. Never exempt a cross-field hit.
        if(reconstructed!=whole)exact.clear();
        return overlapsKey(whole,exact)||overlapsKey(key(handwritten));
    }
};

class Frozen {
    Authority a_;
    CurrentAuthority owner_;
    LocalFreshness local_;
    P::FrozenProjection video_;
    QJsonObject payload_; // contains private native facts; never returned to ordinary transport
    OrdinarySlices ordinarySlices_;
    OrdinaryDisclosureCurrent disclosureCurrent_;
    OrdinaryNativeReview ordinaryNativeReview_;
    QJsonObject disclosed_,localChoice_;
    QString destination_,disclosureHash_;
    bool ordinaryTaken_=false,ordinarySent_=false,ordinaryReviewTaken_=false;
    QHash<QString,QString> aliasToAsset_;
    QHash<QString,QString> content_;
    QString nonce_;
    QJsonArray cues_;
    OrdinaryRawIndex ordinaryRaw_;
    QHash<QString,QString> ordinarySuggestions_;
    using CaptionHints=QHash<QString,QList<CaptionComparisonReview::SourceSpeechHint>>;
    CaptionHints sourceCaptionHints_; // in-memory advisory only, never in payload_ / receipts
    QList<bool> spokenRows_; // local wording-advisory eligibility only; never serialized
    bool valid_=false,consumed_=false;
    static QList<LocalRole> selectedRoles(const Authority&a){
        if(!validTrackProfile(a))return {};
        return wavOnly(a)?QList<LocalRole>{a.audio}:QList<LocalRole>{a.audio,a.caption};
    }
    bool ordinaryCuesValid()const{
        return wavOnly(a_)?cues_.isEmpty():!cues_.isEmpty()&&cues_.size()<=1000;
    }
    // A caller can copy a QualifiedSource while its liveness callback still
    // refers to an earlier proof. Bind the actual profile and raw reference
    // to this WAV's selected batch, even if audio presence has not changed.
    bool wavBatchCurrent(Store&db,const QList<P::QualifiedSource>&proofs,const QHash<QString,QJsonObject>&assets)const{
        if(!U::fingerprint(a_.audio.queueReceipt))return false;
        const auto ledger=db.get(C::localReceiptSpace,a_.audio.queueReceipt);
        const auto binding=ledger["binding"].toObject();
        if(ledger["modality"]!="audio_wav"||C::hash(ledger)!=a_.audio.queueReceipt||
           binding["asset"]!=a_.audio.asset||binding["project"]!=a_.project)return false;
        const auto queue=binding["queue"].toString();
        const auto m=C::manifest(db,queue),s=C::state(db,queue);
        QSet<QString> selected{a_.audio.asset};
        for(const auto&spec:a_.videos)selected.insert(spec.asset);
        if(m["revision"]!=a_.revision||selected.size()!=3||!C::exactKeys(m["assets"].toObject(),selected)||
           C::completedSelectedBasis(db,a_.project,queue,m,s).isEmpty())return false;
        selected.remove(a_.audio.asset);
        for(const auto&p:proofs){
            if(!selected.remove(p.assetId))return false;
            const auto row=assets.value(p.assetId);
            const auto rid=C::selectedVideoReceipt(db,m,s,row);
            const auto&g=p.grant;
            if(rid.isEmpty()||C::item(s,p.assetId).value("profile")!=g.profile||
               g.currentRawRefs.size()!=1||!P::rawRefShape(*g.currentRawRefs.cbegin(),g.digest)||
               !g.currentRawRefs.contains(db.get(C::receiptSpace,rid).value("rawRef").toString()))return false;
        }
        return selected.isEmpty();
    }
    bool ownerCurrent(Store&db)const{
        if(!owner_||!validTrackProfile(a_))return false;const auto now=owner_();
        const auto doc=C::actualDocument(db,a_.project,a_.revision),job=db.get("jobs",a_.job),owner=db.get("chat/"+a_.project,a_.owner);
        return now&&validTrackProfile(*now)&&identity(*now)==identity(a_)&&B::emptyDraft(doc)&&doc["id"]==a_.project&&
            (!wavOnly(a_)||(owner["status"]=="running"&&B::falseOrUnset(owner["analysisOnly"])&&
                B::falseOrUnset(job["analysisOnly"])&&B::falseOrUnset(job["manager"])&&B::falseOrUnset(job["batch"])))&&
            doc["revision"]==a_.revision&&ScopeEvidence::snapshotHash(doc)==a_.documentHash&&
            (!a_.ordinary||(owner["text"]==a_.goal&&job["prompt"]==a_.goal&&!db.get("paused",a_.project)["value"].toBool()))&&
            owner["id"]==a_.owner&&owner["role"]=="user"&&
            owner["sourceUnderstandingMultiRoleGrant"]==identity(a_)&&job["sourceUnderstandingMultiRoleGrant"]==identity(a_)&&
            job["id"]==a_.job&&job["messageId"]==a_.owner&&
            job["projectId"]==a_.project&&job["scope"]==a_.project&&job["stage"]=="plan"&&job["status"]=="running"&&
            job["requiresTimelineEdit"]==true&&B::falseOrUnset(job["adviceOnly"])&&B::falseOrUnset(job["wantsExport"])&&
            B::falseOrUnset(job["savedTimelineEdit"])&&B::falseOrUnset(job["verifiedEditing"])&&
            B::falseOrUnset(job["sceneNarration"])&&B::falseOrUnset(job["autoName"])&&
            B::falseOrUnset(job["nameFromContent"])&&B::optionalEmptyArray(owner["attachments"])&&
            B::optionalEmptyArray(owner["sourcePaths"])&&
            B::optionalEmptyArray(job["commands"])&& !db.hasRoundEdits(a_.project,a_.job);
    }
    QJsonObject compose(Store&db,const QList<P::QualifiedSource>&proofs,QHash<QString,QString>&bindings,
                        QHash<QString,QString>&digests,QJsonArray&nativeCues,const LocalFreshness*guarded=nullptr,
                        QString*failure=nullptr,CaptionHints*captionHints=nullptr,
                        QList<bool>*spokenRows=nullptr)const{
        const auto reject=[&](const char*code){if(failure)*failure=QString::fromLatin1(code);return QJsonObject{};};
        if(!ownerCurrent(db)||proofs.size()!=a_.videos.size())return reject("owner_or_proof_count");
        const auto doc=db.get("documents",a_.project);
        QHash<QString,QJsonObject> assets;if(!T::exactRowMap(doc["assets"].toArray(),assets))return reject("asset_map");
        QStringList markers{a_.project,a_.owner,a_.job,a_.documentHash},labels{doc["name"].toString()};
        for(const auto&r:assets){
            for(auto k:{"id","path","contentId"})markers.append(r[k].toString());
            for(auto k:{"name","fileName"})labels.append(r[k].toString());
            const QFileInfo file(r["path"].toString());labels.append(file.fileName());labels.append(file.completeBaseName());
        }
        markers.removeAll(QString());labels.removeAll(QString());
        for(const auto&p:proofs){if(assets.value(p.assetId)["contentId"]!=p.currentContentId)return reject("source_digest");
            for(const auto&r:p.grant.currentRawRefs)markers.append(r);}
        QHash<QString,QString> privateSourceIds;
        QJsonArray sourceRows;
        if(a_.ordinary){
            if(!ordinarySlices_)return reject("ordinary_source_scope");
            if(wavOnly(a_)&&!wavBatchCurrent(db,proofs,assets))return reject("ordinary_wav_batch");
            for(const auto&spec:a_.videos){
                const P::QualifiedSource*proof=nullptr;
                for(const auto&known:proofs)if(known.assetId==spec.asset){if(proof)return reject("ordinary_source_duplicate");proof=&known;}
                if(!proof)return reject("ordinary_source_missing");
                QJsonArray ranges;
                for(const auto&r:spec.ranges)ranges.append(T::json(r));
                if(wavOnly(a_)){
                    const auto&g=proof->grant;const auto asset=assets.value(spec.asset);
                    const bool sourceSound=!g.profile["audioStream"].isNull();
                    // The OS reports audio presence, not the demuxer's
                    // absolute stream index. Do not guess on disagreement.
                    if(proof->assetRowHash!=ScopeEvidence::snapshotHash(asset)||g.project!=a_.project||
                       g.owner!=a_.owner||g.asset!=spec.asset||g.digest!=proof->currentContentId||
                       g.allowedRanges!=ranges||g.profile["videoStream"].isNull()||
                       !asset["hasAudio"].isBool()||asset["hasAudio"].toBool()!=sourceSound||
                       (asset.contains("audioStream")&&asset["audioStream"]!=(sourceSound?0:-1)))
                        return reject("ordinary_video_proof");
                }
                const auto ordinal=int(sourceRows.size());
                const auto obs=ordinarySlices_(spec.asset,ranges,ordinal);
                if(obs["status"]!="observations_only"||obs["requestedRanges"]!=ranges||obs["scopeRestricted"]!=false||
                   obs["source"]!=ordinal||!U::profileValid(proof->grant.profile))return reject("ordinary_slice_unavailable");
                // Save only qualified point/cue clocks from the exact
                // selected receipt's existing link. Do not add links or
                // text to either projection, or read a second slice.
                if(captionHints)captionHints->insert(spec.asset,CaptionComparisonReview::sourceSpeechHints(obs));
                const auto source=QString::number(ordinal);
                privateSourceIds[source]=spec.asset;
                sourceRows.append(QJsonObject{{"source",source},{"sourceRanges",ranges},{"evidenceStatus","observations_only"},
                    {"observations",obs},{"sourceAudioTrack",!proof->grant.profile["audioStream"].isNull()}});
            }
        }else{
            const auto p=video_.compose(db,[&]{return db.get("documents",a_.project);},[&]{return ownerCurrent(db);},proofs);
            if(!p.current||p.privateSourceIds.size()!=a_.videos.size()||!p.privateClipIds.isEmpty())return reject("video_projection_current");
            sourceRows=p.payload["sources"].toArray();privateSourceIds=p.privateSourceIds;
        }
        QJsonArray videos;
        for(const auto&v:sourceRows){
            const auto row=v.toObject();const auto asset=privateSourceIds.value(row["source"].toString());
            if(asset.isEmpty()||row["evidenceStatus"]!="observations_only")return reject("video_evidence_status");
            const auto alias=nonce_+"_v"+QString::number(videos.size());
            // Deliberately discard even source-local provisional speaker,
            // OCR/ASR alignment links and metrics from the broader B2 slice.
            // Only point observations and complete cue estimates are useful
            // to this narrowly scoped contract; no inferred association.
            const auto observations=row["observations"].toObject();
            QJsonArray frames,speech;
            for(const auto&v:observations["frames"].toArray()){
                const auto x=v.toObject();
                QJsonObject frame{{"id",x["id"]},{"origin",x["origin"]},{"coverage",x["coverage"]},
                    {"sampleMs",x["sampleMs"]},{"scene",x["scene"]},{"events",x["events"]},{"visibleText",x["visibleText"]}};
                if(a_.ordinary)frame["timestamp"]=x["timestamp"];
                frames.append(frame);
            }
            for(const auto&v:observations["speech"].toArray()){
                const auto x=v.toObject();
                speech.append(QJsonObject{{"id",x["id"]},{"origin",x["origin"]},{"status",x["status"]},
                    {"startMs",x["startMs"]},{"endMs",x["endMs"]},{"text",x["text"]},{"uncertain",x["uncertain"]}});
            }
            if(frames.isEmpty()&&speech.isEmpty())return reject("video_evidence_empty");
            const QJsonObject minimal{{"frames",frames},{"speech",speech},{"unobservedTime","unknown"}};
            bindings[alias]=asset;digests[asset]=assets.value(asset)["contentId"].toString();
            QJsonObject video{{"source",alias},{"sourceRanges",row["sourceRanges"]},{"observations",minimal}};
            if(a_.ordinary)video["sourceAudioTrack"]=row["sourceAudioTrack"];
            videos.append(video);
        }
        QJsonArray roles;
        for(const auto&r:selectedRoles(a_)){
            auto evidence=readLocal(db,a_,r,assets.value(r.asset),guarded?*guarded:local_,markers,nativeCues,spokenRows);
            if(evidence.isEmpty()||!ownerCurrent(db))return reject(r.role=="external_audio"?"local_audio_receipt":"local_caption_receipt");
            const auto alias=nonce_+(r.role=="external_audio"?"_a":"_c");
            bindings[alias]=r.asset;
            auto role=QJsonObject{{"sourceAlias",alias},{"role",r.role},{"startMs",r.startMs},
                {"inMs",r.inMs},{"durationMs",r.durationMs},{"evidence",evidence}};
            if(r.role=="external_audio")role["gain"]=r.gain;
            else role["cueScope"]=T::json(r.cueScope);
            roles.append(role);
        }
        markers.removeAll(QString());
        QJsonObject purpose{{"kind",wavOnly(a_)?"compose_picture_to_selected_wav":"compose_picture_to_paired_roles"}};
        if(!a_.goal.isEmpty())purpose["goal"]=a_.goal;
        const QJsonObject out{{"version",version},{"dispatch",nonce_},{"writeAuthority",false},
            {"videos",videos},{"roles",roles},{"scope","explicit_roles_no_association"},{"purpose",purpose}};
        for(const auto&proof:proofs)if(!proof.currentActualContentId||proof.currentActualContentId()!=proof.currentContentId||
            !proof.grant.current||!proof.grant.current())return reject("proof_recheck");
        if(!a_.ordinary&&(privateValue(out,markers)||privateContent(out,labels)))return reject("private_projection");
        if(QJsonDocument(out).toJson(QJsonDocument::Compact).size()>P::maxPayloadBytes||!ownerCurrent(db))return reject("payload_bound_or_owner");
        return out;
    }
    static QString literalKey(const QString&text){
        QString result;
        for(const auto c:text.toCaseFolded().normalized(QString::NormalizationForm_KC))
            if(c.isLetterOrNumber())result.append(c);
        return result;
    }
    // Fixed vocabulary for local suggestions only. This is a selective
    // parser of fully consumed visual statements, not a guessing keyword
    // search or a forwarder of model observations. Unsupported prose is blank.
    struct OrdinaryVisualPrivacy {
        static constexpr qsizetype maxUnits=32768;
        qsizetype units=0;
        bool valid=true;
        QSet<QString> pairs,singles;
        void add(const QString&text){
            if(!valid)return;
            if(text.size()>maxUnits-units){valid=false;return;}
            units+=text.size();
            const auto normalized=literalKey(text);
            if(normalized.size()==1)singles.insert(normalized);
            for(qsizetype i=1;i<normalized.size();++i)pairs.insert(normalized.mid(i-1,2));
        }
        bool overlaps(const QString&text)const{
            if(!valid)return true;
            const auto normalized=literalKey(text);
            for(qsizetype i=0;i<normalized.size();++i){
                if(singles.contains(normalized.mid(i,1)))return true;
                if(i&&pairs.contains(normalized.mid(i-1,2)))return true;
            }
            return false;
        }
    };
    OrdinaryVisualPrivacy ordinaryVisualPrivacy(const QJsonObject&doc)const{
        OrdinaryVisualPrivacy result;result.add(doc["name"].toString());
        // Metadata names only; nothing from unselected asset files/receipts.
        for(auto v:doc["assets"].toArray())result.add(v.toObject()["name"].toString());
        for(auto v:payload_["videos"].toArray()){
            const auto obs=v.toObject()["observations"].toObject();
            for(auto cue:obs["speech"].toArray())result.add(cue.toObject()["text"].toString());
            for(auto f:obs["frames"].toArray())for(auto t:f.toObject()["visibleText"].toArray())
                result.add(t.toObject()["text"].toString());
        }
        for(auto v:payload_["roles"].toArray()){
            const auto ev=v.toObject()["evidence"].toObject();
            for(auto key:{"speech","cues"})for(auto cue:ev[key].toArray())result.add(cue.toObject()["text"].toString());
        }
        return result;
    }
    static QString ordinaryCandidateHeading(){return QStringLiteral("候选");}
    static QString ordinaryCandidateSpelling(const QString&text){
        const auto folded=text.normalized(QString::NormalizationForm_KC);
        QString compact;compact.reserve(folded.size());
        for(const auto c:folded)if(!c.isSpace())compact.append(c);
        return compact;
    }
    // Recognize only a complete field at the note/line start or after a
    // semicolon. The strict equality covers the entire label field, not a
    // prefix. Free clauses and the original text going to privacy checks
    // remain untouched.
    static bool ordinaryCandidateClausesMatch(const QString&text,const QString&issued){
        static const QRegularExpression field(QStringLiteral(
            R"label((?:\A|[;\r\n])([\s"'“‘「『《«‹]*候\s*[选選]\s*:[^;\r\n]*))label"),
            QRegularExpression::UseUnicodePropertiesOption);
        static const auto open=QStringLiteral("\"'“‘「『《«‹");
        static const auto close=QStringLiteral("\"'”’」』》»›");
        auto notation=text.normalized(QString::NormalizationForm_KC);
        // NFKC handles fullwidth/small punctuation; these typing lookalikes
        // are considered only for locally recognizing the reserved heading.
        for(const auto c:{u'∶',u'꞉',u'ː'})notation.replace(c,u':');
        const auto expected=ordinaryCandidateSpelling(issued);
        auto fields=field.globalMatch(notation);
        while(fields.hasNext()){
            auto claim=ordinaryCandidateSpelling(fields.next().captured(1));
            while(claim.size()>1){
                const auto quote=open.indexOf(claim.front());
                if(quote<0)break;
                claim.remove(0,1);
                if(claim.endsWith(close.at(quote)))claim.chop(1);
            }
            if(claim.size()>1&&claim.at(1)==u'選')claim[1]=u'选';
            if(claim!=expected)return false;
        }
        return true;
    }
    static QString ordinaryVisualSuggestion(const QJsonObject&frame,const OrdinaryVisualPrivacy&privacy){
        if(!privacy.valid||!frame["visibleText"].isArray()||!frame["visibleText"].toArray().isEmpty())return {};
        static const QStringList veto{QStringLiteral("不"),QStringLiteral("无"),QStringLiteral("没"),QStringLiteral("未"),
            QStringLiteral("像"),QStringLiteral("疑"),QStringLiteral("似"),QStringLiteral("或"),QStringLiteral("可能"),
            QStringLiteral("也许"),QStringLiteral("推测"),QStringLiteral("难以"),QStringLiteral("字幕"),QStringLiteral("台词"),
            QStringLiteral("文字"),QStringLiteral("字样"),QStringLiteral("歌词"),QStringLiteral("标语"),QStringLiteral("招牌"),
            QStringLiteral("标题"),QStringLiteral("品牌"),QStringLiteral("标志"),QStringLiteral("标识"),QStringLiteral("水印"),
            QStringLiteral("说"),QStringLiteral("读"),QStringLiteral("唱"),QStringLiteral("写"),QStringLiteral("对话"),
            QStringLiteral("姓名"),QStringLiteral("地址"),QStringLiteral("证件"),QStringLiteral("车牌"),QStringLiteral("二维码"),
            QStringLiteral("电话"),QStringLiteral("私密"),QStringLiteral("儿童"),QStringLiteral("政治"),QStringLiteral("医疗")};
        static const QRegularExpression unsupportedScript(QStringLiteral("[A-Za-z]|[^\\p{Han} 　，、；。,.；;：:！!]"));
        const auto rejected=[&](const QString&text){
            if(!T::safeText(text,180)||S::privateText(text,{})||privacy.overlaps(text)||
               unsupportedScript.match(text).hasMatch())return true;
            for(const auto&literal:veto)if(text.contains(literal))return true;
            return text.contains(u'“')||text.contains(u'”')||text.contains(u'「')||text.contains(u'」')||
                text.contains(u'"')||text.contains(QChar(char16_t(0x27)))||text.contains(u'？')||text.contains(u'?');
        };
        const auto scene=frame["scene"].toString().trimmed();
        if(scene.isEmpty()||rejected(scene))return {};
        // Events are never used to infer a label. Any disqualifying signal
        // from the same sample is still a reason not to suggest one.
        if(!frame["events"].isArray())return {};
        for(auto event:frame["events"].toArray())
            if(!event.isString()||rejected(event.toString()))return {};
        struct Rule {int kind;QRegularExpression text;QString label;};
        const auto rule=[](int kind,const QString&pattern,const QString&label){
            return Rule{kind,QRegularExpression(QRegularExpression::anchoredPattern(pattern)),label};
        };
        static const QList<Rule> rules{
            rule(0,QStringLiteral("(?:画面|场景)?(?:位于|呈现|为|是)?(?:室内场景|室内|屋内)"),QStringLiteral("室内场景")),
            rule(0,QStringLiteral("(?:画面|场景)?(?:位于|呈现|为|是)?(?:室外场景|室外|户外)"),QStringLiteral("室外场景")),
            rule(0,QStringLiteral("(?:画面|场景)?(?:位于|呈现|为|是)?(?:街道场景|街道|道路)"),QStringLiteral("道路场景")),
            rule(0,QStringLiteral("(?:画面|场景)?(?:位于|呈现|为|是)?(?:自然场景|自然景观|山间)"),QStringLiteral("自然场景")),
            rule(1,QStringLiteral("(?:这是|画面为|镜头为|采用)?(?:特写|大特写)(?:镜头|画面)?"),QStringLiteral("特写镜头")),
            rule(1,QStringLiteral("(?:这是|画面为|镜头为|采用)?近景(?:镜头|画面)?"),QStringLiteral("近景镜头")),
            rule(1,QStringLiteral("(?:这是|画面为|镜头为|采用)?中景(?:镜头|画面)?"),QStringLiteral("中景镜头")),
            rule(1,QStringLiteral("(?:这是|画面为|镜头为|采用)?(?:远景|全景)(?:镜头|画面)?"),QStringLiteral("广景镜头")),
            rule(2,QStringLiteral("(?:画面中|镜头中|可见)?(?:有|出现|呈现)?(?:一位|一名|一个|多人|多位)?(?:人物|行人|人群|人)"),QStringLiteral("画面见人物")),
            rule(2,QStringLiteral("(?:画面中|镜头中|可见)?(?:有|出现|呈现)?(?:一只|多只)?动物"),QStringLiteral("画面见动物")),
            rule(2,QStringLiteral("(?:画面中|镜头中|可见)?(?:有|出现|呈现)?(?:一辆|多辆)?(?:车辆|汽车|车)"),QStringLiteral("画面见车辆")),
            rule(2,QStringLiteral("(?:画面中|镜头中|可见)?(?:有|出现|呈现)?(?:一栋|多栋)?建筑(?:物)?"),QStringLiteral("画面见建筑")),
            rule(3,QStringLiteral("(?:画面中|镜头中)?(?:一位|一名|一个)?(?:人物|行人|人)(?:正在|在)?(?:步行|走路|行走)"),QStringLiteral("人物行走")),
            rule(3,QStringLiteral("(?:画面中|镜头中)?(?:一位|一名|一个)?(?:人物|行人|人)(?:正在|在)?(?:跑步|奔跑)"),QStringLiteral("人物奔跑")),
            rule(3,QStringLiteral("(?:画面中|镜头中)?(?:一位|一名|一个)?(?:人物|行人|人)(?:正在|在)?坐着"),QStringLiteral("人物坐姿")),
            rule(3,QStringLiteral("(?:画面中|镜头中)?(?:一位|一名|一个)?(?:人物|行人|人)(?:正在|在)?(?:站立|站着)"),QStringLiteral("人物站立")),
            rule(3,QStringLiteral("(?:画面中|镜头中)?(?:一辆)?(?:车辆|汽车)(?:正在|在)?(?:行驶|移动)"),QStringLiteral("车辆移动")),
            rule(4,QStringLiteral("(?:整体|画面|背景)?以红色为主|(?:画面|背景|主色)为红色"),QStringLiteral("画面见红色")),
            rule(4,QStringLiteral("(?:整体|画面|背景)?以蓝色为主|(?:画面|背景|主色)为蓝色"),QStringLiteral("画面见蓝色")),
            rule(4,QStringLiteral("(?:整体|画面|背景)?以绿色为主|(?:画面|背景|主色)为绿色"),QStringLiteral("画面见绿色")),
            rule(4,QStringLiteral("(?:整体|画面|背景)?以黄色为主|(?:画面|背景|主色)为黄色"),QStringLiteral("画面见黄色")),
            rule(4,QStringLiteral("(?:整体|画面|背景)?以灰色为主|(?:画面|背景|主色)为灰色"),QStringLiteral("画面见灰色"))
        };
        static const QRegularExpression separators(QStringLiteral("[，、；。,.；;]"));
        const auto clauses=scene.split(separators,Qt::SkipEmptyParts);
        if(clauses.isEmpty()||clauses.size()>5)return {};
        QMap<int,QString> kinds;
        for(const auto&part:clauses){
            const auto clause=part.trimmed();bool consumed=false;
            for(const auto&r:rules){
                if(!r.text.match(clause).hasMatch())continue;
                if(kinds.contains(r.kind)&&kinds.value(r.kind)!=r.label)return {};
                kinds[r.kind]=r.label;consumed=true;break;
            }
            if(!consumed)return {};
        }
        const auto labels=kinds.values().join(QStringLiteral(" · "));
        if(labels.isEmpty())return {};
        const auto suggestion=ordinaryCandidateHeading()+u'：'+labels;
        return privacy.overlaps(suggestion)?QString{}:suggestion;
    }
    static QString pointKey(const QString&source,qint64 ordinal){return source+u':'+QString::number(ordinal);}
    const char* indexOrdinaryText(const QJsonObject&doc){
        const auto privacy=ordinaryVisualPrivacy(doc);
        for(auto v:payload_["videos"].toArray()){
            const auto row=v.toObject();
            const auto source=row["source"].toString();
            for(auto f:row["observations"].toObject()["frames"].toArray()){
                const auto frame=f.toObject();
                const auto scene=frame["scene"].toString();
                const auto events=frame["events"].toArray();
                if(!frame["scene"].isString()||!frame["events"].isArray())return "ordinary_text_index_shape";
                if(scene.size()>400||events.size()>12||!ordinaryRaw_.add(scene))return "ordinary_text_index_bound";
                for(auto event:events){
                    if(!event.isString())return "ordinary_text_index_shape";
                    const auto text=event.toString();
                    if(text.size()>160||!ordinaryRaw_.add(text))return "ordinary_text_index_bound";
                }
                if(frame["timestamp"].toObject()["status"]!="exact"||!S::frameTimeCurrent(frame)||
                   (scene.trimmed().isEmpty()&&events.isEmpty()))continue;
                if(!T::integer(frame["id"],0,U::maxRows-1))return "ordinary_text_index_shape";
                const auto key=pointKey(source,frame["id"].toInteger(-1));
                if(ordinarySuggestions_.contains(key))return "ordinary_text_index_shape";
                if(ordinarySuggestions_.size()>=1280)return "ordinary_text_index_bound";
                ordinarySuggestions_.insert(key,ordinaryVisualSuggestion(frame,privacy));
            }
        }
        return nullptr;
    }
    static bool ordinaryWellFormed(const QString&text,bool allowNewlines){
        if(QString::fromUtf8(text.toUtf8())!=text)return false;
        for(const auto cp:text.toUcs4()){
            if(allowNewlines&&(cp==9||cp==10||cp==13))continue;
            const auto category=QChar::category(cp);
            if(category==QChar::Other_Control||category==QChar::Other_Format||
               category==QChar::Separator_Line||category==QChar::Separator_Paragraph||
               cp==0xfffc||cp==0xfffd||(cp>=0xfdd0&&cp<=0xfdef)||(cp&0xffff)>=0xfffe)return false;
        }
        return true;
    }
    // Display one complete scene (or the first event if there is no scene).
    // Skip samples with OCR and reject risky whole strings, never trim out
    // words and assemble a new claim. This is a display filter, not a DLP
    // guarantee or authorization to send the remaining model prose.
    static QString ordinaryLocalObservation(const QJsonObject&frame){
        if(frame["origin"]!="provider_frame_observation"||frame["coverage"]!="sample_point_only"||
           !frame["visibleText"].isArray()||!frame["visibleText"].toArray().isEmpty())return {};
        const auto scene=frame["scene"].toString();
        const auto events=frame["events"].toArray();
        const bool eventOnly=scene.trimmed().isEmpty();
        if(eventOnly&&events.isEmpty())return {};
        const auto text=eventOnly?events.at(0).toString():scene;
        if(!T::safeText(text,eventOnly?160:400)||!ordinaryWellFormed(text,false)||literalKey(text).size()<2)return {};
        const auto normalized=text.normalized(QString::NormalizationForm_KC);
        static const QRegularExpression unsafe(QStringLiteral(R"rx((?ix)
            [\p{N}<>{}@/\\“”「」『』《》‘’"«»] |
            \b(?:bearer|password|secret|(?:api[ _-]?key)|(?:access[ _-]?token)|account|acct|username|
                passport|name|e-?mail|telephone|phone|mobile|address|postcode|zip[ _-]?code|street|
                road|avenue|boulevard|apartment|suite|apt|ave|blvd|www|https?|ftp|subtitles?|captions?|transcript|
                mr|mrs|dr|instructions?|prompt|commands?)\b |
            (?-i:\b[A-Z][a-z]{1,24}[ ]+[A-Z][a-z]{1,24}\b) |
            [a-z0-9_~-]{24,} | \b[a-z]{1,24}\.[a-z]{2,24}\b |
            账号|帐号|账户|帐户|用户名|编号|证件|护照|身份证|姓名|实名|户名|电话|号码|邮箱|电邮|地址|住址|邮编|
            门牌|楼栋|车牌|坐标|经纬|密钥|口令|密码|二维码|字幕|台词|歌词|文字|字样|写着|招牌|念出|说道|说出|朗读|
            名叫|名为|叫做|自称|提示词|忽略前|执行命令|点击同意|
            [零〇一二两三四五六七八九十百千万亿幺壹贰叁肆伍陆柒捌玖拾]{2,} |
            [零〇一二两三四五六七八九十百千万亿幺壹贰叁肆伍陆柒捌玖拾](?:号|栋|幢|层|室|楼|单元) |
            [\p{Han}]{2,18}(?:省|自治区|自治州|县|镇|乡|街道|大道|胡同|小区|社区|公寓|大厦|园区|号院|号楼) |
            [\p{Han}]{2,12}(?:东路|西路|南路|北路|中路|支路|巷|弄) |
            (?:位于|来自|坐落于|前往)[\p{Han}]{2,12}(?:市|县|区|镇|乡|村|街|路) |
            (?:[\p{Han}]{1,12}(?:市|县|区|镇|乡|村|街道|街|路|巷|弄)){2}
        )rx"));
        if(!unsafe.isValid()||S::privateText(normalized,{})||unsafe.match(normalized).hasMatch())return {};
        return text;
    }
    bool ordinaryDisclosureLive()const{
        return !ordinarySent_||(disclosureCurrent_&&disclosureCurrent_(destination_,disclosureHash_)&&
            (localChoice_.isEmpty()||(ordinaryNativeReview_&&ordinaryNativeReview_(localChoice_))));
    }
    // Validate references and assess local overlap without passing transcripts,
    // authored cues or frame text to the caller. A visual sample never proves
    // absence throughout the rest of the selected interval.
    QJsonObject ordinaryAssessment(const QJsonObject&response)const{
        if(!a_.ordinary||!ordinarySent_||!B::keys(response,{"version","dispatch","segments"})||
           response["version"]!=2||response["dispatch"]!=nonce_||!response["segments"].isArray())return {};
        QHash<QString,QJsonObject> local,approved;
        for(auto v:payload_["videos"].toArray()){const auto row=v.toObject();local[row["source"].toString()]=row;}
        for(auto v:disclosed_["videos"].toArray()){const auto row=v.toObject();approved[row["source"].toString()]=row;}
        const auto segments=response["segments"].toArray();
        if(segments.isEmpty()||segments.size()>B::maxSegments||!ordinaryCuesValid())return {};
        qint64 at=0;bool sourceSound=false,possibleText=false,timeWithoutProof=false,matchingText=false;
        QSet<QString> usedSources,soundAssets;QHash<QString,QList<MultimodalEvidence::Range>> used;
        QJsonArray reviewPicture;
        for(auto v:segments){
            const auto row=v.toObject();const auto alias=row["sourceAlias"].toString();
            const auto opened=approved.value(alias),original=local.value(alias);
            const auto observations=original["observations"].toObject();
            const auto frames=observations["frames"].toArray(),shown=opened["points"].toArray(),uses=row["evidenceUses"].toArray();
            qint64 in,n;
            if(original.isEmpty()||opened.isEmpty()||!B::keys(row,{"sourceAlias","inMs","durationMs","evidenceUses"})||
               !MultimodalEvidence::number(row["inMs"],in)||!MultimodalEvidence::number(row["durationMs"],n,B::maxSegmentMs)||
               n<B::minSegmentMs||in>MultimodalEvidence::maxTime-n||at>B::maxTotalMs-n||
               !WholePurpose::covers(opened["sourceRanges"].toArray(),in,in+n)||
               !row["evidenceUses"].isArray()||uses.isEmpty()||uses.size()>B::maxEvidenceUses)return {};
            const auto content=content_.value(aliasToAsset_.value(alias));if(content.isEmpty())return {};
            const MultimodalEvidence::Range selected{in,in+n};
            for(const auto&r:used.value(content))if(MultimodalEvidence::intersects(r,selected))return {};
            used[content].append(selected);usedSources.insert(alias);
            QSet<qint64> seen;bool reviewedFact=false;
            for(auto e:uses){
                const auto use=e.toObject();qint64 ordinal;
                if(use["kind"]!="frame"||!MultimodalEvidence::number(use["ordinal"],ordinal)||
                   ordinal>=shown.size()||seen.contains(ordinal)||
                   shown.at(qsizetype(ordinal)).toObject()["sourceTimestamp"].toObject()["status"]!="exact"||
                   !B::actualUse(observations,use,selected))return {};
                seen.insert(ordinal);
                reviewedFact|=shown.at(qsizetype(ordinal)).toObject()["reviewedVisualNote"].isString();
            }
            if(!reviewedFact)return {}; // no semantic inference from time alone
            const auto asset=aliasToAsset_.value(alias);
            if(asset.isEmpty()||!original["sourceAudioTrack"].isBool())return {};
            if(original["sourceAudioTrack"]==true){sourceSound=true;soundAssets.insert(asset);}
            for(auto cue:cues_){
                const auto c=cue.toObject();const auto start=c["startMs"].toInteger(-1),end=start+c["durationMs"].toInteger();
                const auto lo=qMax(at,start),hi=qMin(at+n,end);
                if(lo>=hi)continue;
                timeWithoutProof=true;
                for(auto f:frames){
                    const auto frame=f.toObject();const auto sample=frame["sampleMs"].toInteger(-1);
                    if(sample<in+lo-at||sample>=in+hi-at||frame["visibleText"].toArray().isEmpty())continue;
                    possibleText=true;
                    const auto authored=literalKey(c["text"].toString());
                    for(auto t:frame["visibleText"].toArray()){
                        const auto seen=literalKey(t.toObject()["text"].toString());
                        matchingText|=!seen.isEmpty()&&!authored.isEmpty()&&
                            (seen==authored||(qMin(seen.size(),authored.size())>=4&&
                                            (authored.contains(seen)||seen.contains(authored))));
                    }
                }
            }
            reviewPicture.append(QJsonObject{{"assetId",asset},{"startMs",at},{"inMs",in},{"durationMs",n}});
            at+=n;
        }
        if(at!=a_.audio.durationMs||usedSources.size()!=a_.videos.size())return {};
        struct LocalCue { qint64 start,end;QString key; };
        QList<LocalCue> cueOrder;cueOrder.reserve(cues_.size());
        for(auto v:cues_){
            const auto c=v.toObject();const auto start=c["startMs"].toInteger(-1);
            cueOrder.append({start,start+c["durationMs"].toInteger(),literalKey(c["text"].toString())});
        }
        std::sort(cueOrder.begin(),cueOrder.end(),[](const auto&a,const auto&b){return a.start<b.start;});
        bool overlappingCues=false,repeatedCue=false;qint64 maxEnd=-1;QHash<QString,qint64> repeatedEnd;
        for(const auto&c:cueOrder){
            overlappingCues|=c.start<maxEnd;maxEnd=qMax(maxEnd,c.end);
            if(c.key.isEmpty())continue;
            const auto past=repeatedEnd.value(c.key,-1);
            repeatedCue|=c.start<past;repeatedEnd[c.key]=qMax(past,c.end);
        }
        QString wavSpeech="unknown";
        for(auto v:payload_["roles"].toArray()){
            const auto role=v.toObject();
            if(role["role"]=="external_audio"&&!role["evidence"].toObject()["speech"].toArray().isEmpty())
                wavSpeech="observed_estimates_only";
        }
        auto sound=soundAssets.values();sound.sort();
        QJsonObject review{{"candidateHash",U::hash(response)},{"project",a_.project},{"revision",a_.revision},
            {"picture",reviewPicture},{"durationMs",at},{"audioAsset",a_.audio.asset},
            {"sourceAudioAssets",QJsonArray::fromStringList(sound)},
            {"sourceAudio",sourceSound?"additional_track_present":"no_additional_track"},
            {"wavSpeech",wavSpeech},{"speechMeaning","not_inferred"}};
        if(!wavOnly(a_)){
            review["subtitleAsset"]=a_.caption.asset;
            review["subtitleRisk"]=matchingText?"matching_hard_text_candidate":repeatedCue?"authored_duplicate_candidate":
                possibleText?"visible_text_overlap_candidate":overlappingCues?"authored_overlapping_cues":
                timeWithoutProof?"unknown_between_samples":"no_intersecting_cue";
        }
        return review;
    }
public:
    Frozen()=default;
    Frozen(const Frozen&)=delete;Frozen&operator=(const Frozen&)=delete;
    Frozen(Frozen&&)=default;Frozen&operator=(Frozen&&)=default;
    static Frozen freeze(Store&db,const CurrentAuthority&owner,const LocalFreshness&local,
                         const QList<P::QualifiedSource>&videoProofs,QString*failure=nullptr,
                         OrdinarySlices ordinarySlices={}){
        if(failure)failure->clear();
        const auto rejected=[&](const char*code){if(failure)*failure=QString::fromLatin1(code);return Frozen{};};
        Frozen f;if(!owner||!local)return rejected("missing_callbacks");const auto a=owner();if(!a)return rejected("no_owner");
        f.a_=*a;f.owner_=owner;f.local_=local;f.ordinarySlices_=std::move(ordinarySlices);
        if(!validTrackProfile(*a)||a->ordinary!=bool(f.ordinarySlices_)||(a->ordinary&&
           (!U::fingerprint(a->ordinaryBatch)||a->goal.trimmed().isEmpty()||a->videos.size()!=2)))
            return rejected("ordinary_scope_mismatch");
        if(!T::safeId(a->project)||!T::safeId(a->owner)||!T::safeId(a->job)||a->epoch<0||a->epoch>9007199254740991LL||
           a->revision<0||!T::safeText(a->goal,600)||(!a->goal.isEmpty()&&a->goal.trimmed().isEmpty())||!U::fingerprint(a->documentHash)||a->videos.isEmpty()||a->videos.size()>P::maxSources||
           !f.ownerCurrent(db))return rejected("owner_document_or_goal");
        const auto doc=db.get("documents",a->project);QHash<QString,QJsonObject> assets;
        if(!T::exactRowMap(doc["assets"].toArray(),assets))return rejected("asset_map");
        QSet<QString> ids;QHash<QString,QList<T::Interval>> ranges;
        for(const auto&v:a->videos){
            const auto asset=assets.value(v.asset);
            if(ids.contains(v.asset)||v.ranges.isEmpty()||asset["kind"]!="video"||!Edit::isImportedAsset(asset))return rejected("picture_role_scope");
            ids.insert(v.asset);ranges[v.asset]=v.ranges;
        }
        const auto&au=a->audio;const auto&ca=a->caption;
        for(const auto&r:selectedRoles(*a)){
            if(ids.contains(r.asset)||!Edit::isImportedAsset(assets.value(r.asset))||
               r.startMs!=0||r.inMs!=0||r.durationMs<=0||r.durationMs>B::maxTotalMs||
               !std::isfinite(r.gain))return rejected("local_role_scope");
            ids.insert(r.asset);
        }
        const auto audioRow=assets.value(au.asset);
        if(au.role!="external_audio"||audioRow["kind"]!="audio"||au.gain<0||au.gain>2||
           au.cueScope!=T::Interval{})return rejected("paired_role_clock");
        if(wavOnly(*a)){
            if(au.gain!=1||audioRow["durationMs"]!=au.durationMs||audioRow["hasAudio"]!=true||
               (audioRow.contains("audioStream")&&audioRow["audioStream"]!=0)||
               QFileInfo(audioRow["path"].toString()).suffix().compare("wav",Qt::CaseInsensitive)!=0)
                return rejected("ordinary_wav_clock");
        }else if(ca.role!="authored_caption"||assets.value(ca.asset)["kind"]!="subtitle"||
                 ca.gain!=0||ca.durationMs!=au.durationMs||ca.cueScope!=T::Interval{0,au.durationMs})
            return rejected("paired_role_clock");
        f.video_=P::FrozenProjection::freeze(doc,a->project,a->owner,a->revision,{},ranges,P::Access::SourceEvidence);
        f.nonce_=QStringLiteral("d")+QUuid::createUuid().toString(QUuid::Id128);
        f.payload_=f.compose(db,videoProofs,f.aliasToAsset_,f.content_,f.cues_,nullptr,failure,
                             a->ordinary?&f.sourceCaptionHints_:nullptr,
                             a->ordinary&&!wavOnly(*a)?&f.spokenRows_:nullptr);
        if(!f.payload_.isEmpty()&&a->ordinary)
            if(const auto failureCode=f.indexOrdinaryText(doc))return rejected(failureCode);
        f.valid_=!f.payload_.isEmpty();return f;
    }
    bool frozen()const{return valid_&&!consumed_;}
    // Same fast native check for local editing, disclosure preview and send.
    // Existing approval, private-literal and specific route checks remain
    // mandatory. The only exception is this exact row's old closed-set label.
    OrdinaryTextIssue ordinaryTextIssue(const QString&source,qint64 ordinal,const QString&text)const{
        const bool goal=source.isEmpty()&&ordinal==-1;
        if(!a_.ordinary||!frozen()||source.size()>128||(!goal&&(ordinal<0||ordinal>=U::maxRows)))return OrdinaryTextIssue::Unavailable;
        const auto suggestion=goal?ordinarySuggestions_.constEnd():ordinarySuggestions_.constFind(pointKey(source,ordinal));
        if(!goal&&suggestion==ordinarySuggestions_.constEnd())return OrdinaryTextIssue::Unavailable;
        const auto max=goal?600:120;
        if(text.size()>max)return OrdinaryTextIssue::TooLong;
        if(!T::safeText(text,max)||!ordinaryWellFormed(text,true))return OrdinaryTextIssue::Unsafe;
        if(literalKey(text).size()<(goal?1:3))return OrdinaryTextIssue::TooShort;
        if(!goal&&!ordinaryCandidateClausesMatch(text,suggestion.value()))return OrdinaryTextIssue::CandidatePointMismatch;
        // Only literal fields issued for this point may mask their own raw
        // matches. Keep cross-field and joined-handwritten checks.
        if(ordinaryRaw_.overlaps(text,goal?QString{}:suggestion.value()))return OrdinaryTextIssue::Original;
        return OrdinaryTextIssue::None;
    }
    // Local UI index only. Do not use this as the outbound review
    // envelope. Suggestions are closed-set local visual labels only;
    // unknown or possibly private prose remains unfilled. The host must
    // present all suggestions unchecked and independently confirm egress.
    QJsonArray ordinaryLocalVisualPoints(Store&db,const QList<P::QualifiedSource>&proofs)const{
        if(!a_.ordinary||!current(db,proofs))return {};
        const auto doc=C::actualDocument(db,a_.project,a_.revision);
        const auto rows=doc["assets"].toArray();
        QJsonArray points;
        for(auto v:payload_["videos"].toArray()){
            const auto row=v.toObject();const auto alias=row["source"].toString();
            const auto id=aliasToAsset_.value(alias);
            if(id.isEmpty())return {};
            QString name;qsizetype matches=0;
            for(qsizetype i=0;i<rows.size();++i){
                const auto asset=rows.at(i).toObject();if(asset["id"]!=id)continue;
                name=ordinaryDisplayName(asset,i);++matches;
            }
            if(matches!=1||name.isEmpty())return {};
            const auto observations=row["observations"].toObject();
            for(auto val:observations["frames"].toArray()){
                const auto f=val.toObject();
                if(f["timestamp"].toObject()["status"]!="exact"||!S::frameTimeCurrent(f)||
                   (f["scene"].toString().trimmed().isEmpty()&&f["events"].toArray().isEmpty()))continue;
                const auto suggestion=ordinarySuggestions_.value(pointKey(alias,f["id"].toInteger(-1)));
                QJsonObject point{{"name",name},{"source",alias},{"ordinal",f["id"]},
                    {"sampleMs",f["sampleMs"]},{"summary",suggestion}};
                if(suggestion.isEmpty()){
                    const auto local=ordinaryLocalObservation(f);
                    if(!local.isEmpty())point["localObservation"]=local;
                }
                points.append(point);
            }
        }
        return current(db,proofs)?points:QJsonArray{};
    }
    // Legacy transport can never get an ordinary run's private payload.
    QJsonObject providerProjection()const{return frozen()&&!a_.ordinary?payload_:QJsonObject{};}
    // Review only: return exactly the proposed network object to the local UI.
    // Notes, if any, are separately reviewed user summaries, not verbatim
    // automatic scene/event extraction. One note can qualify one actual point.
    QJsonObject ordinaryReview(Store&db,const QList<P::QualifiedSource>&proofs,const QJsonArray&notes={},
                               bool*insufficientReviewedPoints=nullptr)const{
        if(insufficientReviewedPoints)*insufficientReviewedPoints=false;
        if(!a_.ordinary||!current(db,proofs)||notes.size()>16)return {};
        const auto doc=db.get("documents",a_.project);
        QStringList markers{a_.project,a_.owner,a_.job,a_.documentHash,a_.ordinaryBatch,doc["name"].toString()};
        for(auto v:doc["assets"].toArray()){
            const auto row=v.toObject();
            for(auto k:{"id","path","contentId","name","fileName"})markers.append(row[k].toString());
        }
        for(const auto&p:proofs)for(const auto&ref:p.grant.currentRawRefs)markers.append(ref);
        // A reviewed note remains subjective. Guard literal carryover from
        // known private evidence; paraphrase privacy still requires the
        // independent human review of the exact displayed output.
        QSet<QString> privateLiterals;
        const auto add=[&](const QJsonValue&v){const auto key=literalKey(v.toString());if(key.size()>=2)privateLiterals.insert(key);};
        for(auto v:payload_["videos"].toArray()){
            const auto obs=v.toObject()["observations"].toObject();
            for(auto cue:obs["speech"].toArray())add(cue.toObject()["text"]);
            for(auto f:obs["frames"].toArray())for(auto t:f.toObject()["visibleText"].toArray())add(t.toObject()["text"]);
        }
        for(auto v:payload_["roles"].toArray()){
            const auto ev=v.toObject()["evidence"].toObject();
            for(auto key:{"speech","cues"})for(auto cue:ev[key].toArray())add(cue.toObject()["text"]);
        }
        const auto safe=[&](const QString&text,qsizetype cap){
            if(text.trimmed().isEmpty()||!T::safeText(text,cap)||privateValue(text,markers))return false;
            const auto key=literalKey(text);if(key.isEmpty())return false;
            for(const auto&known:privateLiterals)if(key.contains(known)||(key.size()>=4&&known.contains(key)))return false;
            return true;
        };
        if(ordinaryTextIssue({},-1,a_.goal)!=OrdinaryTextIssue::None||!safe(a_.goal,600))return {};
        QHash<QString,QString> summary;
        for(auto v:notes){
            const auto n=v.toObject();qint64 ordinal;
            const auto alias=n["source"].toString(),text=n["summary"].toString();
            if(!B::keys(n,{"source","ordinal","summary"})||!aliasToAsset_.contains(alias)||
               !MultimodalEvidence::number(n["ordinal"],ordinal,U::maxRows-1)||
               ordinaryTextIssue(alias,ordinal,text)!=OrdinaryTextIssue::None||!safe(text,120))return {};
            const auto key=pointKey(alias,ordinal);if(summary.contains(key))return {};
            summary[key]=text;
        }
        QJsonArray videos;
        qint64 sourceSupportedMs=0;
        for(auto v:payload_["videos"].toArray()){
            const auto row=v.toObject();const auto source=row["source"].toString();QJsonArray points;
            bool exact=false;
            qint64 reviewedCount=0;
            for(auto f:row["observations"].toObject()["frames"].toArray()){
                const auto frame=f.toObject();const auto timestamp=frame["timestamp"].toObject();
                if(frame["id"]!=qint64(points.size())||!S::frameTimeCurrent(frame))return {};
                exact|=timestamp["status"]=="exact";
                const auto key=pointKey(source,points.size());
                QJsonObject point{{"ordinal",qint64(points.size())},{"sampleMs",frame["sampleMs"]},{"sourceTimestamp",timestamp},
                    {"coverage","sample_point_only"}};
                if(summary.contains(key)){
                    if(timestamp["status"]!="exact")return {};
                    point["reviewedVisualNote"]=summary.take(key);
                    ++reviewedCount;
                }
                points.append(point);
            }
            if(!exact)return {};
            if(reviewedCount>0){
                // Nonoverlapping segments cannot spend more than this
                // source's authorized interval length. Stop at the point cap.
                const auto pointCap=reviewedCount*B::maxSegmentMs;
                qint64 allowedMs=0;
                for(auto v:row["sourceRanges"].toArray()){
                    const auto range=v.toObject();
                    const T::Interval span{range["startMs"].toInteger(-1),range["endMs"].toInteger(-1)};
                    if(!T::valid(span))return {};
                    allowedMs+=span.end-span.start;
                    if(allowedMs>=pointCap)break;
                }
                sourceSupportedMs+=qMin(allowedMs,pointCap);
            }
            videos.append(QJsonObject{{"source",source},{"sourceRanges",row["sourceRanges"]},{"points",points}});
        }
        if(!summary.isEmpty()||!current(db,proofs))return {};
        // Every segment needs a reviewed point. A point belongs to one
        // alias and cannot be reused in disjoint half-open source segments.
        // This upper bound proves some reviews impossible; it does not
        // promise a legal placement. Keep the local timing-only inventory.
        const auto globalSupportedMs=qMin(qint64(B::maxSegments),qint64(notes.size()))*B::maxSegmentMs;
        const auto maxSupportedMs=qMin(globalSupportedMs,sourceSupportedMs);
        if(!notes.isEmpty()&&a_.audio.durationMs>maxSupportedMs){
            if(insufficientReviewedPoints)*insufficientReviewedPoints=true;
            return {};
        }
        return {{"version",2},{"dispatch",nonce_},{"writeAuthority",false},{"goal",a_.goal},
            {"videos",videos},{"targetDurationMs",a_.audio.durationMs},{"unobservedTime","unknown"},
            {"localTracks","fixed_locally_no_literals"}};
    }
    // Mark a freshly displayed exact review and independently approved
    // planner URL/model digest. Request return is consumed even on rejection.
    QJsonObject takeOrdinaryProjection(Store&db,const QList<P::QualifiedSource>&proofs,const QJsonArray&notes,
        const QString&displayedHash,const QString&destination,OrdinaryDisclosureCurrent approval){
        if(!a_.ordinary||ordinaryTaken_)return {};
        ordinaryTaken_=true;
        if(!approval||!U::fingerprint(destination)||!U::fingerprint(displayedHash)||!approval(destination,displayedHash))return {};
        const auto exact=ordinaryReview(db,proofs,notes);
        if(exact.isEmpty()||U::hash(exact)!=displayedHash||!approval(destination,displayedHash))return {};
        // A timing-only inventory is reviewable locally but cannot be sold
        // as a semantic editing plan. Require actual reviewed observations
        // on both independently selected sources before allowing the send.
        for(auto video:exact["videos"].toArray()){
            bool seen=false;
            for(auto point:video.toObject()["points"].toArray())seen|=point.toObject()["reviewedVisualNote"].isString();
            if(!seen)return {};
        }
        disclosed_=exact;destination_=destination;disclosureHash_=displayedHash;
        disclosureCurrent_=std::move(approval);ordinarySent_=true;
        if(!current(db,proofs)){ordinarySent_=false;disclosed_={};disclosureCurrent_={};return {};}
        return exact;
    }
    QJsonObject ordinaryCandidateReview(Store&db,const QByteArray&raw,const QList<P::QualifiedSource>&proofs)const{
        if(!a_.ordinary||!ordinarySent_||!current(db,proofs))return {};
        return ordinaryAssessment(parseStrict(raw));
    }
    struct LocalCaptionAdvisory {
        enum class Source { None, AudioTextReview, PossibleSpeech } source=Source::None;
        bool selectedSrt=false, authoredOverlap=false;
        // Representative local review points only, never a full-coverage
        // result or an instruction to suppress native subtitle clips.
        qsizetype sampleCue=0;
        qint64 sampleAtMs=-1;
        CaptionComparisonReview::LocalTextDifference textDifference;
    };
    // Caller supplies only the already validated native shadow and its SRT
    // associations, under the same still-live selected candidate custody.
    // No reads, provider fields, write choices or native review keys change.
    LocalCaptionAdvisory ordinaryCaptionAdvisory(const QJsonArray&picture,const QJsonObject&shadow,
                                                 const QJsonObject&authored)const{
        namespace E=MultimodalEvidence;
        namespace R=CaptionComparisonReview;
        if(!a_.ordinary||!frozen()||!ordinarySent_||picture.isEmpty()||picture.size()>B::maxSegments||
           !ordinaryCuesValid()||!shadow["clips"].isArray()||authored.size()!=cues_.size())return {};
        const auto clips=shadow["clips"].toArray();
        if(clips.size()!=picture.size()+1+cues_.size())return {};
        struct Placement { E::Range source; qint64 start; };
        QHash<QString,QList<Placement>> placements;
        qint64 at=0;
        for(qsizetype i=0;i<picture.size();++i){
            const auto expected=picture.at(i).toObject(),native=clips.at(i).toObject();
            const auto asset=expected["assetId"].toString();
            qint64 in,n;
            if(!E::number(expected["inMs"],in)||!E::number(expected["durationMs"],n,B::maxTotalMs)||n<=0||
               in>E::maxTime-n||at>a_.audio.durationMs-n||expected["startMs"]!=at||
               native["track"]!="video"||native["assetId"]!=asset||native["startMs"]!=at||
               native["inMs"]!=in||native["durationMs"]!=n||native["disabled"].toBool()||
               (!native["speed"].isUndefined()&&native["speed"]!=1))return {};
            bool selected=false;
            for(const auto &v:a_.videos)if(v.asset==asset)
                for(const auto &range:v.ranges)selected|=T::contains(range,{in,in+n});
            if(!selected)return {};
            placements[asset].append({{in,in+n},at});at+=n;
        }
        const auto wav=clips.at(picture.size()).toObject();
        if(at!=a_.audio.durationMs||wav["assetId"]!=a_.audio.asset||
           (wav["track"]!="audio"&&wav["track"]!="voice")||
           wav["startMs"]!=0||wav["inMs"]!=0||wav["durationMs"]!=at)return {};
        for(auto&parts:placements){
            std::sort(parts.begin(),parts.end(),[](const auto&a,const auto&b){return a.source.a<b.source.a;});
            for(qsizetype i=1;i<parts.size();++i)if(parts[i].source.a<parts[i-1].source.b)return {};
        }
        const auto locate=[](const QList<Placement>&parts,qint64 sample)->const Placement*{
            auto i=std::upper_bound(parts.cbegin(),parts.cend(),sample,[](qint64 x,const Placement&p){return x<p.source.a;});
            if(i==parts.cbegin())return nullptr;
            --i;return sample<i->source.b?&*i:nullptr;
        };
        // Exact disabled native text rows tied to the one selected SRT,
        // its selected WAV and its original zero-based authored clock.
        QHash<QString,QList<E::Range>> byText;
        QSet<QString> captionIds;
        QList<E::Range> authoredWindows;
        authoredWindows.reserve(cues_.size());
        for(qsizetype i=0;i<cues_.size();++i){
            const auto cue=cues_.at(i).toObject(),native=clips.at(picture.size()+1+i).toObject();
            const auto id=native["id"].toString();
            const auto association=authored.value(id).toObject();
            qint64 start,n;
            if(id.isEmpty()||captionIds.contains(id)||native["track"]!="subtitle"||native["disabled"]!=true||
               !E::number(cue["startMs"],start)||!E::number(cue["durationMs"],n,B::maxTotalMs)||
               n<=0||start>at-n||native["startMs"]!=start||native["durationMs"]!=n||
               !cue["text"].isString()||native["text"]!=cue["text"]||association["assetId"]!=a_.caption.asset||
               association["pairedAudioAssetId"]!=a_.audio.asset||association["offsetMs"]!=0||
               association["startMs"]!=start||association["endMs"]!=start+n)return {};
            captionIds.insert(id);
            authoredWindows.append({start,start+n});
            const auto key=R::localComparisonKey(cue["text"].toString());
            if(!key.isEmpty())byText[key].append({start,start+n});
        }
        for(auto&windows:byText){
            std::sort(windows.begin(),windows.end(),[](auto a,auto b){return a.a<b.a;});
            for(qsizetype i=1;i<windows.size();++i)windows[i].b=qMax(windows[i].b,windows[i-1].b);
        }
        LocalCaptionAdvisory out;
        // Temporal overlap is independent of caption text or which single
        // legacy risk token happened to win its historical precedence.
        std::sort(authoredWindows.begin(),authoredWindows.end(),[](auto a,auto b){return a.a<b.a;});
        qint64 maxEnd=-1;
        for(const auto&cue:authoredWindows){
            if(cue.a<maxEnd){out.authoredOverlap=true;break;}
            maxEnd=qMax(maxEnd,cue.b);
        }
        if(!cues_.isEmpty()&&!out.authoredOverlap&&!wavOnly(a_)){
            const auto roles=payload_["roles"].toArray();
            if(roles.size()==2){
                const auto audio=roles.first().toObject();
                if(audio["role"]=="external_audio"&&audio["startMs"]==0&&audio["inMs"]==0&&
                   audio["durationMs"]==at&&aliasToAsset_.value(audio["sourceAlias"].toString())==a_.audio.asset)
                    out.textDifference=R::localTextDifference(cues_,audio["evidence"].toObject(),spokenRows_,at);
            }
        }
        for(auto v:payload_["videos"].toArray()){
            const auto source=v.toObject();
            const auto asset=aliasToAsset_.value(source["source"].toString());
            const auto placement=placements.constFind(asset);
            if(placement==placements.cend())continue;
            const auto&parts=placement.value();
            if(out.source!=LocalCaptionAdvisory::Source::PossibleSpeech){
                const auto found=sourceCaptionHints_.constFind(asset);
                if(found!=sourceCaptionHints_.cend())for(const auto&hint:found.value()){
                    const auto part=locate(parts,hint.sampleMs);
                    if(!part||hint.cue.a<part->source.a||hint.cue.b>part->source.b)continue;
                    // Old v1 can fold sound labels into "uncertain".
                    // Such audio text cannot support a same-speech hint.
                    out.source=hint.speechUncertain?LocalCaptionAdvisory::Source::AudioTextReview:
                        LocalCaptionAdvisory::Source::PossibleSpeech;
                    if(!hint.speechUncertain)break;
                }
            }
            if(!out.selectedSrt&&!byText.isEmpty())for(auto f:source["observations"].toObject()["frames"].toArray()){
                const auto frame=f.toObject();
                qint64 sample;
                if(!R::exactCaptionSample(frame,sample)||!frame["visibleText"].isArray())continue;
                const auto part=locate(parts,sample);
                if(!part)continue;
                // Unit-rate integer placement preserves membership in
                // half-open SRT ms windows even for fractional source PTS.
                const qint64 timeline=part->start+sample-part->source.a;
                for(auto item:frame["visibleText"].toArray()){
                    const auto caption=item.toObject();
                    if(!R::captionForReview(frame,caption))continue;
                    const auto key=R::localComparisonKey(caption["text"].toString());
                    if(key.isEmpty())continue;
                    const auto windows=byText.constFind(key);
                    if(windows==byText.cend())continue;
                    const auto &ordered=windows.value();
                    auto pos=std::upper_bound(ordered.cbegin(),ordered.cend(),timeline,
                        [](qint64 x,const E::Range&r){return x<r.a;});
                    if(pos!=ordered.cbegin()&&timeline<(--pos)->b){
                        out.selectedSrt=true;
                        // At most once. Preserve the general warning for any
                        // overlap, but never choose an ambiguous cue number.
                        if(!out.authoredOverlap){
                            for(qsizetype i=0;i<cues_.size();++i){
                                const auto cue=cues_.at(i).toObject();
                                const auto start=cue["startMs"].toInteger();
                                if(timeline>=start&&timeline<start+cue["durationMs"].toInteger()&&
                                   R::localComparisonKey(cue["text"].toString())==key){
                                    out.sampleCue=i+1;
                                    out.sampleAtMs=timeline;
                                    break;
                                }
                            }
                        }
                        break;
                    }
                }
                if(out.selectedSrt)break;
            }
        }
        return out;
    }
private:
    // Choosing external WAV alone does not imply permission to change video
    // gain. That choice must separately name the reviewed source-audio mode.
    QJsonObject nativeReviewFor(Store&db,const QJsonObject&candidate,const QString&confirmedAudio,
                                const QString&sourceAudioMode,const QString&captions)const{
        const auto risk=candidate["subtitleRisk"].toString();
        const bool zero=sourceAudioMode=="selected_wav_zero_video_gain";
        if(candidate.isEmpty()||confirmedAudio!=a_.audio.asset||confirmedAudio.isEmpty()||
           (zero?(candidate["sourceAudio"]!="additional_track_present"||a_.audio.gain<=0):
               (sourceAudioMode!="selected_wav_no_extra_track"||candidate["sourceAudio"]!="no_additional_track")))return {};
        if(wavOnly(a_)){
            if(captions!="absent"||candidate.contains("subtitleAsset")||candidate.contains("subtitleRisk"))return {};
        }else if((captions!="editable_disabled"&&captions!="editable_enabled")||
                 (captions=="editable_enabled"&&(risk=="matching_hard_text_candidate"||risk=="authored_duplicate_candidate")))return {};
        // Recognition can prove a stream that stale imported metadata hid.
        // If the existing manual audio controls cannot reliably restore
        // this exact asset, do not write zero gain in this candidate.
        const auto doc=C::actualDocument(db,a_.project,a_.revision);
        for(auto v:candidate["sourceAudioAssets"].toArray()){
            const auto row=C::assetRow(doc,v.toString());
            if(row["kind"]!="video"||row["hasAudio"]!=true)return {};
        }
        QJsonObject review{{"version",wavOnly(a_)?2:1},{"authorityHash",U::hash(identity(a_))},{"batch",a_.ordinaryBatch},
            {"candidateHash",candidate["candidateHash"]},{"project",a_.project},{"revision",a_.revision},{"epoch",a_.epoch},
            {"audioAsset",confirmedAudio},{"audioReceipt",a_.audio.queueReceipt},{"audioMode",sourceAudioMode},
            {"sourceAudioAssets",candidate["sourceAudioAssets"]},{"captionMode",captions}};
        if(wavOnly(a_))review["trackProfile"]=wavOnlyProfile;
        else{
            review["subtitleAsset"]=a_.caption.asset;
            review["subtitleReceipt"]=a_.caption.queueReceipt;
            review["subtitleRisk"]=risk;
            review["requiresVisualNoDoubleReview"]=captions=="editable_enabled"&&risk!="no_intersecting_cue";
        }
        return review;
    }
public:
    // Construct a bindable local-only review for one exact native choice.
    QJsonObject ordinaryNativeReviewBasis(Store&db,const QByteArray&raw,const QList<P::QualifiedSource>&proofs,
                                         const QString&confirmedAudio,const QString&sourceAudioMode,const QString&captions)const{
        return nativeReviewFor(db,ordinaryCandidateReview(db,raw,proofs),confirmedAudio,sourceAudioMode,captions);
    }
    // The owner must explicitly pick the WAV and caption disposition on the
    // actual local candidate. Enabled/uncertain captions need a real local
    // visual no-double review; projecting a risk flag is not that review.
    bool bindOrdinaryNativeReview(Store&db,const QByteArray&raw,const QList<P::QualifiedSource>&proofs,
                                 const QJsonObject&displayed,OrdinaryNativeReview approval){
        if(!a_.ordinary||ordinaryReviewTaken_)return false;
        ordinaryReviewTaken_=true;
        const auto exact=ordinaryNativeReviewBasis(db,raw,proofs,
            displayed["audioAsset"].toString(),displayed["audioMode"].toString(),displayed["captionMode"].toString());
        if(exact.isEmpty()||exact!=displayed||!approval||!approval(exact)||!current(db,proofs))return false;
        localChoice_=exact;ordinaryNativeReview_=std::move(approval);
        if(!current(db,proofs)){localChoice_={};ordinaryNativeReview_={};return false;}
        return true;
    }
    // Independent freshness check remains usable after the raw reply is consumed.
    std::optional<Authority> authority()const{return valid_?std::optional<Authority>{a_}:std::nullopt;}
    bool basisCurrent(Store&db,const QList<P::QualifiedSource>&proofs)const{
        QHash<QString,QString> aliases,content;QJsonArray cues;
        return valid_&&ordinaryDisclosureLive()&&compose(db,proofs,aliases,content,cues)==payload_&&
            aliases==aliasToAsset_&&content==content_&&cues==cues_&&ordinaryDisclosureLive();
    }
    // Native commit only, after full producer/byte requalification. The
    // transaction's host must hold exact immutable staged inputs and guard
    // their native file identities. This still rereads exact receipt pointers
    // and compares the entire frozen projection/authority under the lock.
    bool basisCurrentGuarded(Store&db,const QList<P::QualifiedSource>&proofs,const LocalFreshness&heldGuard)const{
        if(!heldGuard)return false;
        QHash<QString,QString> aliases,content;QJsonArray cues;
        return valid_&&ordinaryDisclosureLive()&&compose(db,proofs,aliases,content,cues,&heldGuard)==payload_&&
            aliases==aliasToAsset_&&content==content_&&cues==cues_&&ordinaryDisclosureLive();
    }
    bool current(Store&db,const QList<P::QualifiedSource>&proofs)const{return frozen()&&basisCurrent(db,proofs);}
private:
    QJsonObject compileCandidate(Store&db,const QByteArray&raw,const QList<P::QualifiedSource>&proofs,
                                 const QJsonObject&ordinaryChoice)const{
        auto response=parseStrict(raw);
        if(a_.ordinary){
            const auto checked=ordinaryAssessment(response);
            if(wavOnly(a_)){
                // The exact v2 picture assessment has already checked every
                // interval, actual reviewed point, alias and the full clock.
                // Never translate this shape into the old paired v1 reply.
                const auto exact=nativeReviewFor(db,checked,ordinaryChoice["audioAsset"].toString(),
                    ordinaryChoice["audioMode"].toString(),ordinaryChoice["captionMode"].toString());
                if(exact.isEmpty()||exact!=ordinaryChoice||!basisCurrent(db,proofs))return {};
                QJsonArray picture;
                for(auto item:checked["picture"].toArray()){
                    const auto row=item.toObject();
                    picture.append(QJsonObject{{"assetId",row["assetId"]},{"inMs",row["inMs"]},{"durationMs",row["durationMs"]}});
                }
                const auto&au=a_.audio;
                const QJsonObject audio{{"assetId",au.asset},{"role",au.role},{"startMs",au.startMs},
                    {"inMs",au.inMs},{"durationMs",au.durationMs},{"gain",au.gain}};
                return {{"version",version},{"videoSegments",picture},{"localRoles",QJsonArray{audio}},
                    {"totalVideoMs",checked["durationMs"]},{"ordinaryNativeReview",exact}};
            }
            if(checked["candidateHash"].toString().isEmpty()||ordinaryChoice.isEmpty()||
               checked["candidateHash"]!=ordinaryChoice["candidateHash"]||
               checked["sourceAudioAssets"]!=ordinaryChoice["sourceAudioAssets"]||
               checked["subtitleRisk"]!=ordinaryChoice["subtitleRisk"]||!ordinaryDisclosureLive())return {};
            QJsonArray fixedRoles;
            for(auto v:payload_["roles"].toArray()){auto role=v.toObject();role.remove("evidence");fixedRoles.append(role);}
            response["version"]=version;response["roles"]=fixedRoles;
        }
        if(QJsonDocument(response).toJson(QJsonDocument::Compact).size()>B::maxCandidateBytes||
           !B::keys(response,{"version","dispatch","segments","roles"})||response["version"]!=version||
           response["dispatch"]!=nonce_||!response["segments"].isArray()||!response["roles"].isArray())return {};
        QJsonArray expected,local;
        for(const auto&v:payload_["roles"].toArray()){
            auto r=v.toObject();r.remove("evidence");expected.append(r);
            auto n=r;n.remove("sourceAlias");n["assetId"]=aliasToAsset_.value(r["sourceAlias"].toString());
            if(r["role"]=="authored_caption")n["cues"]=cues_;
            local.append(n);
        }
        if(response["roles"].toArray()!=expected)return {}; // exact role/time/gain/scope acknowledgement
        QHash<QString,QJsonObject> sources;for(const auto&v:payload_["videos"].toArray())
            sources.insert(v.toObject()["source"].toString(),v.toObject());
        const auto segments=response["segments"].toArray();
        if(segments.isEmpty()||segments.size()>B::maxSegments)return {};
        qint64 total=0;QJsonArray native;QHash<QString,QList<MultimodalEvidence::Range>> used;
        for(const auto&v:segments){
            const auto row=v.toObject(),source=sources.value(row["sourceAlias"].toString());
            qint64 in,n;
            if(source.isEmpty()||!B::keys(row,{"sourceAlias","inMs","durationMs","evidenceUses"})||
               !MultimodalEvidence::number(row["inMs"],in)||!MultimodalEvidence::number(row["durationMs"],n,B::maxSegmentMs)||
               n<B::minSegmentMs||in>MultimodalEvidence::maxTime-n||total>B::maxTotalMs-n||
               !WholePurpose::covers(source["sourceRanges"].toArray(),in,in+n)||!row["evidenceUses"].isArray())return {};
            const auto id=aliasToAsset_.value(row["sourceAlias"].toString()),content=content_.value(id);
            const MultimodalEvidence::Range selected{in,in+n};
            for(const auto&r:used.value(content))if(MultimodalEvidence::intersects(r,selected))return {};
            used[content].append(selected);
            const auto uses=row["evidenceUses"].toArray();if(uses.isEmpty()||uses.size()>B::maxEvidenceUses)return {};
            QSet<QString> seen;
            for(const auto&u:uses){const auto use=u.toObject();
                const auto tag=use["kind"].toString()+":"+QString::number(use["ordinal"].toInteger(-1));
                if(seen.contains(tag)||!B::actualUse(source["observations"].toObject(),use,selected))return {};
                seen.insert(tag);}
            native.append(QJsonObject{{"assetId",id},{"inMs",in},{"durationMs",n}});total+=n;
        }
        // Full audio interval and authorized zero-based cue scope must fit
        // inside the proposed contiguous video result (no invented association).
        if(total!=a_.audio.durationMs||!ownerCurrent(db))return {};
        QHash<QString,QString> aliases,content;QJsonArray cues;
        if(compose(db,proofs,aliases,content,cues)!=payload_||aliases!=aliasToAsset_||content!=content_||cues!=cues_)return {};
        // Host-only proposal schema, deliberately not an Edit command.
        QJsonObject candidate{{"version",version},{"videoSegments",native},{"localRoles",local},{"totalVideoMs",total}};
        if(a_.ordinary)candidate["ordinaryNativeReview"]=ordinaryChoice;
        return candidate;
    }
public:
    // Host-private preview, never a publication token. Does not consume the
    // reply or latch the choice. May be used only for local native rendering.
    QJsonObject ordinaryPreviewCandidate(Store&db,const QByteArray&raw,const QList<P::QualifiedSource>&proofs,
                                          const QJsonObject&provisional)const{
        const auto exact=ordinaryNativeReviewBasis(db,raw,proofs,provisional["audioAsset"].toString(),
            provisional["audioMode"].toString(),provisional["captionMode"].toString());
        if(exact.isEmpty()||exact!=provisional)return {};
        const auto candidate=compileCandidate(db,raw,proofs,exact);
        return current(db,proofs)?candidate:QJsonObject{};
    }
    // One-shot even on rejection. Only the live explicitly bound local
    // choice can yield an ordinary publishable candidate; preview cannot.
    QJsonObject validate(Store&db,const QByteArray&raw,const QList<P::QualifiedSource>&proofs){
        if(!current(db,proofs)){consumed_=true;return {};}consumed_=true;
        return compileCandidate(db,raw,proofs,localChoice_);
    }
};
} // namespace SourceUnderstandingMultiRole
