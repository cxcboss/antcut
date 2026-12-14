#include "promptcreativeinterpretation.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>
namespace I=PromptCreativeInterpretation;
static void check(bool b,const char*msg){if(!b)throw std::runtime_error(msg);}
static QJsonObject asset(QString id,QChar mark){
    return {{"id",id},{"kind","video"},{"name",id+".mp4"},{"path","/synthetic/"+id+".mp4"},
        {"imported",true},{"durationMs",6000},{"width",640},{"height",360},{"fps",25},{"contentId",QString(64,mark)}};
}
static QJsonObject owner(const QString&s){return {{"id","private-owner-1"},{"role","user"},{"text",s}};}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try {
        qunsetenv(I::flag);
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
        qputenv("ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE","1");
        qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");
        const QJsonObject doc{{"id","private-project-2"},{"name","private-project-name"},{"revision",3},
            {"width",640},{"height",360},{"fps",25},{"clips",QJsonArray{}},{"assets",QJsonArray{asset("private-a",u'a'),asset("private-b",u'b')}}};
        const I::Context context{true,true,true,true,true};
        const QString route(64,u'c');
        const QString root="把这些素材剪成一条旅行短片";
        const QString delegated=root+"，镜头数量和节奏由你安排";
        check(!I::enabled()&&!I::compile(owner(delegated),doc,route,context),"default off");
        qputenv(I::flag,"1");
        // Natural combinations; no old blind inputs. Whole-source authority
        // still comes from the independent owner parser, never model output.
        struct Example{QString raw;bool positive;};
        const QList<Example> examples{
            {delegated,true},
            {QStringLiteral("用当前素材制作一条宣传片，镜头顺序交给你，时长由你定"),true},
            {QStringLiteral("把已有视频剪成一条短片，取舍和节奏你来决定"),true},
            {QStringLiteral("把这些素材剪成一条宣传片，成片时长4秒，镜头数量和顺序交给你"),true},
            {QStringLiteral("把这些素材剪成一条宣传片，镜头数量由你决定，不添加字幕，不导出"),true},
            {root,false}, // directly supported, no duplicate interpretation
            {QStringLiteral("我想听听怎么把这些素材剪成一条短片，顺序由你决定"),false},
            {QStringLiteral("如果我确认了，把这些素材剪成一条短片，节奏由你决定"),false},
            {QStringLiteral("把这些素材剪成一条短片，节奏由你决定，暂时不要修改草稿"),false},
            {QStringLiteral("把其他项目的素材剪成一条短片，顺序由你决定"),false},
            {QStringLiteral("剪成一条短片，节奏由你决定"),false}, // no explicit current source
            {root+"，节奏由你决定，添加配乐",false},
            {root+"，镜头数由你决定，共2个镜头",false},
            {root+"，节奏由你决定，完整保留原话",false},
            {root+"，节奏由你决定，导出",false},
            {QStringLiteral("把「private-a.mp4」剪成一条短片，节奏由你决定"),false},
            {root+"，顺序由你决定，删除第二段原片",false},
            {root+"，不要用任何素材，节奏由你决定",false}
        };
        int count=0;
        for(const auto&e:examples){
            const auto r=I::compile(owner(e.raw),doc,route,context);
            if(bool(r)!=e.positive)std::cerr<<"case "<<count<<" expected "<<e.positive<<" got "<<bool(r)<<"\n";
            check(bool(r)==e.positive,"independent natural example admission");
            ++count;
        }
        // Real UTF-16 Chinese literals; no ASCII character-class proxy.
        check(I::delegation(QStringLiteral("镜头顺序与片长由你决定"))==QSet<QString>{"order","duration"},"Unicode delegation two fields");
        check(I::delegation(QStringLiteral("选材、节奏和镜头数量交给你"))==QSet<QString>{"selection","pacing","count"},"Unicode delegation three fields");
        check(I::delegation(QStringLiteral("镜头数量及顺序你自己安排"))==QSet<QString>{"order","count"},"Unicode delegation subject and operator");
        check(I::delegation(QStringLiteral("镜头数量和节奏pLL由你安排")).isEmpty(),"unrecognized ASCII injected into Chinese field");
        check(I::delegation(QStringLiteral("镜头数量和时长2秒由你安排")).isEmpty(),"Unicode number hard limit cannot disappear");
        check(I::delegation(QStringLiteral("镜头数量和顺序以及配音由你安排")).isEmpty(),"Unicode unauthorized role cannot disappear");
        check(I::delegation(QStringLiteral("节奏和节奏由你决定")).isEmpty(),"duplicate delegated field refused");
        const auto a=I::compile(owner(delegated),doc,route,context);check(bool(a),"positive local admission");
        check(a.wire==QJsonObject{{"version",1},{"prompt",delegated}}&&!I::K::privateText(a.wire,I::markers(doc)),"exact minimal wire");
        check(I::current(a,owner(delegated),doc,route,context),"private immutable local certificate");
        auto altered=doc;altered["revision"]=4;
        check(!I::current(a,owner(delegated),altered,route,context),"stale revision");
        altered=doc;altered["clips"]=QJsonArray{QJsonObject{{"id","prior"},{"track","video"}}};
        check(!I::compile(owner(delegated),altered,route,context),"existing draft protected");
        auto ctx=context;ctx.recognitionAuthorized=false;check(!I::compile(owner(delegated),doc,route,ctx),"no implicit recognition consent");
        ctx=context;ctx.promptEgressAuthorized=false;check(!I::compile(owner(delegated),doc,route,ctx),"no implicit prompt egress consent");
        ctx=context;ctx.unswitched=false;check(!I::compile(owner(delegated),doc,route,ctx),"no cross-project");
        ctx=context;ctx.emptySelection=false;check(!I::compile(owner(delegated),doc,route,ctx),"no implicit scope from current selected row");
        auto o=owner(delegated);o["retryBinding"]=QJsonValue(QJsonValue::Null);
        check(!I::compile(o,doc,route,context),"persisted conflicting explicit null denied");
        auto span=a.local.value("delegations").toArray().first().toObject();
        const auto field=span.value("field").toString();span["value"]=field=="count"?"balanced":"brisk";
        const QJsonObject good{{"version",1},{"disposition","interpretation"},{"preferences",QJsonArray{span}}};
        const auto hint=I::interpretation(a,good);
        check(hint.value("status")=="advisory"&&hint.value("writeAuthority")==false&&
            !hint.contains("command")&&!hint.contains("hard")&&!hint.contains("source"),"non-authorizing advice");
        auto bad=good;bad["commands"]=QJsonArray{QJsonObject{{"type","export"}}};
        check(I::interpretation(a,bad).isEmpty(),"extra write fields rejected");
        bad=good;bad["scope"]="other-project";check(I::interpretation(a,bad).isEmpty(),"scope escalation rejected");
        auto cell=span;cell["start"]=0;bad=good;bad["preferences"]=QJsonArray{cell};
        check(I::interpretation(a,bad).isEmpty(),"forged owner evidence offset");
        cell=span;cell["field"]="selection";cell["value"]="variety";bad["preferences"]=QJsonArray{cell};
        check(I::interpretation(a,bad).isEmpty(),"model-invented delegation");
        cell=span;cell["value"]="23秒";bad["preferences"]=QJsonArray{cell};
        check(I::interpretation(a,bad).isEmpty(),"model duration constraint forbidden");
        const QJsonObject unknown{{"version",1},{"disposition","uncertain"},{"preferences",QJsonArray{}}};
        check(I::interpretation(a,unknown).value("status")=="uncertain","honest abstention");
        std::cout<<"prompt creative interpretation pure contract; "<<count<<" independent owner scenarios\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
