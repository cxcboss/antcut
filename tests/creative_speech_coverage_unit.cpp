// Independent contracts. Mocked source-study records here exercise checking;
// the separate native runner uses real local ASR/vision and actual exports.
#include "creativeauthority.h"
#include "common.h"
#include "core/edits.h"
#include "core/analysisinput.h"
#include "core/store.h"
#include "core/sourceanalysis.h"
#include "media/speechevidence.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QProcess>
#include <QTemporaryDir>
#include <iostream>
namespace {
QJsonObject range(qint64 a,qint64 b){return {{"startMs",a},{"endMs",b}};}
QJsonObject clip(QString aid,QString id,qint64 a,qint64 len,qint64 pos){
    return {{"assetId",aid},{"id",id},{"track","video"},{"inMs",a},{"durationMs",len},{"startMs",pos},{"speed",1},{"volume",1}};
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        QTemporaryDir temp;require(temp.isValid(),"temp");Store db(temp.path());
        QJsonObject doc{{"id","p"},{"revision",0},{"clips",QJsonArray{}}};QJsonArray assets;
        QJsonObject sourceProof;QJsonArray refs;
        for(const auto &id:{QString("a"),QString("b")}){
            const auto f=temp.filePath(id+".mov");
            const QString sig=id=="a"?"1":"-1";
            const auto waves="aevalsrc=exprs='if(between(t,0.3,2.75),0.24*sin(2*PI*390*t),0)|if(between(t,0.3,2.75),"+sig+"*0.24*sin(2*PI*390*t),0)':s=48000:d=8";
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=navy:s=80x48:r=5:d=8",
                "-f","lavfi","-i",waves,"-c:v","mpeg4","-c:a","pcm_s16le","-threads","1","-t","8",f})==0,"make stereo fixture");
            assets.append(QJsonObject{{"id",id},{"kind","video"},{"path",f},{"durationMs",8000},{"hasAudio",true},{"audioStream",0},{"imported",true}});
            const auto signature=analysisFileSignature(f),digest=SourceAnalysis::fileDigest(f,signature);
            sourceProof[id]=QJsonObject{{"sha256",digest},{"signature",signature}};
            auto c=range(270,2800);c["text"]="数值等待核对";c["uncertain"]=true;c["origin"]="local_asr";
            QJsonObject data{{"audio",QJsonObject{{"status","transcribed"},{"factEvidenceVersion",SpeechEvidence::version},{"speech",QJsonArray{c}}}}};
            const QJsonArray ranges{range(0,8000)};const auto ref=SourceAnalysis::save(db,digest,ranges,data,f,signature,true);
            refs.append(QJsonObject{{"assetId",id},{"signature",signature},{"ref",ref},{"contentId",digest},{"sourceRanges",ranges},{"path",f}});
        }
        doc["assets"]=assets;
        const QString prompt="把素材剪成8秒短片，保留完整发言，保持原声音量，不要导出";
        qunsetenv("ANTCUT_CREATIVE_SPEECH_COVERAGE_ENABLE");
        require(!CreativeAuthority::freeze(prompt,doc,"turn",true)["speechCoverage"].toBool(),"gate default");
        qputenv("ANTCUT_CREATIVE_SPEECH_COVERAGE_ENABLE","1");
        auto basis=CreativeAuthority::freeze(prompt,doc,"turn",true);require(basis["speechCoverage"].toBool()&&!basis["sourceSpanUnchanged"].toBool()&&basis["sourceGainUnchanged"].toBool(),"speech parsed");
        require(CreativeAuthority::protection("整段原片的声音全量不剪",doc,true)["sourceSpanUnchanged"].toBool(),"source-span parsed");
        require(CreativeAuthority::protection("保留每个人的完整发言",doc,true)["allSpeechCoverage"].toBool(),"all parsed");
        require(!CreativeAuthority::protection("剪成短片，字幕写「完整原话」",doc,true)["speechCoverage"].toBool(),"quoted directive");
        basis["sourceProof"]=sourceProof;basis["speechMargins"]=CreativeAuthority::auditSpeechMargins(basis,[]{return false;});
        require(basis["speechMargins"].toObject().size()==2,"all-channel margin audit unavailable");
        basis["speechStudy"]=CreativeAuthority::bindSpeechStudy(db,basis,refs);basis["speechContractHash"]=CreativeAuthority::speechContractHash(basis);require(CreativeAuthority::speechStudyCurrent(db,basis),"record proof");
        for(const auto &key:{"a","b"}){
            const auto aud=basis["speechMargins"].toObject()[key].toObject();const auto live=aud["ranges"].toArray()[0].toObject()["activity"].toArray();
            require(aud["channels"]==2&&live.size()==1&&live.first().toObject()["endMs"].toInteger()>=2750,"antiphase vanished");
        }
        auto A=clip("a","a1",0,4000,0),B=clip("b","b1",0,4000,4000);
        int checked=0;
        auto test=[&](const QString&caseName,const QJsonObject&f,QJsonArray rows,bool ok){
            auto after=doc;after["clips"]=rows;QString error;
            try{CreativeAuthority::verifyProtected(f,doc,after);}catch(const std::exception &e){error=e.what();}
            require(error.isEmpty()==ok,caseName+": "+error);++checked;
        };
        test("complete incl low-confidence number",basis,{A,B},true);
        test("omit unused source",basis,{A},true);
        auto all=basis;all["allSpeechCoverage"]=true;test("no omit all",all,{A},false);test("all retained",all,{A,B},true);
        auto bad=A;bad["durationMs"]=1800;test("cut speech",basis,{bad,B},false);
        auto full=basis;full["sourceSpanUnchanged"]=true;test("explicit entire source",full,{A,B},false);
        auto oldTrim=doc;oldTrim["clips"]=QJsonArray{A};
        auto fileOnly=CreativeAuthority::protection("整段原片的声音全量不剪",doc,true);auto sameOldTrim=oldTrim;
        bool refused=false;try{CreativeAuthority::verifyProtected(fileOnly,oldTrim,sameOldTrim);}catch(...){refused=true;}require(refused,"old trim counted as full file");
        auto no=basis;no["speechStudy"]=QJsonObject{};test("no speech evidence",no,{A,B},false);
        no=basis;no.remove("speechMargins");test("no native margins",no,{A,B},false);
        bad=A;bad["volume"]=0.;test("muted",basis,{bad,B},false);
        bad=A;bad["speed"]=2.;bad["durationMs"]=2000;test("speed",basis,{bad,B},false);
        bad=A;bad["volume"]=.4;test("gain lock",basis,{bad,B},false);
        bad=A;bad["track"]="audio";bad["id"]="dup";test("doubled audio",basis,{A,B,bad},false);
        bad=A;bad["id"]="dup";test("doubled picture sound",basis,{A,B,bad},false);
        bad=A;bad["audioDetached"]=true;auto sep=A;sep["id"]="d";sep["track"]="audio";sep["separatedFrom"]=A["id"];
        test("exact detached original",basis,{bad,sep,B},true);
        test("split apart",basis,{clip("a","s1",0,1400,0),clip("a","s2",1400,2600,1470),B},false);
        test("equivalent continuous split",basis,{clip("a","s1",0,1400,0),clip("a","s2",1400,2600,1400),B},true);
        // Internal selection requires an independent sentence boundary and
        // an actual quiet gap, not punctuation alone. Synthetic contract rows.
        auto sliced=basis;auto aud=sliced["speechMargins"].toObject(),record=aud["a"].toObject();auto m=range(0,8000);
        m["activity"]=QJsonArray{range(300,1300),range(3000,4200)};record["ranges"]=QJsonArray{m};aud["a"]=record;sliced["speechMargins"]=aud;
        auto facts=sliced["speechStudy"].toObject();record=facts["a"].toObject();auto s1=range(250,1360),s2=range(2980,4210);
        s1["boundaryObserved"]=true;s1["sentenceEnd"]=true;s2["boundaryObserved"]=true;record["speech"]=QJsonArray{s1,s2};facts["a"]=record;sliced["speechStudy"]=facts;
        test("select intact second utterance in same source",sliced,{clip("a","en",2800,1700,0)},true);
        test("truncate selected second utterance",sliced,{clip("a","en",3200,1500,0)},false);
        auto whole=sliced;whole["allSpeechCoverage"]=true;test("all explicitly includes omitted first utterance",whole,{clip("a","en",2800,1700,0),B},false);
        s1["boundaryObserved"]=false;record["speech"]=QJsonArray{s1,s2};facts["a"]=record;sliced["speechStudy"]=facts;
        test("no inventing uncertain sentence boundary",sliced,{clip("a","en",2800,1700,0)},false);
        auto altered=basis;altered["speechMargins"]=QJsonObject{};require(!CreativeAuthority::speechStudyCurrent(db,altered),"mutable margin certificate");
        auto shifted=basis;shifted["speechScope"]=QJsonObject{{"a",QJsonArray{range(0,2000)}},{"b",QJsonArray{range(0,8000)}}};
        test("out-of-authorized ROI",shifted,{A,B},false);
        auto swapped=refs;auto r=swapped[0].toObject();r["contentId"]=QString(64,'f');swapped[0]=r;bool threw=false;
        try{CreativeAuthority::bindSpeechStudy(db,basis,swapped);}catch(...){threw=true;}require(threw,"accepted borrowed digest");
        db.put(SourceAnalysis::dataSpace,refs[0].toObject()["ref"].toString(),{{"audio","changed"}});
        threw=false;try{threw=!CreativeAuthority::speechStudyCurrent(db,basis);}catch(...){threw=true;}require(threw,"stale facts");
        std::cout<<"PASS "<<checked<<" protected-draft outcomes; stereo/antiphase digital margins, owner parsing/default gate, swapped and stale records. No ASR/native export claims from unit.\n";
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
