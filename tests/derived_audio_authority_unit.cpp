#include "derivedaudioauthority.h"
#include "editplan.h"
#include "core/edits.h"
#include "common.h"
#include <QCoreApplication>
#include <iostream>
using namespace DerivedAudioAuthority;
int main(int argc,char**argv){
 QCoreApplication app(argc,argv);
 try{
    struct Case{QString owner;bool music,effect,mix;};
    const QList<Case> tests{
      {"请给这条短片添加轻快背景音乐",true,false,false},
      {"用已缓存的 Quand je serai grand 配乐",true,false,false},
      {"加一段轻快的配乐，其他保持原样",true,false,false},
      {"加配乐，原来的音乐保持原样",true,false,false},
      {"给视频配乐",true,false,false},
      {"图表出现时自己合成一个轻提示音，不要额外下载音效，保留原来的配乐",false,true,false},
      {"整体混音",false,false,true},
      {"添加背景音乐，同时整体混音",true,false,true},
      {"添加背景音乐，原声音量保持不变，不要混音",true,false,false},
      {"给一个短片添加配乐，配乐和旁白留着",true,false,false},
      {"把视频音量设为60%，背景音乐、配音和提示音保留原样",false,false,false},
      {"原来的配乐、音效和旁白音轨不用重新调整",false,false,false},
      {"配乐不要盖过旁白",false,false,false},
      {"保持已有的配乐和语音位置",false,false,false},
      {"既有背景音乐静音",false,false,false},
      {"换一首配乐",false,false,false},
      {"删除背景音乐",false,false,false},
      {"现在先看总时长，下次我再加音乐",false,false,false},
      {"假如以后确认了再给视频添加音乐",false,false,false},
      {"说明命令「配乐、自动混音」",false,false,false},
      {"加字幕不要音乐",false,false,false},
      {"别修改草稿，添加一首音乐",false,false,false},
      {"整体混音，但旁白音量不变",false,false,false},
      {"添加音效，不要修改原有音乐",false,true,false},
      {"怎么给一个视频加配乐",false,false,false},
      {"请改音乐音量到50%",false,false,false},
      {"把原声音量设成70%，整体混音",false,false,false}};
    for(const auto &c:tests){auto d=inspect(c.owner);require(d.music==c.music&&d.effect==c.effect&&d.mix==c.mix,QString("authority: %1 music=%2 effect=%3 mix=%4").arg(c.owner).arg(d.music).arg(d.effect).arg(d.mix));}
    require(!ownerAuthority("对，请把声音调低","上次请添加背景音乐").music,"historical context granted new source");
    require(inspect("换一首配乐").replaceMusic&&!inspect("换一首配乐").music,"replacement is not addition");
    require(inspect("删除背景音乐").removeMusic&&!inspect("删除背景音乐").music,"removal is not addition");
    require(inspect("原来的配乐、音效和旁白音轨不用重新调整").preservedRoles.size()==3,"role scope not preserved");
    auto doc=Edit::newDocument("derived sound fixture");
    Edit::apply(doc,"importAssets",{{"assets",QJsonArray{QJsonObject{{"id","v"},{"kind","video"},{"path","/tmp/fixture.mp4"},{"durationMs",4000},{"hasAudio",true}}}}});
    auto clips=doc["clips"].toArray();const auto id=clips.first().toObject()["id"];
    QJsonObject volume{{"type","volume"},{"clipId",id},{"volume",.6}};
    const QString local="把视频声音设为60%，背景音乐、配音和提示音全部维持现在的设置";
    auto result=EditPlan::prepare(doc,{volume},local,true,0);
    require(result==QJsonArray{volume},"host added unrelated audio operations");
    QJsonObject add{{"type","addLibraryAudio"},{"kind","music"},{"query","instrumental"},{"startMs",0}};
    QJsonObject mix{{"type","autoMixAudio"}};
    auto denied=[&](const QJsonArray&cmd,const QString&p){try{EditPlan::prepare(doc,cmd,p,true,0);return false;}catch(...){return true;}};
    require(denied({volume,add},local)||EditPlan::prepare(doc,{volume,add},local,true,0)==QJsonArray{volume},"raw unsolicited music authorized");
    require(denied({volume,mix},local),"raw unsolicited mix authorized");
    result=EditPlan::prepare(doc,{},"添加一段背景音乐",true,0);
    require(result.size()==1&&result.first().toObject()["type"]=="addLibraryAudio","explicit add generated mix or no music");
    result=EditPlan::prepare(doc,{},"添加一段背景音乐，整体混音",true,0);
    require(result.size()==2&&result.first().toObject()["type"]=="addLibraryAudio"&&result.last().toObject()["type"]=="autoMixAudio","explicit add+mix failed");
    require(EditPlan::prepare(doc,{volume},"只调音量",true,0,false,false,"只调音量")==QJsonArray{volume},"local ordinary command changed");
    std::cout<<"PASS "<<tests.size()<<" current-positive audio authority cases plus native prepare controls\n";
    return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
