#pragma once
#include "core/bingeometry.h"
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>

namespace BinGeometryOwner {
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_EMPTY_GEOMETRY_ENABLE")==1&&Edit::binGeometryAvailable();}
struct Geometry {
    int w=0,h=0,fps=0;
    bool portrait=false,fit=false,mentioned=false,invalid=false;
    QString normalize(QString s) const {
        for(auto &c:s)if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));
        return s.trimmed();
    }
    bool absorb(const QString &raw,QJsonObject&node){
        if(!enabled())return false;
        const auto s=normalize(raw);
        static const QRegularExpression ratio(QStringLiteral(R"rx(^(?:(?:画幅|画面比例|比例)(?:设置为|设为|为|是|用)?\s*)?(?:竖屏\s*)?9\s*[:：比]\s*16(?:\s*竖屏)?$)rx"));
        static const QRegularExpression pixels(QStringLiteral(R"rx(^(?:(?:尺寸|画布尺寸|画面尺寸|分辨率|画布|输出尺寸)(?:设置为|设为|为|是|用)?\s*)?([0-9]{1,5})\s*[×xX]\s*([0-9]{1,5})(?:\s*(?:px|像素))?$)rx"),QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression rate(QStringLiteral(R"rx(^(?:(?:帧率|输出帧率)(?:设置为|设为|为|是)?\s*([0-9]{1,3})(?:\s*(?:fps|帧每秒|帧/秒))?|([0-9]{1,3})\s*(?:fps|帧每秒|帧/秒))$)rx"),QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression display(QStringLiteral(R"rx(^(?:(?:画面|所有镜头|每个画面|所有画面)?(?:适应画布|适配画布|完整显示(?:原片|画面)?|完整保留画面|保留完整画面|保留全幅(?:画面)?|保持全画面|完整不裁剪|不要裁剪(?:画面)?|不裁剪(?:画面)?|无裁剪)|fit|no crop|full frame)$)rx"),QRegularExpression::CaseInsensitiveOption);
        if(ratio.match(s).hasMatch()){
            mentioned=true;portrait=true;node={{"portrait",true}};return true;
        }
        if(const auto m=pixels.match(s);m.hasMatch()){
            mentioned=true;const int x=m.captured(1).toInt(),y=m.captured(2).toInt();
            invalid|=x<2||x>8192||y<2||y>8192||x%2||y%2||(w&&(w!=x||h!=y));
            w=x;h=y;node={{"width",x},{"height",y}};return true;
        }
        if(const auto m=rate.match(s);m.hasMatch()){
            mentioned=true;const int v=(m.captured(1).isEmpty()?m.captured(2):m.captured(1)).toInt();
            invalid|=v<1||v>120||(fps&&fps!=v);fps=v;node={{"fps",v}};return true;
        }
        if(display.match(s).hasMatch()){
            mentioned=true;fit=true;node={{"fit",true}};return true;
        }
        return false;
    }
    // Inline one exact numeric output descriptor immediately preceding the
    // artifact noun. Caller still parses the complete residual action root.
    // No arbitrary text/authority is stripped from the owner instruction.
    QString stripInline(const QString&raw,QJsonObject&node){
        if(!enabled())return raw;
        static const QRegularExpression p(QStringLiteral(R"rx(^(?<lead>.*?)(?<geometry>(?:竖屏\s*)?9\s*[:：比]\s*16(?:\s*竖屏)?|[0-9]{1,5}\s*[×xX]\s*[0-9]{1,5})(?<noun>视频|短片|电影|影片|影像|vlog|film|movie|video)$)rx"),QRegularExpression::CaseInsensitiveOption);
        const auto m=p.match(normalize(raw));if(!m.hasMatch())return raw;
        if(!absorb(m.captured("geometry"),node))return raw;
        return m.captured("lead")+m.captured("noun");
    }
    QJsonObject result()const{
        if(!mentioned||invalid||!fit||(!w&&!portrait)||(portrait&&w&&w*16!=h*9))return {};
        QJsonObject out{{"width",w?w:1080},{"height",h?h:1920},{"fit",true}};
        if(fps)out["fps"]=fps;
        return out;
    }
};
}
