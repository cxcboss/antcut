#pragma once
#include <QRegularExpression>
#include <QSet>
#include <QString>

// This is a host-side guard, not an LLM instruction. Unknown requests retain the
// normal planner. Recognize only positive edit directives or explicit consultation.
namespace EditRequest {
enum class Kind { Unspecified, Advice, Edit };
inline Kind classify(QString text, bool hasMaterial) {
    // Literal caption text is data, e.g. add subtitle «怎么删除视频？».
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    static const QRegularExpression separator(QStringLiteral("[，,。；;！？!?\\n]+"));
    static const QRegularExpression onlyAnswer(QStringLiteral(
        R"((?:(?:不改|不要动|别动|不动|不要改变)(?:草稿|时间线|项目本身)[了哈吧啊]?\s*$|(?:只说一下|仅需告诉我)|只(?:需要|需|要)?(?:回答|解释|说明|建议|分析|(?:文字)?步骤|给(?:我)?(?:建议|方案|步骤))|(?:先|暂时)?(?:不要|别|不用|无需)(?:实际)?(?:操作|执行|改(?:动|草稿|时间线|视频)?|修改(?:草稿|时间线|视频)?)[了哈吧啊]?\s*$|\b(?:explain only|do not (?:edit|apply|execute)|don't (?:edit|apply|execute))\b))"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression question(QStringLiteral(
        R"((?:怎么|如何|怎样|为什么|想知道|教我|讲讲|解释一下|有哪些|有几|剩几|多少|教程|操作步骤|(?:教我|告诉我|给我|解释|说说|说明|查询|列出).{0,18}步骤|的步骤(?:是什么|有哪些|是怎样)?$|步骤(?:是什么|怎么做|有哪些)|操作方法|剪辑建议|剪辑方案|的方案|的建议|会怎样|会怎么样|效果预览|效果怎么样|效果如何|是否能|能否(?:删除|导出|撤销)|说明一下|先告诉我|先说说|查询|会不会|能否(?:告诉|说明|解释)|什么风格|有什么|\b(?:how (?:do|can|to)|what (?:is|are)|why (?:is|are)|explain how)\b))"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression forbidden(QStringLiteral(
        R"(^(?:[其别][他的它]|别处|其余|字幕|音轨|其他轨道|背景音乐|片尾|开头|结尾|旁白|长度)?(?:暂时|先)?(?:不要|不必|不用|无需|先别|别|不改|不动))"));
    static const QRegularExpression proposal(QStringLiteral(R"(^(?:(?:如果|假如|假设).*(?:删|剪|换|改)|.*(?:之前|刚才|上次)(?:已经)?剪得|只看|.*(?:给我|向我|帮我|提个|提几个).*(?:建议|方案|演示方法))[\s\S]*$)"));
    static const QRegularExpression ordinalAction(QStringLiteral(R"((?:^|帮我|给我|直接|请)(?:删除|删掉|移除|剪短|缩短|剪长|延长)(?:第[零一二两三四五六七八九十百0-9]+(?:个|段)|选中|当前|这[一段个些]))"));
    static const QRegularExpression directive(QStringLiteral(
        R"((?:(?:添加|新增|制作|创建|生成)[^，。！？]{0,24}(?:贴纸|花字)|剪给.{1,12}看|(?:只|请|帮我|给我)?加(?:一行|一条|个|上)?[^，。！？]{0,10}字幕|剪[快慢]点|画面(?:再|更)?生动一点|整片(?:再|更)?紧凑一点|把节奏变[快慢]|(?:请|帮我)加一点淡[入出]|剪得|剪紧|剪松|剪短|剪长|剪一下|剪一[版段条]|帮我剪|给我剪|来剪|剪辑(?:一下|视频|片段)|(?:按|照|依照).{0,24}风格.{0,6}剪|(?:变|调|改)(?:成|为|到).{0,10}(?:倍速|速度|秒|帧)|(?:再|稍微|稍稍|节奏|动作|速度).{0,5}(?:快|慢|短|长)[一点些]|(?:把|将|给|让|只把|就).{0,35}(?:加速|减速|缩短|延长|加.{0,6}字幕|删掉|删除|静音|移除|改成|改为|剪|挪|调低|调高|调亮|换成)|(?:开头|结尾|镜头|片段|节奏).{0,12}(?:向[前后]挪|缩短|延长|加速|减速)|(?:请|直接|麻烦|先|帮我|^)(?:修剪|裁剪|分割|删掉|删除|添加|加上|修改|调整|加速|减速|缩短|延长|静音|切掉|去掉|移除|替换|压缩).{0,35}(?:视频|片段|镜头|字幕|配音|旁白|音轨|贴纸|转场|时间线|秒|帧)|\b(?:trim|shorten|split|speed up|slow down|remove|delete|add subtitles?)(?:\s+(?:it|this|that|the|my|clip|shot|to|video)|$)))"),
        QRegularExpression::CaseInsensitiveOption);
    Q_ASSERT(literal.isValid() && separator.isValid() && onlyAnswer.isValid() &&
             question.isValid() && forbidden.isValid() && directive.isValid() && proposal.isValid() && ordinalAction.isValid());
    text.replace(literal, QStringLiteral(" 引文 "));
    static const QRegularExpression globalHold(QStringLiteral(
        R"(^(?:现在|暂时|先)?(?:别动|别改|不执行|不要执行|别操作|不操作|不要动工程|不要动时间线|不改草稿|不要改草稿|只看|仅预览)[了哈吧啊]?$)"));
    static const QRegularExpression askView(QStringLiteral(
        R"((?:你觉得我应该|可不可以删除|该不该|删不删|比较好|给我你的建议|是不是|给个分镜方案|[:：]只(?:需|要)?文字步骤))"));
    static const QRegularExpression directFollowup(QStringLiteral(
        R"((?:(?:^稍微|^请|^)再(?:丰富|有趣|生动)(?:一点|一些)$|直接剪$|帮我改$|缩短[开片]头|片尾再短|节奏(?:更快|变慢|放慢|放快)|调小一点|加(?:个|点|一下)淡[入出]|让画面更明快))"));
    static const QRegularExpression scopedExport(QStringLiteral(R"(^(?:先|暂时)?(?:不要|别|不|无需|不用)(?:导出|发出|发布|下载音效|(?:加|用)?(?:配乐|音乐)|上传)[了吧啊]?$)"));
    static const QRegularExpression applyCut(QStringLiteral(R"((?:风格|用.{0,15}解说|照.{0,15}解说)剪辑|剪辑这.{0,6}(?:视频|镜头|段)|按.{0,15}风格剪)"));
    bool read = false, edit = false, prohibit = false, scopedConstraint = false;
    const auto clauses = text.split(separator, Qt::SkipEmptyParts);
    for (const auto &part : clauses) {
        const auto clause = part.trimmed();
        static const QRegularExpression scoped(QStringLiteral(R"(^(?:其他|其它|其余|别的|只是.{0,6}不|字幕|长度|转场|音乐|旁白|片尾|开头|音轨|背景音乐))"));
        static const QRegularExpression preserveSticker(QStringLiteral(R"(^(?:不要|别|不用)(?:动|改动?|修改|调整)(?:已有|现有|原有|之前)的?(?:贴纸|花字)$)"));
        if (scopedExport.match(clause).hasMatch() || preserveSticker.match(clause).hasMatch()) { scopedConstraint = true; continue; }
        if (globalHold.match(clause).hasMatch()) { prohibit = true; continue; }
        if (onlyAnswer.match(clause).hasMatch() && !scoped.match(clause).hasMatch()) { prohibit = true; continue; }
        // "能不能帮我删掉…" asks for action; "能否删除/是否支持删除" asks about capability.
        static const QRegularExpression ability(QStringLiteral(R"(^(?:请问)?(?:我|用户|这个软件|这里|这里面)?(?:能否|能不能|可不可以|可以不可以|是否|能|可以).*(?:吗$|么$|删除|导出|剪辑|撤销|支持))"));
        static const QRegularExpression doIt(QStringLiteral(R"((?:帮我|替我|给我|请你|麻烦你)(?!解释|说明|看看|讲讲|分析|确认|查|说|回答|写教程)|直接(?:执行|删|改|剪))"));
        if (ability.match(clause).hasMatch() && !doIt.match(clause).hasMatch()) { read = true; continue; }
        if (proposal.match(clause).hasMatch() || askView.match(clause).hasMatch() || question.match(clause).hasMatch()) { read = true; continue; }
        if (clause.endsWith("前") || clause.endsWith("之前")) continue; // conditional, not an order
        if (forbidden.match(clause).hasMatch() || clause.startsWith("我不要") || clause.startsWith("我不想")) { read = true; continue; }
        if (directive.match(clause).hasMatch() || ordinalAction.match(clause).hasMatch() || applyCut.match(clause).hasMatch() ||
            (hasMaterial && directFollowup.match(clause).hasMatch())) edit = true;
    }
    if (prohibit) return Kind::Advice;
    if (edit) return Kind::Edit; // an empty draft still needs a truthful outcome or clarification
    return (read || (scopedConstraint && clauses.size()==1)) ? Kind::Advice : Kind::Unspecified;
}
inline bool exportOnly(const QString &text) {
    static const QRegularExpression requested(QStringLiteral(
        R"(^(?:(?:请|帮我|给我|只|仅|直接|麻烦|现在)\s*)*(?:(?:把|将)(?:现在的|当前的?|这[个条段])?(?:项目|视频|成片|草稿))?导出\s*(?:一[份个条]|当前的?|这[个条段])?(?:项目|视频|成片|文件|草稿)?\s*(?:[Mm][Pp]4)?$)"));
    static const QRegularExpression freeze(QStringLiteral(
        R"(^(?:但|并|先)?(?:不要|不|别|不用|无需)(?:改(?:动)?|修改|调整|动)(?:任何|原|现在的|当前)?(?:剪辑|工程|项目|草稿|时间线|视频)$)"));
    static const QRegularExpression split(QStringLiteral("[，,。；;！!\\n]+"));
    bool wanted=false;
    for (const auto &part : text.split(split,Qt::SkipEmptyParts)) {
        const auto c=part.trimmed();
        if (requested.match(c).hasMatch()) wanted=true;
        else if (!freeze.match(c).hasMatch()) return false;
    }
    return wanted;
}
inline int splitExportCount(const QString &text) {
    // Slicing output files need not alter the source draft. Only match the
    // standalone operation, never "先改字幕，再分段导出".
    static const QRegularExpression segments(QStringLiteral(
        R"(^(?:(?:请|帮我|直接|把|将|当前|这[个条段]|原|整[段个])\s*)*(?:视频|片段|素材)(?:分|剪|切)(?:为|成)?([0-9]{1,3}|[一二两三四五六七八九十])段(?:并|再|后)?分别导出[。！!\s]*$)"));
    const auto count = segments.match(text.trimmed()).captured(1);
    if (count == "两") return 2;
    const auto cn = QStringLiteral("一二三四五六七八九十");
    const int index = count.size() == 1 ? cn.indexOf(count) : -1;
    return index >= 0 ? index + 1 : count.toInt();
}
inline bool observation(const QString &type) {
    static const QSet<QString> read{"history","listProjects","listStyles","listMemory","listConnections","listSources","usage","search"};
    return read.contains(type);
}
}
