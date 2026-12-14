// Finite owner grammar + actual-document locator. No model or native writes.
#include "mixedownerintent.h"
#include <QCoreApplication>
#include <iostream>
namespace M=MixedOwnerIntent;
static void check(bool ok,const char*msg){if(!ok){std::cerr<<msg<<"\n";std::exit(1);}}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    const QString picture=QStringLiteral("使用全部已识别视频");
    const QString audio=QStringLiteral("将外部音频“field audio.wav”放入旁白轨");
    const QString time=QStringLiteral("音频使用全长，音频从0秒开始");
    const QString gain=QStringLiteral("音频音量为37.5%");
    const QString caption=QStringLiteral("字幕素材“field captions.srt”与该音频配套，字幕从0秒开始，字幕保留原文和原时码");
    const QString action=QStringLiteral("生成一份可编辑草稿");
    const QString consent=QStringLiteral("授权将所选画面摘要、语音估计和字幕原文发送给当前模型");
    const QString prompt=QStringList{picture,audio,time,gain,caption,action,consent,"保留原声","不要自动导出"}.join(u'；');
    const auto syntax=M::parse(prompt);
    if(syntax.state!=M::State::Ready)std::cerr<<"owner parse state="<<int(syntax.state)<<" reason="
        <<syntax.question.toStdString()<<" slots="<<syntax.action<<syntax.allPictures<<!syntax.audio.isEmpty()
        <<syntax.fullAudio<<syntax.zeroAudio<<(syntax.gain>=0)<<syntax.pairedCaption<<syntax.zeroCaption
        <<syntax.originalCaption<<syntax.consent<<"\n";
    // Conjunction before a pairing predicate is never the start of a
    // second literal. A genuine quoted source list still consumes it.
    QStringList literalNames;QString suffix;
    check(M::literals(QStringLiteral("“field captions.srt”与该音频配套"),literalNames,suffix)&&
        literalNames==QStringList{"field captions.srt"}&&suffix=="与该音频配套","literal pairing suffix preserved");
    literalNames.clear();suffix.clear();
    check(M::literals(QStringLiteral("“a.mp4”与“b.mp4”"),literalNames,suffix)&&
        literalNames==QStringList{"a.mp4","b.mp4"}&&suffix.isEmpty(),"explicit literal list remains consumed");
    check(syntax.state==M::State::Ready&&syntax.allPictures&&syntax.track=="voice"&&syntax.gain==.375&&syntax.audio=="field audio.wav"&&
        syntax.caption=="field captions.srt","complete independently consumed mixed owner request");
    const auto row=[](QString id,QString kind,QString name){return QJsonObject{{"id",id},{"kind",kind},{"name",name},
        {"path","/isolated/"+name},{"imported",true},{"durationMs",4000}};};
    auto d=Edit::newDocument("local-private project");
    d["assets"]=QJsonArray{row("v1","video","a.mp4"),row("v2","video","b.mp4"),row("a","audio","field audio.wav"),
        row("s","subtitle","field captions.srt"),row("u","video","unrecognized.mp4")};
    QVariantList rows;
    for(const auto &v:d.value("assets").toArray()){
        const auto x=v.toObject();if(x.value("id")=="u")continue;
        rows.append(QVariantMap{{"assetId",x.value("id").toString()},{"kind",x.value("kind").toString()},{"recognized",true}});
    }
    const auto selection=M::bind(syntax,d,rows);
    check(selection.state==M::State::Ready&&selection.pictures==QVariantList{"v1","v2"}&&selection.audio=="a"&&selection.caption=="s",
        "actual current recognized video set, role identities");
    auto named=prompt;named.replace(picture,"用视频素材「b.mp4」和「a.mp4」");
    auto selected=M::bind(M::parse(named),d,rows);
    check(selected.state==M::State::Ready&&selected.pictures==QVariantList{"v2","v1"},"explicit exact visible names");
    named.replace("b.mp4","unrecognized.mp4");
    check(M::bind(M::parse(named),d,rows).state!=M::State::Ready,"unrecognized video must not be guessed");
    auto dup=d;auto assets=d.value("assets").toArray();assets.append(row("a2","audio","field audio.wav"));dup["assets"]=assets;
    check(M::bind(syntax,dup,rows).state!=M::State::Ready,"duplicate unrecognized native names remain ambiguous");
    auto nonempty=d;nonempty["clips"]=QJsonArray{QJsonObject{{"id","clip"}}};
    check(M::bind(syntax,nonempty,rows).state!=M::State::Ready,"existing draft cannot be replaced");
    for(const auto&field:{picture,audio,time,gain,caption,action,consent}){
        auto invalid=prompt;invalid.replace(field,"");
        check(M::parse(invalid).state!=M::State::Ready,"no role/clock/source/read/edit authority inferred");
    }
    for(const auto&suffix:{"不要剪辑","不要发送字幕原文","同时导出","把第三方项目也剪了","字幕改成新内容","总时长30秒","音频音量改成10%","等我确认后再执行","你觉得如何？","只做方案"}){
        check(M::parse(prompt+"；"+suffix).state!=M::State::Ready,"unknown/contradictory owner clause is not dropped");
    }
    auto wrong=prompt;wrong.replace("0秒开始","2秒开始");
    check(M::parse(wrong).state!=M::State::Ready,"nonzero unsupported clock cannot be rounded");
    auto privateLabel=prompt;privateLabel.replace("field audio.wav","/other/source.wav");
    check(M::parse(privateLabel).state!=M::State::Ready,"path is not local visible-name authority");
    for(const auto&v:{"做个视频","给视频自动生成旁白和字幕","如何使用外部音频和字幕原文制作草稿？","不要生成视频，暂时不用外部音频和字幕原文"}){
        check(M::parse(v).state==M::State::Other,"unrelated picture-only/generation/advice/hold should retain original routing");
    }
    std::cerr<<"MIXED_OWNER_INTENT source_and_roles=1 exact_gain_clock=1 explicit_read_grant=1 no_broad_fallback=1\n";
}
