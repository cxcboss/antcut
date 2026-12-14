// Actual imported sources and recognition-manager consent; all visuals confined to
// loopback. Deliberately silent PCM: this is not a spoken-text acceptance gate.
#define main manual_source_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "sourceunderstandingrecognitionview.h"
#include "core/sourceunderstandingtimedtextstore.h"
#include <QtEndian>
namespace C=SourceUnderstandingCatalog;
namespace T=AuthoredTimedTextStore;
namespace V=SourceRecognitionView;
namespace {
void writeFixture(const QString&path,const QByteArray&bytes){
    QFile f(path);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size()&&f.flush(),"fixture write failed");
}
QByteArray wav(){
    QByteArray bytes;
    const auto u32=[&](quint32 v){char b[4];qToLittleEndian(v,b);bytes.append(b,4);};
    const auto u16=[&](quint16 v){char b[2];qToLittleEndian(v,b);bytes.append(b,2);};
    bytes.append("RIFF");u32(36+64000);bytes.append("WAVEfmt ");u32(16);u16(1);u16(1);
    u32(16000);u32(32000);u16(2);u16(16);bytes.append("data");u32(64000);bytes.append(QByteArray(64000,'\0'));
    return bytes;
}
QJsonObject receipt(Store&db,const QString&queue,const QString&aid,const QString&kind){
    const auto i=C::item(C::state(db,queue),aid);
    const auto rid=i.value("localReceiptId").toString(),key=i.value("localCatalogKey").toString();
    const auto r=db.get(C::localReceiptSpace,rid),cat=db.get(C::localCatalogSpace,key);
    require(C::fingerprint(rid)&&C::hash(r)==rid&&cat.value("currentReceiptId")==rid&&
        r.value("modality")==kind&&r.value("binding").toObject().value("asset")==aid,
        "local ledger pointer missing");
    return r;
}
}
#ifndef ANTCUT_LOCAL_QUEUE_FIXTURE_LIBRARY
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"fixture temp unavailable");
        const auto video=makeVideo(tmp,"video","blue"),audio=QFileInfo(tmp.path()).canonicalFilePath()+"/silence.wav",
            srt1=QFileInfo(tmp.path()).canonicalFilePath()+"/authored-a.srt",srt2=QFileInfo(tmp.path()).canonicalFilePath()+"/authored-b.srt";
        writeFixture(audio,wav());
        writeFixture(srt1,"1\n00:00:00,000 --> 00:00:01,500\nprivate-literal-A\n\n2\n00:00:01,000 --> 00:00:02,000\nprivate-literal-B\n");
        writeFixture(srt2,"1\n00:00:02,000 --> 00:00:03,000\nprivate-literal-C\n");
        const auto root=tmp.filePath("library");Endpoint ep;ep.captureImages=true;
        MediaEngine media;Studio studio(root,&media);Store db(root);
        studio.newProject("mixed source fixture");const auto pid=studio.projectId();
        require(studio.saveConnection({{"id","local-queue-loopback"},{"name","mixed loopback"},{"kind","api"},
            {"model","image-model"},{"visionModel","image-model"},{"vision",true},{"visionAuto",false},
            {"endpoint",ep.url().section('?',0,0)}}),studio.error());
        studio.setActiveConnectionId("local-queue-loopback");
        studio.importBinUrls({QUrl::fromLocalFile(video),QUrl::fromLocalFile(audio),QUrl::fromLocalFile(srt1),QUrl::fromLocalFile(srt2)});
        wait([&]{return db.get("documents",pid).value("assets").toArray().size()==4;},"four actual source imports");
        const auto original=db.get("documents",pid);QHash<QString,QString> ids;
        for(auto v:original.value("assets").toArray()){
            const auto row=v.toObject();ids.insert(row.value("path").toString(),row.value("id").toString());
        }
        require(ids.size()==4&&ids.contains(audio)&&ids.contains(srt1)&&ids.contains(srt2),"missing actual local imports");
        const auto before=jobIds(db);
        studio.prepareSourceRecognition("start");
        wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"native consent preparation");
        const auto consent=studio.sourceRecognitionConsent();
        require(consent.value("sourceCount").toInt()==4&&consent.value("videoCount").toInt()==1&&
            consent.value("audioCount").toInt()==1&&consent.value("subtitleCount").toInt()==2&&ep.models.isEmpty()&&jobIds(db)==before,
            "incorrect scope or premature local/remote processing");
        studio.confirmSourceRecognition(consent.value("token").toString());
        QString jid;
        wait([&]{for(auto v:db.list("jobs")){
            const auto j=v.toObject();if(j.value("projectId")==pid&&!before.contains(j.value("id").toString())&&j.contains("sourceUnderstandingQueue")){
                jid=j.value("id").toString();return true;
            }
        }return false;},"actual consent-created job");
        const auto queue=db.get("jobs",jid).value("sourceUnderstandingQueue").toString();
        wait([&]{
            if(ep.pending){
                require(!ep.lastRaw.contains("private-literal")&&!ep.lastRaw.contains(sha(audio).toUtf8())&&!ep.lastRaw.contains(srt1.toUtf8()),
                    "local source leak");
                answerVisual(ep,"blue",sha(video),video);
            }
            return terminal(db.get("jobs",jid));
        },"mixed recognition completion");
        require(db.get("jobs",jid).value("status")=="completed"&&!ep.models.isEmpty()&&db.get("documents",pid)==original,
            "mixed source completion modified the project or sent no actual visual");
        const auto ar=receipt(db,queue,ids.value(audio),"audio_wav");
        require(ar.value("coverageBasis")=="decoded_pcm_interval_only"&&ar.value("observedMs")==2000&&ar.value("cues")==0,
            "native PCM interval not independently recorded");
        const auto audioId=ar.value("producerReceiptId").toString();
        const auto audioReceipt=db.get("sourceUnderstandingCanonicalAudio/v1/receipts",audioId);
        require(C::hash(audioReceipt)==audioId&&audioReceipt.value("canonical").toObject().value("evidence").toObject().value("speech").toArray().isEmpty(),
            "silent audio was not genuine native evidence");
        const auto first=receipt(db,queue,ids.value(srt1),"subtitle_srt"),second=receipt(db,queue,ids.value(srt2),"subtitle_srt");
        require(first.value("coverageBasis")=="authored_cue_union_only"&&first.value("observedMs")==2000&&first.value("cues")==2&&
            second.value("observedMs")==1000&&second.value("authoredClockEndMs")==3000&&second.value("cues")==1,
            "subtitle coverage is not authored interval union");
        for(const auto&r:{first,second}){
            const auto rid=r.value("producerReceiptId").toString();const auto record=db.get(T::receiptSpace,rid);
            const auto grant=record.value("recognitionGrant").toObject();
            require(C::hash(record)==rid&&db.get(T::grantSpace,C::hash(grant))==grant&&
                grant.value("owner")==r.value("binding").toObject().value("owner"),"per-asset native grant not durable");
        }
        const auto view=studio.sourceRecognitionView();require(view.value("processed").toInt()+view.value("partial").toInt()==4,
            "local and visual statuses not reflected in manager");
        // A fresh independent Store reader proves the actual private grant
        // for each authored asset survives the mixed queue; a new scoped
        // query grant is explicit here (not a product chat-query claim).
        {
            Store cold(root);
            const auto aid=ids.value(srt1);const auto row=C::assetRow(cold.get("documents",pid),aid);
            T::Permit q{pid,aid,newId(),C::hash(row),original.value("revision").toInteger(),91,[]{return T::Currentness::Current;}};
            const T::Request req{{0,2000},{1000,1001},{}};
            cold.put("chat/"+pid,q.owner,{{"id",q.owner},{"role","user"},{"analysisOnly",true},{"authoredTimedTextGrant",T::grant(q,req)}});
            const auto result=T::query(cold,q,req);
            require(result.status==T::Status::Ok&&result.cues.size()==2&&result.overlapPresent&&
                result.cues.first().literal=="private-literal-A"&&result.cues.last().literal=="private-literal-B",
                "actual mixed recognition durable private authored grant and scoped cold Store query");
            require(cold.get("documents",pid)==original,"cold scoped query did not alter public document");
        }
        std::cout<<"mixed source native fixture passed\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}

#endif // ANTCUT_LOCAL_QUEUE_FIXTURE_LIBRARY
