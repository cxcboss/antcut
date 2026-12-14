// Independent future unit gate for the finite directional observation
// grammar. Synthetic placeholder files exercise identity shape only;
// this is not a native media or provider test (see directional_actual).
#include "sourcescopecertificate.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
#include <stdexcept>
namespace {
void check(bool v,const char *s){if(!v)throw std::runtime_error(s);}
QJsonObject range(qint64 a,qint64 b){return {{"startMs",a},{"endMs",b}};}
QJsonObject row(QString id,QString aid,qint64 at,qint64 in,qint64 length){
    return {{"id",id},{"assetId",aid},{"track","video"},{"startMs",at},{"inMs",in},{"durationMs",length}};
}
QJsonObject asset(QString id,QString path){return {{"id",id},{"kind","video"},{"path",path},{"durationMs",5000},{"imported",true}};}
QJsonObject proof(QString prompt,QJsonObject doc,QJsonArray selection={},QString ref={}){
    auto turn=TurnExecutionContract::freeze(prompt,doc,"turn");
    auto binding=ScopeEvidence::bind("project","turn",prompt,doc);
    if(!ref.isEmpty()){
        const auto r=ScopeEvidence::referenceRow(doc,ref);
        binding["referenceTarget"]=ref;binding["referenceKind"]="explicit_selection";
        binding["referenceRowHash"]=ScopeEvidence::snapshotHash(r);
        binding["referenceAssetHash"]=ScopeEvidence::referenceAssetHash(doc,r);
    }
    return SourceScope::freezeFinite(turn,prompt,doc,binding,selection);
}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        QTemporaryDir tmp;check(tmp.isValid(),"isolated identity fixture");
        const auto path=tmp.filePath("first.bin"),peer=tmp.filePath("second.bin");
        for(const auto&f:{path,peer}){QFile file(f);check(file.open(QIODevice::WriteOnly)&&file.write("synthetic")>0,"fixture bytes");}
        const QJsonObject d{{"id","project"},{"revision",2},{"assets",QJsonArray{asset("a",path),asset("b",peer)}},
            {"clips",QJsonArray{row("one","a",0,100,1900),row("two","b",2200,0,3000),row("three","a",5300,2500,1000)}}};
        const QString p="第一段太长了，节奏快一点";
        const auto t=TurnExecutionContract::freeze(p,d,"turn"),c=proof(p,d);
        check(TurnExecutionContract::directional(t)&&!TurnExecutionContract::noMedia(t),"bounded owner speech requires observation");
        check(SourceScope::finiteDirectional(c,t)&&c.value("rowId")=="one"&&
            c.value("ranges")==QJsonObject{{"a",QJsonArray{range(100,2000)}}},"same source reuse cannot widen exact interval");
        for(const auto&phrase:QStringList{"第二个镜头有点拖沓，剪短一些。","请把第二段视频缩短一点。","倒数第一段过长，节奏更快"}){
            const auto turn=TurnExecutionContract::freeze(phrase,d,"turn"),cert=proof(phrase,d);
            check(TurnExecutionContract::directional(turn)&&SourceScope::finiteDirectional(cert,turn)&&
                cert.value("ranges").toObject().size()==1,"novel current finite forms");
        }
        const QString selected="选中的视频太长了，节奏快一些";
        const auto selectedProof=proof(selected,d,QJsonArray{"two"},"two");
        check(selectedProof.value("rowId")=="two"&&selectedProof.value("ranges")==QJsonObject{{"b",QJsonArray{range(0,3000)}}},"actual independently bound selection");
        check(proof(selected,d,QJsonArray{"one","two"},"two").value("ranges").toObject().isEmpty(),"ambiguous selection cannot observe");
        check(proof("第九段太长了，节奏快一点",d).value("ranges").toObject().isEmpty(),"missing ordinal cannot observe");
        for(const auto&bad:QStringList{"如果第一段太长，节奏快一点。","第一段太长，节奏快一点吗？","第一段太长，节奏快一点，先不要改动。",
            "第一段太长，节奏快一点，删除第二段。","第一段和第二段太长，节奏快一点。","节奏快一点，太长了。","字幕写成“第一段太长，节奏快一点”。",
            "第二段播放速度更快一点。","把第二个视频剪成1.5秒。"}){
            const auto turn=TurnExecutionContract::freeze(bad,d,"turn");
            check(!TurnExecutionContract::directional(turn),"unconsumed direction not authorized");
        }
        const auto geometry=TurnExecutionContract::freeze("把第二个视频剪成1.5秒。",d,"turn");
        check(TurnExecutionContract::noMedia(geometry),"numeric geometry unchanged");
        const auto binding=ScopeEvidence::bind("project","turn",p,d);
        const QJsonObject owner{{"id","turn"},{"role","user"},{"text",p},{"turnExecutionContract",t},{"sourceScopeCertificate",c},{"scopeAtSend",binding}};
        const QJsonObject job{{"scope","project"},{"projectId","project"},{"messageId","turn"},{"prompt",p},{"turnExecutionContract",t},
            {"sourceScopeCertificate",c},{"scopeAtSend",binding}};
        check(SourceScope::finiteCurrent(c,t,job,owner,d),"bound source scope current");
        auto drift=d;drift["revision"]=3;check(!SourceScope::finiteCurrent(c,t,job,owner,drift),"draft revision drift");
        auto missing=t;missing.remove("directionalShorten");check(!TurnExecutionContract::identity(missing,job,owner),"old unsealed directional turn cannot be widened");
        const QJsonArray ranges{range(100,2000)};
        QJsonObject native{{"source","Apple Vision · 本地抽帧"},{"nativeVisualEvidenceVersion",NativeVisualEvidence::version},
            {"nativeVisualRanges",ranges},{"segments",QJsonArray{QJsonObject{{"tone","蓝色"},{"startMs",100},{"endMs",2000},{"sampleMs",1000}}}}};
        const QJsonObject ref{{"assetId","a"},{"sourceRanges",ranges},{"path",path},{"signature",analysisFileSignature(path)},
            {"ref","synthetic-reference"},{"contentId",QString(64,QLatin1Char('a'))}};
        check(SourceScope::directionalRecordCurrent(c,d,ref,native),"pure local current record shape");
        auto invalid=native;invalid["source"]="remote model";check(!SourceScope::directionalRecordCurrent(c,d,ref,invalid),"remote observation rejected");
        invalid=native;invalid["audio"]=QJsonObject{{"status","ok"}};check(!SourceScope::directionalRecordCurrent(c,d,ref,invalid),"speech not admitted");
        invalid=native;invalid["segments"]=QJsonArray{QJsonObject{{"tone","蓝色"},{"startMs",0},{"endMs",2000},{"sampleMs",1000}}};
        check(!SourceScope::directionalRecordCurrent(c,d,ref,invalid),"out-of-range native sample rejected");
        invalid=native;invalid["segments"]=QJsonArray{QJsonObject{{"tone","蓝色"},{"startMs",100},{"endMs",2000},{"sampleMs",1000},{"visualProvider","remote"}}};
        check(!SourceScope::directionalRecordCurrent(c,d,ref,invalid),"remote enrichment rejected");
        auto changed=ref;changed["sourceRanges"]=QJsonArray{range(0,5000)};
        check(!SourceScope::directionalRecordCurrent(c,d,changed,native),"record exact range only");
        std::cout<<"directional source contract unit passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
