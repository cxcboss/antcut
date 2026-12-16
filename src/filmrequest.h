#pragma once
#include <QRegularExpression>
#include <QString>

namespace FilmBoard {
inline QPair<QString,QString> splitScript(const QString &input) {
    // A pasted brief often introduces the actual copy on the next line,
    // after a separate request about narration. Keep that request in scope.
    static const QRegularExpression marker(QStringLiteral(R"((?:原稿|文案(?:初稿|草稿)?|逐字朗读|旁白稿|解说稿|初稿)\h*[：:]\s*|(?:下面|以下|后面)(?:是|为|附上)?[^\r\n：:]{0,18}(?:文案|原稿|旁白稿|解说稿|初稿)[^\r\n：:]*\R\s*|(?:^|\R)\h*(?:文案|旁白稿|解说稿|初稿)\h*\R\s*)"));
    const auto m=marker.match(input);
    if(!m.hasMatch())return {input,{}};
    auto content=input.mid(m.capturedEnd()).trimmed();
    auto instruction=input.left(m.capturedEnd()).trimmed();
    // Outside a quoted script, a trailing export or timing request is an
    // instruction. Unquoted text stays verbatim through the end of the input.
    const QString open=QStringLiteral("“「『\""), close=QStringLiteral("”」』\"");
    const int quote=content.isEmpty()?-1:int(open.indexOf(content.front()));
    if(quote>=0) {
        int end=-1,depth=1;
        for(int i=1;i<content.size();++i){
            if(content[i]==close[quote]){
                if(quote==3&&content[i-1]=='\\')continue;
                if(!--depth){end=i;break;}
            }else if(content[i]==open[quote])++depth;
        }
        if(end>0) {
            instruction+=" "+content.mid(end+1);
            content=content.mid(1,end-1);
        }
    }
    return {instruction,content};
}
inline bool editableDraft(const QString &instruction) {
    static const QRegularExpression flexible(QStringLiteral("初步|初稿|草稿|参考文案|文案参考|可(?:以)?(?:精简|改写|修改)|精简文案|浓缩文案"));
    static const QRegularExpression exact(QStringLiteral("逐字|原文|原样|照读|照念|一字不|全文|完整朗读|(?:不|别|禁止|勿|不得|不许|不能|不要)(?:做|再|进行|擅自|随意)?(?:任何)?(?:修改|改|删|精简|压缩|缩减|调整)"));
    return flexible.match(instruction).hasMatch()&&!exact.match(instruction).hasMatch();
}
inline QString script(const QString &input) {
    const auto parts=splitScript(input);
    return editableDraft(parts.first)?QString{}:parts.second;
}
inline int instructionDuration(const QString &instruction,int requested) {
    static const QRegularExpression length(QStringLiteral(R"((\d{1,4}(?:\.\d+)?)\s*(秒|分钟|s(?:ec(?:ond)?s?)?(?![a-zA-Z0-9_])))"),QRegularExpression::CaseInsensitiveOption);
    // Local clocks (an effect length or a playhead position) do not
    // replace the target runtime. Match only the words next to this number.
    static const QRegularExpression detail(QStringLiteral(
        "(?:第|每(?:个|段|条|一段)?(?:镜头|片段|字幕)?|字幕|转场|贴纸|标签|停留|片头|片尾|淡入|淡出|延迟|提前|开头|结尾|删除|剪掉|去掉|截掉|旁白|配音)"
        "(?:动画|时长|持续|显示|停留|改为|改成|设为|控制在|在|到|用|为|是|约|共|保留|[ ：:]){0,4}$"));
    static const QRegularExpression overall(QStringLiteral(
        "(?:成片|总长|时长|片长|全片|整片|剪成|剪到|控制在|压缩到|缩短到|延长到|改为|改成)"
        "(?:在|约|大约|为|是|共|到|[ ：:]){0,4}$"));
    static const QRegularExpression position("(?:从|到|在|前|后)\\s*(?:大约|约)?$");
    static const QRegularExpression localTime("^(?:处|时添加|时显示|的转场|转场|的字幕|的贴纸)");
    int result=0;
    auto matches=length.globalMatch(instruction);
    while(matches.hasNext()){
        const auto m=matches.next();
        const auto prefix=instruction.mid(qMax<qsizetype>(0,m.capturedStart()-24),qMin<qsizetype>(24,m.capturedStart())).trimmed();
        const bool duration=overall.match(prefix).hasMatch();
        if(detail.match(prefix).hasMatch()||(!duration&&position.match(prefix).hasMatch()))continue;
        if(!prefix.isEmpty()&&prefix.back().isDigit())continue;
        const auto suffix=instruction.mid(m.capturedEnd(),8).trimmed();
        if(localTime.match(suffix).hasMatch())continue;
        const int ms=qBound(500,qRound(m.captured(1).toDouble()*(m.captured(2)=="分钟"?60000:1000)),7200000);
        if(!result || duration)result=ms;
    }
    if(result)return result;
    if(instruction.contains("半分钟"))return 30000;
    return qBound(0,requested,7200)*1000;
}
inline int targetMs(const QString &input,int requested) {
    return instructionDuration(splitScript(input).first,requested);
}
}
