#include "core/edits.h"
#include "typedintent.h"
#include "core/analysisinput.h"
#include <QTemporaryDir>
#include <QProcess>
#include <QCoreApplication>
#include <QJsonDocument>
#include <iostream>
#include <stdexcept>
namespace {
void ck(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
QJsonObject target(QJsonObject d){return d.value("clips").toArray().at(1).toObject();}
QJsonObject withTarget(QJsonObject d,QJsonObject row){auto a=d.value("clips").toArray();a[1]=row;d["clips"]=a;return d;}
QJsonObject fixture(QJsonValue marker,const QString &path){
    QJsonObject d=Edit::newDocument("volume row purity");
    d["id"]="project";d["revision"]=18;d["width"]=320;d["height"]=180;d["fps"]=30;d["formatManual"]=true;d["fpsAutomatic"]=false;
    QJsonArray assets,clips;
    for(int n=0;n<3;++n){
        const auto a=QString("asset-%1").arg(n);
        assets.append(QJsonObject{{"id",a},{"kind","video"},{"durationMs",3000},{"fps",30},{"width",320},{"height",180},{"hasAudio",true},{"path",path},{"contentSignature",analysisFileSignature(path)}});
        QJsonObject c{{"id",QString("clip-%1").arg(n)},{"track","video"},{"assetId",a},{"durationMs",2000},{"inMs",0},{"startMs",2000*n},{"volume",1},{"opaque",QJsonObject{{"null",QJsonValue::Null},{"b",false}}}};
        if(n==1)c.insert("audioDetached",marker);
        clips.append(c);
    }
    d["assets"]=assets;d["clips"]=clips;return d;
}
QJsonObject withGain(QJsonObject d,double gain){auto c=target(d);c["volume"]=gain;return withTarget(d,c);}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","1");
    qputenv("ANTCUT_CLAUSE_AUTHORITY_ENABLE","1");qputenv("ANTCUT_OWNER_ROUTE_ENABLE","1");
    try{
        QTemporaryDir temp;ck(temp.isValid(),"private synthetic fixture directory unavailable");
        const auto path=temp.filePath("volume-actual.mp4");
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        ck(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i","color=blue:s=64x64:r=30:d=3","-f","lavfi","-i","sine=frequency=320:sample_rate=48000:duration=3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","3",path})==0,"synthetic source creation failed");
        ck(!analysisFileSignature(path).isEmpty(),"synthetic source identity missing");
        const QJsonObject journal{{"verified",QJsonArray{}},{"legacy_applied",QJsonArray{}},{"artifact",QJsonValue::Null}};
        for(const auto &marker:QList<QJsonValue>{QJsonValue(QJsonValue::Undefined),QJsonValue::Null,false,true}){
            const auto before=fixture(marker,path);
            auto native=before;
            bool rejected=false;
            try{Edit::apply(native,"volume",{{"clipId","clip-1"},{"volume",.5}});}catch(...){rejected=true;}
            const auto exact=withGain(before,.5);
            const auto basis=TypedIntent::freeze(QStringLiteral("把第2个视频静音"),before,"turn-exact-volume",{},0);
            if(marker==QJsonValue(true)){
                ck(rejected&&native==before,"detached=true native must reject without modifying");
                ck(basis.value("state")!="bound","detached=true typed authority unexpectedly bound");
                continue;
            }
            std::cerr<<"before="<<QJsonDocument(target(before)).toJson(QJsonDocument::Compact).constData()<<" native="<<QJsonDocument(target(native)).toJson(QJsonDocument::Compact).constData()<<"\n";
            ck(!rejected&&native==exact,"native volume changed non-volume field");
            auto same=before;Edit::apply(same,"volume",{{"clipId","clip-1"},{"volume",1}});
            ck(same==before&&Edit::diff(before,same).isEmpty(),"same gain created a change");
            const auto patch=Edit::diff(before,native);
            ck(patch.size()==1&&patch.first().toObject().value("field")=="volume","history not exactly one volume delta");
            auto replay=native;ck(Edit::replay(replay,patch,true)==0&&replay==before,"undo exact failed");
            ck(Edit::replay(replay,patch,false)==0&&replay==native,"redo exact failed");
            if(basis.value("state")!="bound")std::cerr<<QJsonDocument(basis).toJson(QJsonDocument::Compact).constData()<<"\n";
            ck(basis.value("state")=="bound","typed volume binding failed");
            const auto intent=TypedIntent::initialIntent(basis);
            const auto validated=TypedIntent::request(basis,intent,{{"kind","validate"}});
            ck(validated.value("ok").toBool(),"typed validate failed");
            const auto plan=validated.value("result").toObject();
            native=before;Edit::apply(native,"volume",{{"clipId","clip-1"},{"volume",0}});native["revision"]=19;
            ck(TypedIntent::fingerprint(native)==TypedIntent::fingerprint(plan.value("planned_document").toObject()),"native/Rust exact fingerprint differs");
            const auto proof=TypedIntent::request(basis,intent,{{"kind","verify_step"},{"before",before},{"after",native},{"journal",journal},{"index",0}});
            ck(proof.value("ok").toBool(),"typed actual native step rejected");
            auto altered=target(native);
            if(altered.contains("audioDetached"))altered.remove("audioDetached");else altered["audioDetached"]=QJsonValue::Null;
            auto forged=TypedIntent::request(basis,intent,{{"kind","verify_step"},{"before",before},{"after",withTarget(native,altered)},{"journal",journal},{"index",0}});
            ck(!forged.value("ok").toBool(),"exact proof accepted altered optional field");
        }
        // Replay an already-saved historical volume patch containing the
        // former absent->null native default. Do not rewrite the old journal.
        const auto legacyBefore=fixture(QJsonValue(QJsonValue::Undefined),path);
        auto oldRow=target(legacyBefore);oldRow["volume"]=.5;oldRow["audioDetached"]=QJsonValue::Null;
        const auto legacyAfter=withTarget(legacyBefore,oldRow);
        const auto oldPatch=Edit::diff(legacyBefore,legacyAfter);
        auto historical=legacyAfter;
        ck(Edit::replay(historical,oldPatch,true)==0&&historical==legacyBefore,"old materialized-null undo changed");
        ck(Edit::replay(historical,oldPatch,false)==0&&historical==legacyAfter,"old materialized-null redo changed");
        std::cout<<"VOLUME_ROW_PURITY exact absent/null/false, detached rejection, noop, undo/redo, FFI receipts PASS\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
