#include "effectdirector.h"
#include "filmbrief.h"
#include <QGuiApplication>
#include <QPainter>

int main(int argc,char **argv){
    QGuiApplication app(argc,argv);
    using namespace EffectDirector;
    require(scoped("每个片段之间都加个合适的转场。"),"口语转场");
    require(scoped("介绍东西时，给这些东西打个介绍标签"),"口语标注");
    require(!scoped("如何添加转场？")&&!scoped("先别加贴纸")&&!scoped("只给选中的片段加贴纸"),"错误授权");
    QJsonArray clips;
    for(int i=0;i<3;++i)clips.append(QJsonObject{{"id",QString::number(i)},{"track","video"},
        {"startMs",i*3000},{"durationMs",3000},{"inMs",500}});
    QJsonObject doc{{"width",1080},{"height",1920},{"fps",30},{"clips",clips}};
    const QJsonObject board{{"cuts",QJsonArray{QJsonObject{{"before",2},{"preset","暖帘"}}}},
        {"labels",QJsonArray{QJsonObject{{"shot",2},{"from",3500},{"to",5500},{"kind","label"},
          {"x",.01},{"y",.4},{"text","物品名"},{"track",QJsonArray{QJsonArray{.5,.48},QJsonArray{.55,.49}}}}}}};
    auto ops=compile(doc,"每两段之间加上转场，给物品打个标签",true,board);
    require(ops.size()==3&&ops.first().toObject()["transitionId"]=="mask-0","未覆盖所有切点");
    const auto tag=ops.last().toObject();
    require(tag["startMs"]==3500&&tag["durationMs"]==2000&&tag["stickerX"].toDouble()>.1&&tag["stickerExit"].toBool(),"时间或位置错误");
    require(compile(doc,"不要加贴纸和转场",true,board).isEmpty(),"禁止新增");
    require(compile(doc,"合适就加转场和贴纸",true,{}).isEmpty(),"可不添加");
    require(compile(doc,"在第3秒的切点加0.3秒的叠化转场",true,board).first().toObject()["durationMs"]==300,"指定时长");
    auto limited=compile(doc,"第一个切点用暖帘转场，第二个切点用圆窗转场。给后面两个镜头加标签",true,board);
    require(limited.size()==3&&limited.at(1).toObject()["transitionId"]=="mask-1","切点与标注范围串扰");
    QJsonObject anchors=board["labels"].toArray().first().toObject();
    const auto request="给后面两个镜头各加一个带进出动画的菜品介绍标签，标签放在食物下方";
    bool incomplete=false;
    try{compile(doc,request,true,board);}catch(const std::exception&){incomplete=true;}
    require(incomplete,"没有逐镜头核对标注");
    auto second=anchors;second["shot"]=3;second["from"]=250;second["to"]=2500;
    auto captioned=doc;
    auto rows=clips;
    rows.append(QJsonObject{{"track","subtitle"},{"startMs",3000},{"durationMs",6000},{"captionY",.77}});
    captioned["clips"]=rows;
    auto checked=compile(captioned,request,true,{{"labels",QJsonArray{anchors,anchors,second}}});
    require(checked.size()==2,"同一镜头重复标注");
    for(auto op:checked){
        const auto y=op.toObject()["stickerY"].toDouble();
        require(y>.63&&y<.68,"没有避开主体或字幕");
    }
    anchors["motif"]=QJsonArray{QJsonArray{.5,0},QJsonArray{0,1},QJsonArray{1,1}};
    anchors["exit"]="shrink";
    const auto custom=compile(doc,"给后两个镜头加一个物品标签",true,{{"labels",QJsonArray{anchors}}}).first().toObject();
    require(custom["stickerMotif"].toArray().size()==3&&custom["stickerExitMode"]==2,"自定义图形和退场");
    const auto limitedOps=compile(doc,"给后面两个镜头加上转场和贴纸，保留前面已经做好的部分。",true,
        {{"cuts",QJsonArray{QJsonObject{{"before",2}},QJsonObject{{"before",3},{"preset","圆窗"}}}},
         {"labels",board["labels"]}});
    require(limitedOps.size()==2&&limitedOps.first().toObject()["atMs"]==6000,"只改最后切点");
    auto across=doc;
    auto overlapping=clips;
    overlapping.append(QJsonObject{{"track","subtitle"},{"startMs",3100},{"durationMs",3200},{"text","商品名称"}});
    across["clips"]=overlapping;
    auto named=anchors;named["text"]="商品名称";named["from"]=100;named["to"]=1600;
    named["purpose"]="identify";named["evidence"]="商品名称";
    auto next=named;next["shot"]=3;
    auto autoOps=compile(across,"按风格剪辑",false,{{"labels",QJsonArray{next,named,named}}});
    require(autoOps.size()==1&&autoOps.first().toObject()["startMs"]==3100,"字幕尾巴跨切点导致重复标注");
    bool refused=false;
    auto single=doc;single["clips"]=QJsonArray{clips.first()};
    try{compile(single,"每个镜头加上转场",true,board);}catch(const std::exception&){refused=true;}
    require(refused,"无切点不可成功");
    QSet<QString> ids;
    for(auto v:Transition::catalog()){
        auto row=v.toObject();
        auto id=row["id"].toString();
        require(!ids.contains(id),"重复转场");ids.insert(id);
        auto draft=doc;
        Transition::apply(draft,{{"atMs",3000},{"transitionId",id}});
        const auto cuts=Transition::cuts(draft);
        require(Transition::cutRows(draft).first().toObject()["transitionId"]==id,"预设丢失");
        if(cuts.first().kind!=Transition::Kind::Graphic)continue;
        auto layer=Transition::renderClips(draft,cuts).first().toObject();
        QImage frame(180,320,QImage::Format_ARGB32_Premultiplied);frame.fill(Qt::transparent);
        QPainter p(&frame);Sticker::paint(p,layer,frame.size(),3000);p.end();
        require(frame.pixelColor(90,160).alpha()>200,id);
    }
    require(ids.size()>=70,"转场数量");
    ids.clear();
    for(auto v:Sticker::catalog()){
        auto id=v.toMap()["id"].toString();
        require(!ids.contains(id)&&Sticker::find(id),"贴纸未注册或重复");ids.insert(id);
    }
    require(ids.size()>=184,"贴纸数量");
    {
        const QJsonObject flower{{"type","addSticker"},{"stickerId","flower"},{"startMs",200},
            {"durationMs",1100},{"stickerScale",.13},{"stickerMotion",1},{"stickerMotionMs",220},
            {"stickerExit",true},{"stickerX",.3},{"stickerY",.4},{"stickerColor","#ffccaa"}};
        auto flower2=flower;flower2["startMs"]=4400;
        auto actual=doc;
        Edit::apply(actual,"addSticker",flower);
        Edit::apply(actual,"addSticker",flower2);
        Edit::apply(actual,"addSticker",tag);
        const auto transition=ops.first().toObject();
        const auto noTransition=actual;
        Transition::apply(actual,transition);
        QJsonArray plan{flower,flower2,tag,transition};
        const auto verify=[&](const QJsonObject &saved,const QJsonArray &steps,const QJsonArray &old=QJsonArray{}){
            return verifiedTags(saved,{{"commands",steps},{"effectStart",0},{"previousTags",old}});
        };
        const auto rejects=[&](const QJsonObject &saved,const QJsonArray &steps){
            try{verify(saved,steps);}catch(const std::exception &){return true;}
            return false;
        };
        const auto layers=verify(actual,plan);
        require(layers.size()==3&&!layers.first().toObject().contains("stickerText"),"无文字贴纸被误判失败");
        require(rejects(noTransition,plan)&&rejects(doc,{flower}),"漏报缺失的转场或贴纸");
        require(rejects(actual,{flower,flower,tag,transition}),"一朵花不能核销两次");
        for(const auto &field:{"startMs","durationMs","stickerMotion","stickerId","stickerText","stickerX"}){
            auto bad=flower;bad[field]=QJsonValue("different");
            require(rejects(actual,{bad,flower2,tag,transition}),"贴纸错配漏报");
        }
        auto wrong=tag;wrong["stickerText"]="错误标签";
        require(rejects(actual,{flower,flower2,wrong,transition}),"标签文案错误漏报");
        const auto id=layers.first().toObject().value("id");
        require(verify(actual,{flower2,tag,transition},{id}).size()==2,"把旧贴纸算入本轮");
        const QJsonObject repair{{"type","setSticker"},{"clipId",id},{"stickerX",.55}};
        Edit::apply(actual,"setSticker",repair);
        require(rejects(actual,plan),"位置不一致未检出");
        plan.append(repair);
        require(verify(actual,plan).size()==3,"已保存的调整应按最后位置核对");
    }
    {
        QJsonObject j{{"prompt","成片30秒，只加字幕，文案：“首稿。”，标题“原题”"},
            {"filmGuides",QJsonArray{"成片改为15秒，恢复配音","文案：“导出视频。第3秒不要字幕。”，标题改成“新题”",
                                     "第3秒的切点加0.3秒的转场","保留原声，不用导出"}}};
        const auto b=FilmBoard::briefFor(j);
        require(b.duration==15000&&b.title=="新题"&&b.voice&&b.captions,"追加要求丢失或覆盖了无关选项");
        require(b.verbatim()=="导出视频。第3秒不要字幕。"&&!b.instruction.contains("导出视频")&&
                !b.instruction.contains("首稿"),"文案混入了指令");
        j["filmGuides"]=QJsonArray{"文案：“第5秒。”，成片改为12秒，标题“导出视频”"};
        const auto quoted=FilmBoard::briefFor(j);
        require(quoted.duration==12000&&quoted.title=="导出视频"&&!quoted.instruction.contains("导出视频"),
                "引号外的时长与标题文字混淆");
        j["filmGuides"]=QJsonArray{"时长自动，文案草稿：“新稿。”","关闭字幕","加上配音"};
        const auto draft=FilmBoard::briefFor(j);
        require(draft.draft&&draft.copy=="新稿。"&&draft.duration==0&&draft.voice&&!draft.captions,"分轮调整失败");
    }
    Edit::apply(doc,"addSticker",tag);
    const auto layer=doc["clips"].toArray().last().toObject();
    auto coverage=[&](int t){
        QImage f(180,320,QImage::Format_ARGB32_Premultiplied);f.fill(Qt::transparent);
        QPainter p(&f);Sticker::paint(p,layer,f.size(),t);p.end();
        int sum=0;for(int y=0;y<f.height();++y)for(int x=0;x<f.width();++x)sum+=qAlpha(f.pixel(x,y));
        return sum;
    };
    require(coverage(3500)==0&&coverage(4100)>coverage(5460)&&coverage(5500)==0,"退场未生效");
}
