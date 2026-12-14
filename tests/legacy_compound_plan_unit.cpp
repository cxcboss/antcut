#include "legacycompound.h"
#include "core/sourceanalysis.h"
#include "core/analysisinput.h"
#include "common.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try {
        QTemporaryDir temp;require(temp.isValid(),"fixture root");
        QJsonArray assets,rows;
        for(int i=0;i<3;++i){
            const auto id=QString("asset-%1").arg(i),clip=QString("row-%1").arg(i);
            QFile f(temp.filePath(QString("source-%1.mov").arg(i)));
            require(f.open(QIODevice::WriteOnly)&&f.write("synthetic metadata fixture")>0,"owned fixture");f.close();
            assets.append(QJsonObject{{"id",id},{"kind","video"},{"path",f.fileName()},{"durationMs",6000},
                {"hasAudio",true},{"contentSignature",analysisFileSignature(f.fileName())}});
            rows.append(QJsonObject{{"id",clip},{"track","video"},{"assetId",id},{"startMs",i*4000},
                {"inMs",250},{"durationMs",4000},{"sourceDurationMs",4000},{"speed",1},{"volume",1}});
        }
        const QJsonObject peer{{"id","caption"},{"track","subtitle"},{"startMs",1000},{"durationMs",1200},{"text","peer unchanged"}};
        rows.append(peer);
        const QJsonObject doc{{"id","fixture-project"},{"revision",4},{"width",640},{"height",360},{"fps",25},{"assets",assets},{"clips",rows}};
        const QString owner="第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒，其余内容保持原样";
        const auto plan=LegacyCompound::compile(doc,owner,"owner-turn");
        require(!plan.isEmpty(),"complete independent target compiler");
        const auto steps=plan.value("steps").toArray();
        require(steps.size()==2&&steps.at(0).toObject().value("command")==QJsonObject{{"type","trim"},{"clipId","row-0"},{"inMs",250},{"durationMs",3750}}&&
                steps.at(1).toObject().value("command")==QJsonObject{{"type","trim"},{"clipId","row-1"},{"inMs",750},{"durationMs",3500}},
                "actual native shadow, fixed source offsets, each locator from original");
        QJsonArray proposed;
        for(auto v:steps)proposed.append(v.toObject().value("command"));
        require(LegacyCompound::current(plan,doc,owner,"owner-turn")&&LegacyCompound::candidateMatches(plan,doc,proposed),"valid exact current plan");
        auto wrong=proposed;auto c=wrong.at(1).toObject();c["inMs"]=500;wrong.replace(1,c);
        require(!LegacyCompound::candidateMatches(plan,doc,wrong),"wrong quantity rejected");
        auto shifted=doc;shifted["revision"]=5;
        require(!LegacyCompound::current(plan,shifted,owner,"owner-turn")&&!LegacyCompound::current(plan,doc,owner,"other-turn"),"stale document and turn");
        auto edit=rows;auto first=edit.at(0).toObject();first["volume"]=.6;edit.replace(0,first);shifted=doc;shifted["clips"]=edit;
        require(!LegacyCompound::current(plan,shifted,owner,"owner-turn"),"same-revision drift");
        for(const QString bad:{
            QString("第一段视频剪掉末尾0.25秒，第一段视频开头剪掉0.5秒"),
            QString("第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒，第二段视频保持原样"),
            QString("第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒，自动收拢间隙"),
            QString("第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒，导出视频"),
            QString("第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒，读取其他工程素材"),
            QString("如果第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒"),
            QString("只把第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒"),
            QString("第一段视频剪掉末尾0.25秒，第二段视频开头剪掉9秒")})
            require(LegacyCompound::compile(doc,bad,"owner-turn").isEmpty(),"no partial authorization: "+bad);
        std::cout<<"Independent compound private native shadow fixture passed; no product writes, no actual media.\n";return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
