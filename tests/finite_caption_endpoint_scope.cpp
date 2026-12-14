#include "legacyscoped.h"
#include <QCoreApplication>
#include <iostream>
int main(int argc,char**argv){
 QCoreApplication app(argc,argv);int total=0,fail=0;
 auto check=[&](bool ok,const QString&s){++total;if(!ok){++fail;std::cerr<<"RED "<<s.toStdString()<<"\n";}};
 auto row=[](QString id,qint64 start,QString text){return QJsonObject{{"id",id},{"track","subtitle"},{"startMs",start},{"durationMs",1200},{"inMs",0},{"text",text},{"fontSize",22},{"volume",1.0}};};
 const auto r1=row("caption-a",400,"旧字样"),r2=row("caption-b",2400,"原文");
 const QJsonObject doc{{"id","fixture-project"},{"revision",3},{"assets",QJsonArray{}},{"clips",QJsonArray{r1,r2}}};
 struct Case{QString prompt,literal,id;};
 for(const Case&c:QList<Case>{
   {"把第一条字幕文字变为「新品到货」，开始和结束时间保持。","新品到货","caption-a"},
   {"将第二行字幕更新为「已付款」，开始时刻和结束时刻不变。","已付款","caption-b"},
   {"请把第一行字幕文字设成「票价26元」，起止时刻保持原样。","票价26元","caption-a"},
   {"第一条字幕改成「今日上架」，保持起点和终点。","今日上架","caption-a"},
   {"第一条字幕改成「到店领取」，不要重新转录原声。","到店领取","caption-a"},
   {"第二行字幕变成「准备完成」，字幕时长保持不变。","准备完成","caption-b"},
   {"第一条字幕文字替换成「活动截止」，起点、终点不改。","活动截止","caption-a"}
 }){
   const auto plan=LegacyScoped::compile(doc,c.prompt);const auto cmd=plan.value("command").toObject();
   check(cmd==QJsonObject{{"type","subtitle"},{"clipId",c.id},{"text",c.literal}},"exact independently bound text with explicit timing/source hold: "+c.prompt);
 }
 for(auto p:QStringList{
   "把第一行字幕变为「新文字」，第一行字幕原样保留。",
   "把第一条字幕更新为「新文字」，将时长缩为一秒。",
   "把第一条字幕改成新文字。",
   "把第一条字幕改成「新文字」，另外加上背景音乐。",
   "请解释「把第一条字幕变成新文字」这句话。",
   "把第一条字幕变成「新文字」，原文字不改。",
   "把第一条字幕改成「新文字」，起始时刻保持，第二条字幕另外移动。",
   "等我确认后，把第一条字幕变为「新文字」。"
 }){
   check(LegacyScoped::compile(doc,p).isEmpty(),"no incomplete/ambiguous/contradictory action: "+p);
 }
 auto autoDoc=doc;auto autoRow=r1;autoRow["autoReadingMs"]=1200;autoDoc["clips"]=QJsonArray{autoRow,r2};
 check(LegacyScoped::compile(autoDoc,"第一条字幕变成「这是更长的字幕文字」，起点和终点保持。").isEmpty(),"automatic timing cannot silently change when explicitly protected");
 check(!LegacyScoped::compile(doc,"第一条字幕改成「明确原文」，字幕时间不变。").isEmpty(),"existing exact text path retained");
 std::cout<<"finite caption endpoint scope "<<total-fail<<"/"<<total<<" passed\n";return fail?1:0;
}
