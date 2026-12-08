#include "editorskills.h"
#include "common.h"

namespace EditorSkills {
namespace {
struct Skill {
    QString id, name, summary, edit, review;
};
const QList<Skill> &skills() {
    static const QList<Skill> items{
        {"general", "通用剪辑", "按内容编排镜头与声音",
         "先辨别题材和观众要看的信息，再选片。长素材保留有变化的片段，按顺序或动作衔接。能切就切，只给有叙事作用的切点安排转场。",
         "是否达到原始需求，是否有误剪、重复、看不清的画面、画面间隙或欠缺的结尾。"},
        {"vlog", "旅行与日常 Vlog", "动作开场，串起地点、过程和结果",
         "开场用可核对的最精彩动作或有辨识度的画面。用近景、环境全景和过程细节交替推进。移除重复站立、等待和近似镜头。音乐优先轻快纯乐，保留一两个现场声音；节拍有证据时对齐切点，转场用于换视角或段落。",
         "开场是否有内容，镜头有无变化与起承转合，音乐是否盖住现场，转场是否符合运动方向，结尾是否有落点。"},
        {"venue", "探店与体验", "先看特色，再交代空间和体验",
         "有直接代表体验的特色动作时先用它开场，再用一个清楚的目标店招交代对象。让环境、参与动作和少量有区别的产品细节形成过程，有用餐、操作结果或人物反应时优先用它收尾。只有周边画面确实交代到店动线时才留，画面含容易误认的其他商家时避开。相似镜头只留能增加信息的角度，价格、地址、时间从用户事实取值。",
         "首镜有没有明确引出目标体验，醒目招牌会不会使观众认错商家。保留有信息差的镜头，删掉重复特色和无关外景，有可用体验结果时用它收束。核对可见事实与原声，不编造地点、价格和评价。"},
        {"tutorial", "教程与操作演示", "先看结果，按真实步骤展示",
         "开头交代结果，操作按因果和时间顺序。删除等待和无变化重复，但保留手、工具、关键操作和最终结果。步骤编号用简洁角标，需要时用箭头指向画面可核对的位置。",
         "关键步骤是否完整可复现，切点有没有跳过操作，文字有没有挡住手或按钮，结果是否给了足够停留。"},
        {"explainer", "知识与数据解说", "先说问题，再用证据和图示讲明白",
         "开头给出核心问题，再按问题、原因、例子、结论剪。需要比较或趋势时使用 createGraphic 的条形图或折线图，只用来源明确的数据、单位和标签。图表一屏一件事，留阅读时间。",
         "解释是否能跟上，每项数字与单位是否有来源，图表是否易读，旁白是否复述了已经很直观的字幕。"},
        {"interview", "访谈与口播", "保留完整语义，画面服务观点",
         "先找最能代表主题的一句原话，再按观点组织。去掉冗长停顿但保留呼吸与语义。人物原音优先，可用相关补画面盖切口，音乐只做低音量衬托，谨慎使用花哨转场。",
         "观点有没有断章取义，原声是否清楚，人脸与字幕是否清晰，补画面是否与话题相关。"},
        {"showcase", "产品与开箱", "围绕实物展示过程和结果",
         "开头展示完成形态或一个真实使用场景。按开箱、关键细节、上手、结果推进，用特写和手部操作说明功能。可以做简洁名称标注，避免为未证实的性能制作数据或评价。",
         "主要细节是否看清，信息能否核对，标注是否挡住产品，切点有没有漏掉关键一步。"},
        {"action", "运动与精彩集锦", "先给动作看点，再加速推进",
         "选择动作的起势、关键点和结果，运动方向连续时优先动作切，不要重复同一动作。音乐下的重拍或有效声响可强调动作，短推近或甩镜只用于有动势的换场。",
         "高光能否看清起落，动作方向是否顺，节奏有没有拦腰切断动作，变速和音效是否抢戏。"},
        {"story", "剧情与纪实故事", "交代人物与事件，最后给出变化",
         "确定事件的起因、推进、转折和结果，用反应镜头补足信息。时序改变要有线索，留出必要的原声或停顿，场景切换可用叠化。创作只依据现有画面、声音和用户事实。",
         "人物和目标能否看懂，转折在画面或声音里能否找到证据，结尾是否回应开头。"}
    };
    return items;
}
QJsonObject object(const Skill &skill) {
    return {{"id", skill.id}, {"name", skill.name}, {"summary", skill.summary}, {"edit", skill.edit}, {"review", skill.review}};
}
}

QJsonArray catalog() {
    QJsonArray list;
    for (const auto &skill : skills()) list.append(object(skill));
    return list;
}

bool valid(const QString &id) {
    if (id == "auto") return true;
    for (const auto &skill : skills()) if (skill.id == id) return true;
    return false;
}

QJsonObject select(const QString &id, const QString &intent) {
    QString choice = id;
    if (choice == "auto" || choice.isEmpty()) {
        choice = "general";
        if (containsAny(intent, {"探店", "打卡", "体验店"})) choice = "venue";
        else if (containsAny(intent, {"vlog", "日常记录", "旅行日记", "旅游记录"})) choice = "vlog";
        else if (containsAny(intent, {"教程", "步骤演示", "教学", "怎么做", "料理过程"})) choice = "tutorial";
        else if (containsAny(intent, {"科普", "图表", "数据解读", "知识解说"})) choice = "explainer";
        else if (containsAny(intent, {"访谈", "采访", "口播", "播客"})) choice = "interview";
        else if (containsAny(intent, {"产品", "开箱", "测评"})) choice = "showcase";
        else if (containsAny(intent, {"滑雪", "运动", "集锦", "高光", "卡点"})) choice = "action";
        else if (containsAny(intent, {"剧情", "短剧", "纪实", "微电影", "故事"})) choice = "story";
    }
    for (const auto &skill : skills()) if (skill.id == choice) return object(skill);
    return object(skills().first());
}
}
