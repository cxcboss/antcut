#include "core/sourceunderstandingspeakerlink.h"
#include "core/sourceunderstandingslice.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QDebug>
#include <cstdlib>
namespace Link=SourceUnderstandingSpeakerLink;
namespace SU=SourceUnderstanding;
namespace Slice=SourceUnderstandingSlice;
namespace {
void check(bool yes,const char*reason){if(!yes){qCritical()<<reason;std::exit(1);}}
QJsonObject interval(qint64 a,qint64 b){return {{"startMs",a},{"endMs",b}};}
QJsonObject profile(){
    const QString p(64,'a');
    return {{"version",1},{"decoderFingerprint",p},{"samplingFingerprint",p},{"visualFingerprint",p},
        {"asrFingerprint",p},{"asrParamsFingerprint",p},{"diarizerFingerprint",p},{"resampleFingerprint",p},
        {"streamDescriptorFingerprint",p},{"videoStream",QJsonValue::Null},{"videoStartOffsetMs",QJsonValue::Null},
        {"videoTimebaseNumerator",QJsonValue::Null},{"videoTimebaseDenominator",QJsonValue::Null},
        {"audioStream",0},{"audioStartOffsetMs",0},{"audioTimebaseNumerator",1},{"audioTimebaseDenominator",48000}};
}
QJsonObject cue(int a,int b,QString text,QString speaker={},bool uncertain=false){
    QJsonObject row{{"startMs",a},{"endMs",b},{"text",text},{"origin","local_asr"},{"uncertain",uncertain}};
    if(!speaker.isEmpty())row["speaker"]=speaker;
    return row;
}
QJsonObject turn(int a,int b,QString label){return {{"startMs",a},{"endMs",b},{"speaker",label}};}
QJsonObject nativeAudio(QJsonArray cues,QJsonArray turns,int count=2,QString status="estimated"){
    return {{"status","transcribed"},{"speakerStatus",status},{"speakerCount",count},
        {"speech",cues},{"speakers",turns},{"levels",QJsonArray{}}};
}
QString save(Store&db,SU::Grant&g,const QJsonObject&audio,Link::Range span){
    const QJsonObject raw{{"audio",audio}};
    const auto ref=SourceAnalysis::save(db,g.digest,{interval(span.a,span.b)},raw,"speaker-link-fixture","fixture-stamp",false);
    g.currentRawRefs.insert(ref);
    check(!SU::publish(db,g,ref,interval(span.a,span.b)).isEmpty(),"actual Store publish");
    return ref;
}
Link::QualifiedChunk visibleChunk(Store&db,const SU::Grant&g,const QString&ref,Link::Range span,
    const QJsonObject&view,const QJsonArray&scope){
    // Test-only host reconstruction against real Store state and exact
    // B1 view. Future caller retains raw ordinals during projection instead
    // of matching by literals. Fixture rows are deliberately unambiguous.
    QJsonObject raw;
    check(SU::rawCurrent(db,g,ref,raw),"current raw fixture");
    QList<Link::Range> allowed;check(SU::grantValid(g,allowed),"fresh test host grant");
    const auto records=SU::records(db,g,allowed);
    QJsonObject stored;
    for(auto v:records)if(v.value("rawRef")==ref){stored=v;stored.remove("privateChunkId");}
    check(!stored.isEmpty()&&Slice::reconstruct(g,ref,raw,span,stored),"actual independent raw reconstruction");
    Link::QualifiedChunk chunk{span,raw.value("audio").toObject(),scope,scope,{},{}};
    const auto fusion=stored.value("fusion").toObject().value("speech").toArray();
    for(auto v:view.value("speech").toArray()){
        const auto row=v.toObject();Link::Range r;
        if(!MultimodalEvidence::span(row,r)||r.a<span.a||r.b>span.b)continue;
        int index=-1;
        for(int i=0;i<fusion.size();++i)if(Link::exactSpeech(row,fusion.at(i).toObject())){
            check(index<0,"fixture cue not unique");index=i;}
        check(index>=0,"visible cue missing in immutable raw");chunk.speech.append({index,row});
    }
    const auto turns=stored.value("speakers").toArray();
    for(auto v:view.value("speakers").toArray()){
        const auto row=v.toObject();Link::Range r;
        if(!MultimodalEvidence::span(row,r)||r.a<span.a||r.b>span.b)continue;
        int index=-1;
        for(int i=0;i<turns.size();++i){
            const auto t=turns.at(i).toObject();
            if(t.value("startMs")==row.value("startMs")&&t.value("endMs")==row.value("endMs")){
                check(index<0,"fixture turn not unique");index=i;}}
        check(index>=0,"visible turn missing in immutable raw");chunk.speakers.append({index,row});
    }
    return chunk;
}
QJsonArray links(const QJsonObject&result){
    check(result.value("status")=="associations_only","valid projection rejected");
    return result.value("speakerAssociations").toArray();
}
bool hasLink(const QJsonArray&rows,int id){
    for(auto v:rows)if(v.toObject().value("speech")==id)return true;return false;
}
QJsonObject archive(QString path,QString sha){
    QFile f(path);check(f.open(QIODevice::ReadOnly),"sealed replay file missing");const auto bytes=f.readAll();
    check(QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())==sha,"sealed raw hash mismatch");
    return QJsonDocument::fromJson(bytes).object();
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    QTemporaryDir dir;check(dir.isValid(),"isolated Store");
    Store db(dir.path());bool current=true;const QString digest(64,'d');
    SU::Grant grant{"fixture-project","fixture-owner","fixture-asset",digest,profile(),
        {interval(0,10000),interval(12000,14000)},{},[&]{return current;}};
    const auto a=nativeAudio({
        cue(0,2000,"first-half-boundary","1-1",true),
        cue(2500,4500,"hidden-conflict","1-2"),
        cue(5500,6500,"disconnected-turns","1-1"),
        cue(7000,8000,"no-assignment"),
        cue(8500,9500,"overlap-conflict","1-1")},
        {turn(400,1400,"1-1"),turn(2600,4300,"1-2"),turn(4400,5100,"1-1"),
            turn(5550,5850,"1-1"),turn(6100,6400,"1-1"),turn(7100,7900,"1-2"),
            turn(8600,9350,"1-1"),turn(8750,9400,"1-2")});
    const auto b=nativeAudio({cue(12000,14000,"same-native-local-label","1-1")},
        {turn(12100,13900,"1-1")},1);
    const auto ref1=save(db,grant,a,{0,10000}),ref2=save(db,grant,b,{12000,14000});
    const QJsonArray scope{interval(0,10000),interval(12000,14000)};
    const auto view=Slice::query(db,grant,{Slice::Mode::Range,scope});
    check(view.value("status")=="observations_only"&&view.value("speakers").toArray().size()==9,"real B1 query");
    const auto first=visibleChunk(db,grant,ref1,{0,10000},view,scope);
    const auto second=visibleChunk(db,grant,ref2,{12000,14000},view,scope);
    const auto base=Link::project({first,second});const auto found=links(base);
    check(found.size()==2&&hasLink(found,0)&&hasLink(found,5)&&!hasLink(found,1)&&!hasLink(found,2)&&
        !hasLink(found,3)&&!hasLink(found,4),"actual assignment, half-boundary, conflicts, absent cue or fragmented overlap");
    const auto l0=found.at(0).toObject(),l1=found.at(1).toObject();
    check(l0.value("speakerAlias")!=l1.value("speakerAlias")&&l0.value("origin")=="estimated_diarization"&&
        l0.value("identity")=="unknown"&&l0.value("action")=="review_no_automatic_edit",
        "same native label across chunks cannot be same person; uncertain cue remains estimate");
    const auto before=QJsonDocument(view).toJson(QJsonDocument::Compact);
    check(!QJsonDocument(base).toJson(QJsonDocument::Compact).contains("1-1")&&
        !QJsonDocument(base).toJson(QJsonDocument::Compact).contains(digest.toUtf8()),"no private identity from adapter");
    check(QJsonDocument(Slice::query(db,grant,{Slice::Mode::Range,scope})).toJson(QJsonDocument::Compact)==before,
        "legacy B1 view unchanged");
    const QJsonArray hiddenScope{interval(2500,4500)};
    const auto hiddenView=Slice::query(db,grant,{Slice::Mode::Range,hiddenScope});
    const auto hidden=visibleChunk(db,grant,ref1,{0,10000},hiddenView,hiddenScope);
    check(hidden.speech.size()==1&&hidden.speakers.size()==1&&links(Link::project({hidden})).isEmpty(),
        "hidden overlapping raw label vetoes otherwise visible matching turn");
    const QJsonArray partialScope{interval(0,1100),interval(12000,14000)};
    const auto partialView=Slice::query(db,grant,{Slice::Mode::Range,partialScope});
    const auto partial=visibleChunk(db,grant,ref1,{0,10000},partialView,partialScope);
    check(partial.speech.isEmpty()&&partial.speakers.isEmpty()&&links(Link::project({partial})).isEmpty(),
        "partial/out-of-range speech or turn cannot acquire a link");
    const QJsonArray partialSpeaker{interval(0,2000)};
    auto noTurn=first;noTurn.speech={first.speech.first()};noTurn.speakers.clear();noTurn.speakerRanges=partialSpeaker;
    check(links(Link::project({noTurn})).isEmpty(),"no visible speaker alias even when raw assignment exists");
    auto unknown=first;unknown.rawAudio["speakerStatus"]="uncertain";
    check(links(Link::project({unknown})).isEmpty(),"unknown diarization cannot establish association");
    auto multi=first;multi.rawAudio["speakerStatus"]="separate_windows";
    check(links(Link::project({multi})).isEmpty(),"separate-window labels not comparable identities");
    auto count=first;count.rawAudio["speakerCount"]=3;
    check(links(Link::project({count})).isEmpty(),"unproved count");
    auto unknownLabel=first;auto unknownTurns=unknownLabel.rawAudio.value("speakers").toArray();
    auto unqualifiedTurn=unknownTurns.first().toObject();unqualifiedTurn["speaker"]="speaker-private";
    unknownTurns[0]=unqualifiedTurn;unknownLabel.rawAudio["speakers"]=unknownTurns;
    // The altered label does not correspond to the same visible alias
    // already used by another raw turn: no association or global identity.
    check(Link::project({unknownLabel}).value("status")=="unavailable","forged unsupported raw label conflicts with visible alias");
    auto sound=first;auto soundCues=sound.rawAudio.value("speech").toArray();
    auto soundCue=soundCues.first().toObject();soundCue["soundLabel"]=true;
    soundCues[0]=soundCue;sound.rawAudio["speech"]=soundCues;
    check(links(Link::project({sound})).isEmpty(),"sound label never becomes assigned speaker");

    auto badCue=first;badCue.speech[0].row["text"]="modified";
    check(Link::project({badCue}).value("status")=="unavailable","edited projection is not a raw cue");
    auto badTurn=first;badTurn.speakers[0].row["endMs"]=1500;
    check(Link::project({badTurn}).value("status")=="unavailable","changed turn cannot support link");
    auto badAlias=second;badAlias.speakers[0].row["speaker"]=first.speakers[0].row.value("speaker");
    check(Link::project({first,badAlias}).value("status")=="unavailable","alias collision across chunks");
    auto badScope=first;badScope.speechRanges={interval(0,1000)};
    check(Link::project({badScope}).value("status")=="unavailable","out-of-scope complete cue cannot be passed as visible");
    auto changed=first;changed.speakerRanges={interval(0,800)};
    check(Link::project({changed}).value("status")=="unavailable","partial speaker cannot be passed as visible");
    current=false;check(Slice::query(db,grant,{Slice::Mode::Range,scope}).value("status")=="unavailable","stale host grant no raw input");
    current=true;
    const auto savedRaw=db.get(SourceAnalysis::dataSpace,ref1);auto modifiedRaw=savedRaw;
    modifiedRaw["audio"]=nativeAudio({cue(0,2000,"tampered","1-2")},{turn(400,1400,"1-2")},1);
    db.put(SourceAnalysis::dataSpace,ref1,modifiedRaw);
    check(Slice::query(db,grant,{Slice::Mode::Range,scope}).value("status")=="unavailable","changed raw receipt blocked before adapter");
    db.put(SourceAnalysis::dataSpace,ref1,savedRaw);
    check(Slice::query(db,grant,{Slice::Mode::Range,scope})==view,"restored raw unchanged");
    if(app.arguments().contains("--native-replay")){
        const auto saved=archive(qEnvironmentVariable("ANTCUT_SPEAKER_LINK_ACTUAL_RAW"),
            "a5265f3381fa29bfe480058c90b9fdd6d2838e39def571dc474eeccdcf9283a4");
        const auto prior=archive(qEnvironmentVariable("ANTCUT_SPEAKER_LINK_ACTUAL_QUERY"),
            "6bf011d81241b789e8dc22c43a6153b167778a61551209000a840fd6c9278a91");
        const auto raw=saved.value("audio").toObject(),p=prior.value("profile").toObject();
        const auto receipt=saved.value("nativeReceipt").toObject();
        const auto actualDigest=receipt.value("digest").toString();
        check(actualDigest=="82c177f9b7eb38b3be42fb4979601a035a81cd3c6c9fa29bd45a1e952dd03a13"&&
            receipt.value("evidenceHash")==SU::hash(raw)&&receipt.value("ranges")==QJsonArray{interval(0,38484)},
            "archived actual receipt raw hash and complete half-open scope");
        SU::Grant replay{"fixture-replay-project","fixture-replay-owner","fixture-replay-asset",actualDigest,p,
            {interval(0,38484)},{},[] {return true;}};
        // Archived synthetic native evidence is a replay test, not a fresh
        // producer receipt. Exact hashes above bind the previously actual
        // raw+profile including 640ms strict oracle failure (not waived).
        const auto ref=save(db,replay,raw,{0,38484});
        const auto result=Slice::query(db,replay,{Slice::Mode::Range,{interval(0,38484)}});
        check(result.value("speech").toArray().size()==5&&result.value("speakers").toArray().size()==6,
            "sealed actual native replay rows");
        const auto c=visibleChunk(db,replay,ref,{0,38484},result,{interval(0,38484)});
        const auto actual=links(Link::project({c}));
        check(actual.size()==4&&hasLink(actual,0)&&hasLink(actual,1)&&hasLink(actual,2)&&hasLink(actual,3)&&!hasLink(actual,4),
            "sealed actual raw assignment preserved four of five; overlapping not guessed");
        qInfo()<<"archived actual native replay 4/5 associations; original strict diarization quality red unchanged";
    }
    qInfo()<<"speaker association independent Store and scope assertions passed";
    return 0;
}
