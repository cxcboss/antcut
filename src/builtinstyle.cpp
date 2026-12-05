#include "studio.h"

namespace {
QJsonObject captionLook(int size, const QString &color, double outline) {
    constexpr double shortEdge1080p = 1080;
    return {{"fontSize", size}, {"fontSizeRatio", size / shortEdge1080p},
            {"color", color}, {"verticalAlign", "bottom"}, {"bold", true}, {"backplate", false},
            {"outlineEnabled", true}, {"outlineColor", "#141414"}, {"outlineWidth", outline},
            {"outlineWidthRatio", outline / shortEdge1080p}, {"outlineJoin", "round"}};
}
} // namespace

void Studio::initializeBuiltInStyles() {
    auto savePreset = [this](QJsonObject style, const QString &localVoice, const QString &onlineVoice) {
        const auto id = style["id"].toString();
        const auto saved = db.get("styles", id);
        // Every manual or learned edit advances the style version and sets updatedAt.
        const bool factorySystemVoice = saved["voicePreset"] == "system" && saved["version"].toInt() == 2;
        if (!saved.isEmpty() && (!saved["builtIn"].toBool() || saved.contains("updatedAt") ||
            (saved["version"].toInt() != 1 && !factorySystemVoice)))
            return;

        auto voice = voiceOption(localVoice);
        if (voice.isEmpty()) {
            const auto online = voiceOption(onlineVoice);
            if (online.value("backend") == "edge" || db.get("connections", "azure-speech")["hasKey"].toBool())
                voice = online;
        }
        if (voice.isEmpty())
            voice = voiceOption("system");
        style["voicePreset"] = voice.value("id").toString();
        style["voice"] = voice.value("name").toString();
        style["builtIn"] = true;
        style["version"] = 3;
        db.put("styles", id, style);
    };

    db.transaction([&] {
        auto plain = db.get("styles", "plain");
        const bool initial = plain.isEmpty();
        const bool oldFactoryVoice = plain["version"].toInt() == 1 && !plain.contains("voicePreset") &&
                                     plain["systemVoice"] == "Tingting" && plain["voice"] == "普通话 · 婷婷" &&
                                     plain["voiceStyleId"].toString().isEmpty() && plain["ttsConnectionId"].toString().isEmpty() &&
                                     plain["cloneModel"].toString().isEmpty() && plain["features"].toObject().isEmpty();
        if (initial || oldFactoryVoice) {
            if (initial)
                plain = {{"id", "plain"}, {"name", "自然解说"}, {"writing", "如实描述画面，使用简短自然的中文。"},
                         {"pace", "自然，给动作留白"}, {"systemVoice", "Tingting"}};
            const auto option = voices.first().toMap();
            plain["voicePreset"] = option.value("id").toString();
            plain["voice"] = option.value("name").toString();
            plain["version"] = plain["version"].toInt() + 1;
            db.put("styles", "plain", plain);
        }

        savePreset({{"id", "kids-craft"}, {"name", "儿童手工"},
                    {"writing", "像带小朋友一起做手工。一句讲一个可见步骤，先说动作，再交代材料、位置和变化。成品揭晓时呼应开场。剪刀或热胶出现时提醒请大人帮忙。"},
                    {"writingExample", "猜猜这张纸会变成什么？先沿着线折一下，再把两只耳朵撑开。看，纸兔子站起来啦！"},
                    {"pace", "逐步推进，折叠、粘贴等关键动作与成品展示留白"},
                    {"editNotes", "把准备材料、关键操作和成品按顺序串起来。缩短重复涂抹或等待过程，保留手和工具第一次完成动作的特写。"
                                  "按步骤出字幕，避开手部和操作区域，成品镜头留足观察时间。"},
                    {"features", QJsonObject{{"rateWPM", 175}}}, {"captionStyle", captionLook(54, "#ffe063", 4)}},
                   "antbot:xiaojiejie", "azure:zh-CN-XiaoxiaoNeural");

        savePreset({{"id", "shop-visit"}, {"name", "探店博主"},
                    {"writing", "用第一人称口语，从店里最有记忆点的画面开场。讲看得见的环境、出品和细节。口味、价格、优惠与推荐只依据素材中的明确证据，省略无依据的背书。"},
                    {"writingExample", "我进门先看到这排靠窗的座位。镜头转到吧台，店员刚把面包摆上来，掰开时还冒着热气。"},
                    {"pace", "开场利落，环境短带，出品特写和真实反应留白"},
                    {"editNotes", "开头用最有辨识度的镜头，再用门面或环境交代来处，接制作、出品与体验。省掉走路和等待的重复镜头。"
                                  "让有辨识度的门店原声短暂露出。字幕跟随观察点，避开店名、菜单和商品。"},
                    {"features", QJsonObject{{"rateWPM", 208}}}, {"captionStyle", captionLook(46, "#ffffff", 3)}},
                   "antbot:narrator-shuai", "azure:zh-CN-YunxiNeural");

        // The existing style remains the first result for the shared @儿童 prefix.
        savePreset({{"id", "kids-animation"}, {"name", "儿童动画"},
                    {"writing", "给小朋友讲角色正在做的事。一句只讲一个动作或反应，用短问句和拟声词拉近距离。按画面讲结果，保留角色清楚的对白。"},
                    {"writingExample", "咦，小兔的帽子飞走啦！它跳了一下，没够着。看，小松鼠抱着帽子跑过来啦！"},
                    {"pace", "开场给悬念，动作连贯，笑点和角色反应留一拍"},
                    {"editNotes", "用清楚的角色动作开场，保留行动、反应和结果。裁掉重复镜头，动作起落处换句。"
                                  "给对白、笑点和音效留空。字幕一句一屏，避开角色表情和原画对白。"},
                    {"features", QJsonObject{{"rateWPM", 190}}}, {"captionStyle", captionLook(58, "#a8edff", 4)}},
                   "antbot:nailong", "azure:zh-CN-XiaoyiNeural");
    });
}
