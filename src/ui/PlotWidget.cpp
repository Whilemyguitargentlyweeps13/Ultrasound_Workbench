#include "PlotWidget.h"
#include <QPainter>
#include <algorithm>
namespace uswb {
PlotWidget::PlotWidget(QWidget*p):QWidget(p){setMinimumHeight(145);setStyleSheet("background:#fff;border:1px solid #e5e7eb;border-radius:10px;");}
void PlotWidget::setSeries(const std::vector<double>&x,const std::vector<double>&y,int s,const QString&t){x_=x;y_=y;selected_=s;title_=t;update();}
void PlotWidget::paintEvent(QPaintEvent*){
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),Qt::white);
    QRectF area=rect().adjusted(48,34,-14,-36);p.setPen(QColor("#252932"));QFont f=font();f.setWeight(QFont::DemiBold);p.setFont(f);p.drawText(QRectF(12,8,width()-24,20),Qt::AlignLeft|Qt::AlignVCenter,title_);
    const bool profile=title_.contains("profile",Qt::CaseInsensitive);double ymin=0,ymax=1;if(!profile&&!y_.empty()){const auto mm=std::minmax_element(y_.begin(),y_.end());ymin=*mm.first;ymax=*mm.second;if(std::abs(ymax-ymin)<1e-9){const double pad=std::max(0.05,std::abs(ymax)*0.1);ymin-=pad;ymax+=pad;}else{const double pad=(ymax-ymin)*0.12;ymin-=pad;ymax+=pad;}}else if(profile){ymin=-60;ymax=0;}
    for(int i=0;i<=4;++i){const double y=area.top()+area.height()*i/4.0;p.setPen(QPen(QColor("#edf0f3"),1));p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));p.setPen(QColor("#737983"));const double value=ymax-(ymax-ymin)*i/4.0;const QString label=QString::number(value,'g',3);p.drawText(QRectF(3,y-8,40,16),Qt::AlignRight|Qt::AlignVCenter,label);}
    p.setPen(QColor("#c9cdd3"));p.drawLine(area.bottomLeft(),area.bottomRight());
    const QString xCaption=profile?"Lateral distance (mm)":"Sound speed (m/s)";p.setPen(QColor("#737983"));p.setFont(font());p.drawText(QRectF(area.left(),area.bottom()+8,area.width(),18),Qt::AlignCenter,xCaption);
    if(x_.empty()||x_.size()!=y_.size()) {p.setPen(QColor("#a0a5ad"));p.drawText(area,Qt::AlignCenter,"Run auto-calibration or load data to see results");return;}
    const double xmin=*std::min_element(x_.begin(),x_.end()),xmax=*std::max_element(x_.begin(),x_.end());auto point=[&](std::size_t i){return QPointF(area.left()+(x_[i]-xmin)/std::max(1e-9,xmax-xmin)*area.width(),area.bottom()-(std::clamp(y_[i],ymin,ymax)-ymin)/(ymax-ymin)*area.height());};
    p.setPen(QPen(QColor("#4f6bed"),2.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));for(std::size_t i=1;i<x_.size();++i)p.drawLine(point(i-1),point(i));for(std::size_t i=0;i<x_.size();++i){p.setPen(Qt::white);p.setBrush(QColor("#4f6bed"));p.drawEllipse(point(i),3.5,3.5);}
    if(selected_>=0&&static_cast<std::size_t>(selected_)<x_.size()){const auto q=point(static_cast<std::size_t>(selected_));p.setPen(QPen(QColor("#e5484d"),1.5,Qt::DashLine));p.drawLine(q.x(),area.top(),q.x(),area.bottom());p.setPen(QColor("#e5484d"));p.drawText(QRectF(q.x()-35,area.top()+2,70,17),Qt::AlignCenter,QString::number(x_[selected_],profile?'f':'f',profile?1:0));}
    p.setPen(QColor("#737983"));p.drawText(QRectF(area.left()-10,area.bottom()+1,60,14),Qt::AlignLeft,QString::number(xmin,'f',profile?1:0));p.drawText(QRectF(area.right()-60,area.bottom()+1,60,14),Qt::AlignRight,QString::number(xmax,'f',profile?1:0));
}
}
