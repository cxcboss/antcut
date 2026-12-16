#pragma once
#include <QPainter>
#include <QJsonObject>
#include <cmath>
#include <numbers>

namespace CutArt {
inline void blossom(QPainter &p,QPointF center,double size,QColor color) {
    p.save();
    p.translate(center);
    p.setPen(Qt::NoPen);p.setBrush(color);
    for(int i=0;i<5;++i){
        p.drawEllipse(QPointF(0,-.58*size),size*.32,size*.43);
        p.rotate(72);
    }
    p.drawEllipse(QPointF(),size*.12,size*.12);
    p.restore();
}
// Symmetric mattes close completely over the edit. The adjacent frames
// remain in their retained time ranges, including when a shot has no handles.
inline void paint(QPainter &p,const QJsonObject &clip,QSize canvas,qint64 elapsed) {
    const auto id=clip["mask"].toString();
    const auto n=id.section('-',1).toInt();
    const double w=canvas.width(),h=canvas.height(),u=qMin(w,h);
    const double t=double(elapsed)/qMax<qint64>(1,clip["durationMs"].toInteger());
    const auto ease=[](double x){x=qBound(0.,x,1.);return x*x*(3-2*x);};
    const double amount=qMin(t,1-t)*2, v=ease(amount*1.13);
    p.save();p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);
    const QRectF rect(0,0,w,h);
    if(id.startsWith("tone-")){
        static const QRgb shades[]={0xfffee4,0x131521,0xf1f5fe,0xf7cf83,0x102845,0x441c32,0xffb68d,0xba6821,0x092836,0x213529,0x77695b,0xffccc9,0xe2e7e2,0x251d39,0x9ca9b2,0xfff7d2,0xffdcaa};
        auto color=QColor::fromRgb(shades[qBound(0,n,16)]);
        color.setAlphaF(n==16?std::pow(v,3):v);
        p.fillRect(rect,color);
    } else {
        QColor ink(clip["tint"].toString());
        if(!ink.isValid())ink=QColor(n==0?"#991b32":"#193342");
        const QColor paper=ink.lightnessF()>.63?QColor("#31251c"):QColor("#fff2d3");
        p.setBrush(ink);
        if(n==0||n==4||n==5||n==16||n==22){
            const int count=n==0?3:n==16?1:n==22?5:9;
            if(n==5){p.translate(w,0);p.rotate(90);}
            const double width=n==5?h:w,height=n==5?w:h,span=width/count;
            for(int i=0;i<count;++i){
                const auto f=ease((amount-(n==0?std::abs(i-1)*.14:i*.014))/.82);
                p.save();p.translate(i*span,(f-1)*height);
                p.fillRect(QRectF(0,0,span+1,height),i%2?ink:ink.darker(109));
                if(n==0||n==22){
                    p.setPen(QPen(paper,u*.002));
                    for(auto edge:{.035,.965})p.drawLine(QPointF(span*edge,0),QPointF(span*edge,height));
                    if(i==count/2){
                        p.setBrush(Qt::NoBrush);
                        p.drawEllipse(QPointF(span/2,height*.5),u*.113,u*.113);
                        blossom(p,{span/2,height*.5},u*.089,paper);
                    }
                    for(int k=0;k<3;k++)for(int j=0;j<5;j++)
                        p.drawArc(QRectF(j*span/5+k*2,height-span/10+k*2,span/5-k*4,span/5-k*4),0,2880);
                }
                if(n==16)for(int j=0;j<16;++j)for(double x:{.03,.93})
                    p.fillRect(QRectF(x*w,j*h/16,w*.04,h*.035),paper);
                p.restore();
            }
        }else if(n==10||n==11||n==23) {
            for(int i=0;i<8;++i)for(int j=0;j<10;++j){
                const double shift=n==10?((i+j)%2)*.23:n==11?(i+j)*.018:i*.04;
                const double f=ease((amount-shift)/.64);
                p.fillRect(QRectF(w*i/8,h*j/10,w/8+1,(h/10+1)*f),ink);
            }
        }else if(n==6||n==7||n==12||n==21){
            QPolygonF shape{{0,0},{w,0}};
            for(int i=100;i>=0;--i){
                double x=i*.01;
                double slope=n==12?.5+.5*std::sin(9*x):n==7?1-x:n==21?x*x:x;
                shape<<QPointF(x*w,h*(v*1.33-.33*slope));
            }
            p.drawPolygon(shape);
        }else if(n==8||n==9){
            p.fillRect(QRectF(0,0,n==8?w*v/2+1:w,n==9?h*v/2+1:h),ink);
            p.fillRect(QRectF(n==8?w-w*v/2:0,n==9?h-h*v/2:0,w,h),ink);
        }else {
            p.translate(w*.5,h*.5);
            const auto radius=std::hypot(w,h)*.51*v;
            const double pi=std::numbers::pi;
            if(n==13||n==15||n==17){
                const int blades=n==13?1:n==15?2:8;
                if(v>=.999)p.fillRect(QRectF(-w/2,-h/2,w,h),ink);
                const auto r=std::hypot(w,h);
                for(int i=0;i<blades;++i){
                    p.drawPie(QRectF(-r,-r,2*r,2*r),i*5760/blades,qRound(5760*v/blades)+1);
                }
            }else if(n==1||n==3||n==18||n==20){
                if(n==20)p.translate(0,-h*.45*(1-v));
                if(n==18)p.drawEllipse(QPointF(-w*.27,0),radius,radius);
                if(n==18)p.translate(w*.27,0);
                p.drawEllipse(QPointF(),radius,radius);
                if(n==3||n==1){
                    p.setBrush(Qt::NoBrush);p.setPen(QPen(paper,u*.009));
                    p.drawEllipse(QPointF(),radius,radius);
                    if(n==3)p.drawEllipse(QPointF(),radius*.93,radius*.93);
                }
            }else{
                QPolygonF shape;
                int sides=n==2?4:n==24?8:n==19?80:16;
                for(int i=0;i<sides;++i){
                    const double a=2*pi*i/sides;
                    const auto r=radius*(n==19?1.3+.3*std::cos(5*a):n==14?(i%2?1.05:1.85):1.44);
                    shape<<QPointF(r*std::cos(a),r*std::sin(a));
                }
                p.drawPolygon(shape);
                if(n==24)blossom(p,{},radius*.31,paper);
            }
        }
    }
    p.restore();
}
}
