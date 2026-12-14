#include "rolecompositionowner.h"
#include <iostream>
#include <stdexcept>

// Pure synthetic current-bin data; no fixture file, decoder, model, source
// receipt, existing project, path inspection or persisted native operation.
namespace O=RoleCompositionOwner;
namespace {
void check(bool yes,const QString&message){if(!yes)throw std::runtime_error(message.toStdString());}
QJsonObject row(QString id,QString label,QString kind,int ms=12000,QString mark={}){
    QJsonObject a{{"id",id},{"name",label},{"kind",kind},{"durationMs",ms},{"imported",true}};
    if(!mark.isEmpty())a["libraryAudioKind"]=mark;
    return a;
}
QJsonObject doc(QJsonArray assets){return {{"id","local-draft"},{"revision",7},{"width",1920},{"height",1080},{"fps",30},
    {"fpsAutomatic",true},{"clips",QJsonArray{}},{"assets",assets}};}
QJsonObject mainDoc(){return doc({row("p1","晨潮.mp4","video"),row("p2","雾港.mov","video"),row("a1","访谈.wav","audio",10000,"voice"),
                                 row("s1","整段.srt","subtitle")});}
QString primary(){return "请制作一份8秒的可编辑草稿，先用视频「晨潮.mp4」的0到3秒，然后用视频「雾港.mov」的4到9秒，"
    "旁白「访谈.wav」取原音频1秒到7秒放在时间线1秒音量80%，字幕素材「整段.srt」保留原文和原时码整体偏移500毫秒，"
    "画布尺寸1080×1920，帧率25fps，保留视频原声，不加音乐，不重新生成字幕，不自动导出";}
QJsonObject picture(QString id,qint64 at,qint64 in,qint64 n){return {{"assetId",id},{"timelineStartMs",at},{"sourceInMs",in},{"durationMs",n}};}
QJsonObject audio(QString id,QString purpose,QString track,qint64 at,qint64 in,qint64 n,double gain){
    return {{"assetId",id},{"purpose",purpose},{"track",track},{"timelineStartMs",at},{"sourceInMs",in},{"durationMs",n},{"gain",gain}};
}
QJsonObject cap(QString id,qint64 offset){return {{"assetId",id},{"timelineOffsetMs",offset},{"preserveAll",true}};}
QJsonObject canvas(int w,int h,int fps,bool dims,bool rate){return {{"width",w},{"height",h},{"fps",fps},{"resizeDimensions",dims},{"fixFPS",rate}};}
QJsonObject ready(const QString&s,const QJsonObject&d,const QStringList&selection={}){
    const auto before=d;const auto r=O::authorize(s,d,selection);
    check(r.state==O::State::Ready&&r.question.isEmpty()&&!r.schedule.isEmpty(),QStringLiteral("expected Ready: ")+s+" / "+r.question);
    check(d==before,"pure, no document writes");
    check(r.schedule.size()==6&&!r.schedule.contains("sources")&&!r.schedule.contains("owner")&&!r.schedule.contains("receipt"),"local schedule only");
    const auto protect=r.schedule.value("protections").toObject();
    check(protect.size()==4&&protect.value("preserveSourceAudio")==true&&protect.value("noGenerated")==true&&protect.value("noExport")==true,"fixed native protections");
    for(const auto&v:r.schedule.value("captions").toArray()){
        const auto c=v.toObject();check(c.size()==3&&!c.contains("cueCount")&&!c.contains("firstCueMs")&&!c.contains("maxCueEndMs"),"caption facts reserved for held source discovery");
    }
    return r.schedule;
}
void no(const QString&s,const QJsonObject&d,O::State expected=O::State::NeedsChoice,const QStringList&selection={}){
    const auto before=d;const auto r=O::authorize(s,d,selection);
    check(r.state==expected&&r.schedule.isEmpty()&&(expected==O::State::Other?r.question.isEmpty():!r.question.isEmpty()),"expected no schedule: "+s+" / "+r.question);
    check(d==before,"no rejected mutation");
}
QString replacement(QString s,const QString&from,const QString&to){check(s.contains(from),"bad test mutation");return s.replace(from,to);}
}
int main(){try{
    auto d=mainDoc();auto s=primary();
    const auto a=ready(s,d);
    check(a["pictures"]==QJsonArray{picture("p1",0,0,3000),picture("p2",3000,4000,5000)},"named source ranges and contiguous picture placement");
    check(a["audio"]==QJsonArray{audio("a1","voice","voice",1000,1000,6000,.8)},"independent voice source and timeline clocks");
    check(a["captions"]==QJsonArray{cap("s1",500)},"authored offset independent of original cues");
    check(a["totalMs"]==8000&&a["canvas"]==canvas(1080,1920,25,true,true)&&a["protections"].toObject()["noMusic"]==true,"exact total, dimensions, fps and protections");

    const auto d2=doc({row("v3","石桥.mp4","video"),row("v4","街灯（旧版，勿删？）.mov","video"),
                       row("o1","潮声","audio"),row("t7","长诗.srt","subtitle")});
    const auto c=ready("把当前项目的素材按以下顺序制作草稿，视频石桥.mp4的二点五秒到五秒，"
      "视频「街灯（旧版，勿删？）.mov」的前两秒半，原始音频「潮声」从源时间半秒开始持续三秒放到时间线一秒，"
      "字幕「长诗.srt」原文和原时码不变整体偏移零秒，总时长5秒，画幅9:16",d2);
    check(c["pictures"]==QJsonArray{picture("v3",0,2500,2500),picture("v4",2500,0,2500)},"decimal Chinese / half suffix / unquoted delimiter and literal punctuation");
    check(c["audio"]==QJsonArray{audio("o1","source_audio","audio",1000,500,3000,1)},"native original audio unity only on explicit original audio");
    check(c["canvas"]==canvas(1080,1920,30,true,false),"ratio alone must not fix frame rate");

    const auto d3=doc({row("a","蓝门","video"),row("b","云桥","video"),row("fx","风铃声","audio",12000,"effect"),
                      row("m","雨后","audio",12000,"music"),row("voice","采访","audio",12000,"voice"),row("sub","全篇原句（第一行；第二行）.srt","subtitle")});
    const QString three="创建一个视频草稿，第一段视频《蓝门》的源素材00:02.250到00:05.250，第二段视频《云桥》的源素材1秒到4秒，"
        "音效「风铃声」取源音频2秒到4秒放在时间线0秒音量百分之五十，配乐「雨后」取源音频0到2秒放在时间线3秒音量1.2倍，"
        "唯一旁白从源时间2秒开始持续4秒放到时间线1秒音量100%，字幕素材「全篇原句（第一行；第二行）.srt」保留原文和原时码原时码不偏移，"
        "总长六秒，只保留可编辑草稿，帧率二十四fps，不额外添加音乐";
    // The exact protective phrase below is deliberately distinct from a
    // blanket music hold: one explicitly named soundtrack is authorized.
    const auto multi=ready(replacement(three,"只保留可编辑草稿","仅保留可编辑草稿"),d3);
    check(multi["pictures"]==QJsonArray{picture("a",0,2250,3000),picture("b",3000,1000,3000)},"ordinal order and source timecode");
    check(multi["audio"]==QJsonArray{audio("fx","effect","audio",0,2000,2000,.5),audio("m","music","audio",3000,0,2000,1.2),audio("voice","voice","voice",1000,2000,4000,1)},"three independent audio roles and non-overlapping generic lane");
    check(multi["captions"]==QJsonArray{cap("sub",0)}&&multi["canvas"]==canvas(1920,1080,24,false,true)&&multi["protections"].toObject()["noMusic"]==false,"FPS-only must not resize canvas; explicit soundtrack allowed");

    const QString selected="制作草稿，先用当前选中的视频的源素材0到2秒，再用视频「雾港.mov」的后3秒，"
      "旁白「访谈.wav」源入点0秒时长2秒时间线起点1秒保持原音量，总时长5秒";
    auto sel=ready(selected,d,{"p1"});
    check(sel.value("pictures").toArray()==QJsonArray{picture("p1",0,0,2000),picture("p2",2000,9000,3000)}&&sel["canvas"]==canvas(1920,1080,30,false,false),"current selection, source tail, no unrequested geometry");
    no(selected,d,O::State::NeedsChoice,{});no(selected,d,O::State::NeedsChoice,{"foreign"});no(selected,d,O::State::NeedsChoice,{"p1","p2"});
    no(selected,d,O::State::NeedsChoice,{"p1","foreign"});no(selected,d,O::State::NeedsChoice,{"p1","p1"});

    const QString placement="制作可编辑草稿，视频「晨潮.mp4」源素材1000到3000毫秒时间线0到2秒，"
        "视频「雾港.mov」源素材2秒到5秒放在时间线2秒，旁白「访谈.wav」的前两秒放在时间线3秒音量75%，总时长5秒";
    const auto e=ready(placement,d);
    check(e["pictures"]==QJsonArray{picture("p1",0,1000,2000),picture("p2",2000,2000,3000)},"absolute destinations and source units independently explicit");
    check(e["audio"]==QJsonArray{audio("a1","voice","voice",3000,0,2000,.75)},"named source head distinct from placement");

    const QString subtitleOnly="创建草稿，视频「晨潮.mp4」的前3秒，字幕素材「整段.srt」保留原文，字幕保留原时码，"
      "字幕整体向后偏移500毫秒，总时长3秒";
    const auto t=ready(subtitleOnly,d);check(t["audio"].toArray().isEmpty()&&t["captions"]==QJsonArray{cap("s1",500)},"caption-only mixed route retains source video audio, no unrequested audio");

    // A paired source start/length and a possessive authored-caption
    // object grant exactly those fields; they are not destination times.
    const auto naturalDoc=doc({row("scene","山窗.mp4","video"),row("narr","林间访谈.wav","audio",10000,"voice"),
        row("cue","原稿.srt","subtitle")});
    const QString natural="制作可编辑草稿，视频「山窗.mp4」从源素材00:01.250起截取4秒，"
        "旁白「林间访谈.wav」从源音频2秒起取2.5秒放在时间线1秒音量80%，"
        "使用字幕素材「原稿.srt」的原文和原时间码整体向后250毫秒，总时长4秒，保留画面本身的原始音频";
    const auto naturalSchedule=ready(natural,naturalDoc);
    check(naturalSchedule["pictures"]==QJsonArray{picture("scene",0,1250,4000)},"paired visual source start and duration");
    check(naturalSchedule["audio"]==QJsonArray{audio("narr","voice","voice",1000,2000,2500,.8)},"paired audio source start independent of destination");
    check(naturalSchedule["captions"]==QJsonArray{cap("cue",250)},"affirmative authored subtitle with positive exact shift");
    for(const auto&hold:QStringList{"保留原始镜头的音频", "保持原画面声音", "原有视频的声音保持不变", "不要静音原视频素材的音频"}){
        const auto h=ready(replacement(natural,"保留画面本身的原始音频",hold),naturalDoc);
        check(h==naturalSchedule,"equivalent visual-source-owned original sound protection");
    }
    for(const auto&hold:QStringList{"保留原始音频", "保持原声音量", "让原视频声音静音", "删除原始镜头音频", "保留原始镜头音频然后发送源素材"})
        no(replacement(natural,"保留画面本身的原始音频",hold),naturalDoc);

    const QString currentCaption=replacement(natural,"使用字幕素材「原稿.srt」","使用当前选中的字幕素材");
    check(ready(currentCaption,naturalDoc,{"cue"}).value("captions").toArray()==QJsonArray{cap("cue",250)},"selected authored subtitle object");
    no(currentCaption,naturalDoc,O::State::NeedsChoice,{});
    check(ready(replacement(natural,"使用字幕素材「原稿.srt」","采用唯一的字幕素材"),naturalDoc).value("captions").toArray()==QJsonArray{cap("cue",250)},"explicit unique subtitle use");
    check(ready(replacement(natural,"从源素材00:01.250起截取4秒","从00:01.250开始截取4秒"),naturalDoc).value("pictures").toArray()==QJsonArray{picture("scene",0,1250,4000)},"video-local start relation");
    check(ready(replacement(natural,"整体向后250毫秒","，字幕整体向后250毫秒"),naturalDoc).value("captions").toArray()==QJsonArray{cap("cue",250)},"role-scoped shift continuation");
    check(ready(replacement(natural,"的原文和原时间码","的原文和原时间码不变"),naturalDoc).value("captions").toArray()==QJsonArray{cap("cue",250)},"explicit legacy preserve suffix");
    for(const auto&bad:QStringList{
        replacement(natural,"从源音频2秒起取2.5秒","从2秒起取2.5秒"),
        replacement(natural,"从源音频2秒起取2.5秒放在时间线1秒","从源音频2秒开始时间线1秒起取2.5秒"),
        replacement(natural,"起截取4秒","起截取4秒时长4秒"),
        replacement(natural,"起截取4秒","起截取4秒时长3秒"),
        replacement(natural,"起截取4秒","起截取4.0005秒"),
        replacement(natural,"起截取4秒","起截取0秒"),
        replacement(natural,"使用字幕素材","字幕素材"),
        replacement(natural,"使用字幕素材","不要使用字幕素材"),
        replacement(natural,"的原文和原时间码","的原文"),
        replacement(natural,"整体向后250毫秒","整体向前250毫秒"),
        replacement(natural,"整体向后250毫秒","整体向后0秒"),
        replacement(natural,"整体向后250毫秒","整体向后-250毫秒"),
        replacement(natural,"整体向后250毫秒","整体向后0.0005秒"),
        replacement(natural,"整体向后250毫秒","整体向后250毫秒偏移250毫秒"),
        replacement(natural,"整体向后250毫秒","整体向后250毫秒改写原文"),
        replacement(natural,"整体向后250毫秒","整体向后250毫秒，等我确认后再制作"),
        replacement(natural,"保留画面本身的原始音频","删除画面本身的原始音频"),
        replacement(natural,"保留画面本身的原始音频","保持原音频"),
        natural+"，不要修改草稿"
    })no(bad,naturalDoc);

    // Distinguish actual rendered bin label, foreign paths, unknown roles,
    // and ambiguity; duplicate nonimported names cannot be silently ignored.
    auto duplicate=d;auto assets=duplicate["assets"].toArray();assets.append(row("evil","晨潮.mp4","video"));duplicate["assets"]=assets;no(s,duplicate);
    auto wrongName=d;assets=wrongName["assets"].toArray();auto x=assets[0].toObject();x["name"]="重命名";x["fileName"]="晨潮.mp4";x["path"]="/hidden/晨潮.mp4";assets[0]=x;wrongName["assets"]=assets;no(s,wrongName);
    auto duplicateId=d;assets=duplicateId["assets"].toArray();assets.append(row("p2","其他素材","audio"));duplicateId["assets"]=assets;no(s,duplicateId);
    auto generated=d;assets=generated["assets"].toArray();x=assets[2].toObject();x["generated"]=true;assets[2]=x;generated["assets"]=assets;no(s,generated);
    auto wrongRole=d;assets=wrongRole["assets"].toArray();x=assets[2].toObject();x["libraryAudioKind"]="music";assets[2]=x;wrongRole["assets"]=assets;no(s,wrongRole);
    auto nonempty=d;nonempty["clips"]=QJsonArray{QJsonObject{{"id","existing"}}};no(s,nonempty);
    auto uncertain=d3;assets=uncertain["assets"].toArray();assets.append(row("unmarked","未标注声音","audio"));uncertain["assets"]=assets;
    no(replacement(three,"只保留可编辑草稿","仅保留可编辑草稿"),uncertain);

    // Missing or contradictory facts produce no partial schedule. Content
    // feeling/style, full verses creation, unknown operations, and deferred
    // side tasks cannot piggyback on exact timing authority.
    for(const auto&bad:QStringList{
        replacement(s,"的0到3秒","的前2秒"), // picture sum mismatch
        replacement(s,"的4到9秒","的10到15秒"), // media range overflow
        replacement(s,"放在时间线1秒","放在时间线5秒"), // audio exceeds total
        replacement(s,"取原音频1秒到7秒","从1秒开始持续6秒"), // missing source clock
        replacement(s,"放在时间线1秒", ""), // missing placement
        replacement(s,"音量80%", ""), // non-original audio gain not defaulted
        replacement(s,"整体偏移500毫秒", ""), // missing subtitle offset
        replacement(s,"保留原文和原时码", "保留原文"),
        replacement(s,"整体偏移500毫秒","整体提前500毫秒"),
        replacement(s,"画布尺寸1080×1920","画布尺寸1081×1920"),
        replacement(s,"帧率25fps","帧率25.5fps"),
        s+"，画幅16:9",s+"，帧率保持当前",s+"，原声都静音",s+"，让字幕变成红色",s+"，补写完整诗句",
        s+"，直接导出",s+"，再导入另外一个项目的素材",s+"，顺便清除原素材",s+"，发送素材摘要给模型",
        s+"，不要修改草稿",s+"，等我确认后再改",s+"，现在有多少片段？",
        replacement(s,"然后用视频","先用视频"),replacement(s,"的0到3秒","的0.0005秒到3秒"),
        replacement(s,"「晨潮.mp4」","「/hidden/晨潮.mp4」"),replacement(s,"「晨潮.mp4」","「不存在.mp4」"),
        replacement(s,"「晨潮.mp4」","p1")
    })no(bad,d);
    no(replacement(replacement(three,"只保留可编辑草稿","仅保留可编辑草稿"),"不额外添加音乐","不加音乐"),d3);
    no(replacement(replacement(three,"只保留可编辑草稿","仅保留可编辑草稿"),"放在时间线3秒","放在时间线1秒"),d3);
    no("制作草稿，先用视频「晨潮.mp4」的0到3秒，旁白「访谈.wav」取源音频0到2秒放在时间线0秒音量80%",d);
    no("制作草稿，视频「晨潮.mp4」的0到3秒，视频「雾港.mov」的0到5秒，旁白「访谈.wav」取源音频0到2秒放在时间线0秒音量80%，总长8秒",d);
    no("怎么制作这样的草稿，视频源素材0到3秒和音频要怎么配？",d,O::State::Other);
    no("等我确认后再制作草稿，视频源素材0到3秒，字幕整体偏移500毫秒",d,O::State::Other);
    no("不要制作草稿，视频源素材0到3秒，字幕整体偏移500毫秒",d,O::State::Other);
    no("制作草稿，视频「晨潮.mp4」的0到3秒，总时长3秒，保留视频原声",d,O::State::Other);
    no("生成可编辑草稿，用全部已识别视频素材，把外部音频「访谈.wav」放到旁白轨，音频全长，音频从0秒开始，音量100%，"
       "字幕素材「整段.srt」与该音频配套，字幕从0秒开始，字幕保留原文和原时码",d,O::State::Other);
    std::cout<<"PASS private exact role owner syntax, current selectors, dual clocks, protections and fallback matrix\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
