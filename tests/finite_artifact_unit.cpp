#include "finiteartifact.h"
#include "core/edits.h"
#include "common.h"
#include <QGuiApplication>
#include <cstdio>
namespace {
QJsonObject doc(){
    return {{"id","synthetic"},{"revision",5},{"fps",25},{"fpsAutomatic",false},{"formatManual",true},{"width",320},{"height",180},{"assets",QJsonArray{
        QJsonObject{{"id","A1"},{"kind","video"},{"durationMs",4000}},QJsonObject{{"id","A2"},{"kind","video"},{"durationMs",4000}}}},
        {"clips",QJsonArray{
        QJsonObject{{"id","V1"},{"assetId","A1"},{"track","video"},{"startMs",0},{"durationMs",3000},{"inMs",0},{"volume",0.72},{"legacyNull",QJsonValue::Null}},
        QJsonObject{{"id","V2"},{"assetId","A2"},{"track","video"},{"startMs",3000},{"durationMs",3000},{"inMs",0},{"volume",0.85}},
        QJsonObject{{"id","C1"},{"track","subtitle"},{"startMs",100},{"durationMs",1000},{"text","旧字幕"}}}}};
}
QJsonObject change(QJsonObject d,int i,const QString&key,const QJsonValue&v){auto rows=d.value("clips").toArray();auto c=rows.at(i).toObject();c[key]=v;rows[i]=c;d["clips"]=rows;return d;}
}
int main(int argc,char**argv){qputenv("QT_QPA_PLATFORM","offscreen");QGuiApplication app(argc,argv);try{
    using S=FiniteArtifact::Status;const auto d=doc();
    struct P {QString text,title;qint64 start,dur;};
    const QList<P> pos{
        {"请在当前时间线末尾一秒半添加一个文字标签「演示已完成」，保留原画面、字幕和音轨，不导出。","演示已完成",4500,1500},
        {"在当前时间轴第2秒至第3秒新增一条文本标签「样品 A，已确认」，原声和字幕保持不变。","样品 A，已确认",2000,1000},
        {"添加一个文字标签「观察结束」，显示在当前时间线3.5秒到4.5秒，其他片段不动。","观察结束",3500,1000},
        {"在本时间线1200毫秒至2秒加上一条文字贴纸「保留，不导出？」；不导出。","保留，不导出？",1200,800},
        {"在当前时间线2到3秒放置文字标签“进度 70%”。","进度 70%",2000,1000},
        {"添加文字标签『完全独立』在当前时间轴最后半秒显示。","完全独立",5500,500}
    };
    // Preserve original flag independence: pure syntax never mints a permit.
    for(auto flag:{"0","1"}){qputenv("ANTCUT_FINITE_ARTIFACT_ENABLE",flag);
        for(auto c:pos){const auto r=FiniteArtifact::parse(c.text,d);require(r.status==S::Bound&&r.command==QJsonObject{{"type","createGraphic"},{"graphic",QJsonObject{{"kind","label"},{"title",c.title}}},{"startMs",c.start},{"durationMs",c.dur}},"exact complete positive "+c.text);}
        const QStringList neg{"在当前时间线0.5秒到1秒添加文字标签「重叠」。","在当前时间线2秒到3秒添加文字标签「甲」，再静音。",
            "在当前时间线2秒到3秒添加文字标签「甲」，然后导出。","添加文字标签「缺时间」。",
            "在当前时间线5秒到7秒添加文字标签「超出」。","在当前时间线2秒到3秒添加文字标签「甲」并设红色。",
            "在当前时间线2秒到3秒添加文字标签「甲」，不要修改草稿。","在当前时间线2秒到3秒添加文字标签「甲」，再新增文字标签「乙」。",
            "在当前时间线2秒到3秒添加文字标签「两  个空格」。","在当前时间线1 2秒到3秒添加文字标签「不合并数字」。",
            "在当前时间线2秒到3秒添加文字标签「甲」？","在当前时间线2秒到3秒添加文字标签「甲"};
        for(auto text:neg){auto r=FiniteArtifact::parse(text,d);require(r.status!=S::Bound&&r.command.isEmpty(),"unbound "+text);}
        const auto narrowLiteral=QString(30,QChar(0x6587));
        require(FiniteArtifact::parse("在当前时间线2秒到3秒添加文字标签「"+narrowLiteral+"」。",d).status==S::Invalid,"native renderer would elide literal");
        require(FiniteArtifact::parse("在当前时间线2秒到3秒添加文字标签「"+QString(600,QChar(0x6587))+"」。",d).status==S::Invalid,"oversized direct candidate must not fall through");
        for(auto text:QStringList{"如何添加文字标签？","如果明天添加文字标签会怎样？","读取现有字幕","你好"})require(FiniteArtifact::parse(text,d).status==S::NotHandled,"not a direct artifact command");
        auto gap=change(d,1,"startMs",3500);require(FiniteArtifact::parse("在当前时间线2秒到4秒添加文字标签「横跨黑场」。",gap).status==S::Invalid,"black gap");
        auto tail=change(d,2,"durationMs",6800);require(FiniteArtifact::parse("在当前时间线最后2秒添加文字标签「尾部歧义」。",tail).status==S::Invalid,"timeline/film end conflict");
        auto overlap=change(d,2,"startMs",2200);require(FiniteArtifact::parse(pos.at(1).text,overlap).status==S::Invalid,"existing subtitle overlap");
    }
    const auto cmd=FiniteArtifact::parse(pos.at(0).text,d).command;auto after=d;
    const auto label=Edit::applyTimelineAction(after,"createGraphic",cmd);if(label.isEmpty())Edit::apply(after,"createGraphic",cmd);else Edit::updateFrameRate(after);
    const auto patch=Edit::diff(d,after);const auto row=FiniteArtifact::generatedRow(d,after,cmd,patch);
    require(!row.isEmpty(),"actual native pure result");
    auto wrong=change(after,0,"legacyNull",false);require(FiniteArtifact::generatedRow(d,wrong,cmd,Edit::diff(d,wrong)).isEmpty(),"unrelated row mutation");
    wrong=after;wrong["width"]=640;require(FiniteArtifact::generatedRow(d,wrong,cmd,Edit::diff(d,wrong)).isEmpty(),"format changed");
    wrong=change(after,after.value("clips").toArray().size()-1,"stickerY",0.2);require(FiniteArtifact::generatedRow(d,wrong,cmd,Edit::diff(d,wrong)).isEmpty(),"unapproved layout");
    std::puts("finite artifact unit exact grammar, role/geometry and native row controls");return 0;
}catch(const std::exception&e){std::fprintf(stderr,"finite artifact unit: %s\n",e.what());return 1;}}
