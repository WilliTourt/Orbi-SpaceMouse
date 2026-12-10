#pragma once
#include "HoverButton.h"
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <array>
#include <cmath>
#include <functional>

// Image coordinates use the same projected pivot as joystick-axes.png.
class AxisSelector final : public QWidget {
public:
    std::function<void(int)> selected;
    explicit AxisSelector(QWidget* parent=nullptr,bool overlay=false) : QWidget(parent), drawPhoto(!overlay) {
        const QStringList names={"X","Y","Z","Rx","Ry","Rz"};
        for (int i=0;i<6;++i) {
            auto* b=new HoverButton(names[i],this);
            buttons[i]=b;
            b->setFixedSize(40,40);
            addControlShadow(b, 6, 1.5, 26);
            b->setCheckable(true);
            b->setAutoExclusive(true);
            b->setCursor(Qt::PointingHandCursor);
            const QString color=colors[i%3];
            b->setStyleSheet(QString("QPushButton{border:2px solid %1;border-radius:20px;padding:0;background:%2;color:%3;font-weight:500;} QPushButton:checked,QPushButton:hover{border:3px solid white;}").arg(color,i<3?color:"#252a30",i<3?"#151a21":color));
            connect(b,&QPushButton::clicked,this,[this,i]{ if(selected) selected(i); });
        }
    }
    bool backgroundAt(const QPoint& pos) const {
        const QRectF r=frame();
        if(!r.contains(pos))return true;
        const QPointF d=pos-r.topLeft();
        const int x=qBound(0,int(d.x()*silhouette.width()/r.width()),silhouette.width()-1);
        const int y=qBound(0,int(d.y()*silhouette.height()/r.height()),silhouette.height()-1);
        return silhouette.pixelColor(x,y).alpha()<100;
    }
    void clearSelection() {
        for(auto b:buttons){b->setAutoExclusive(false);b->setChecked(false);b->setAutoExclusive(true);}
    }
protected:
    void resizeEvent(QResizeEvent*) override {
        for(int i=0;i<6;++i)
            buttons[i]->move(point(i,45).toPoint()-QPoint(20,20));
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        if(drawPhoto)p.drawPixmap(frame(),photo,photo.rect());
        for(int i=0;i<6;++i){
            p.setPen(QPen(QColor(colors[i%3]),2));
            if(i<3)p.drawLine(origin(),point(i,0));
            else {
                QPainterPath path(point(i,13));
                for(int angle=15;angle<=77;angle+=2) path.lineTo(point(i,angle));
                p.drawPath(path);
            }
        }
        p.setBrush(Qt::white);p.setPen(Qt::gray);p.drawEllipse(origin(),4,4);
    }
private:
    bool drawPhoto;
    QRectF frame() const {
        QSizeF s=photo.size();s.scale(size()*.95,Qt::KeepAspectRatio);
        return QRectF((width()-s.width())/2,(height()-s.height())/2,s.width(),s.height());
    }
    QPointF origin() const {auto r=frame();return r.topLeft()+QPointF(r.width()*.5,r.height()*390/840);}
    QPointF point(int i,int degrees) const {
        static const QPointF dirs[]={{.707107,.541675},{-.707107,.541675},{0,-.642788}};
        QPointF v;
        if(i<3)v=dirs[i]*440;
        else {
            const double t=degrees*.01745329252;
            v=(dirs[(i+1)%3]*std::cos(t)+dirs[(i+2)%3]*std::sin(t))*318;
        }
        return origin()+v*(frame().width()/960);
    }
    const QStringList colors={"#f16578","#9bd048","#62a5f5"};
    QPixmap photo{":/art/joystick-axes.png"};
    QImage silhouette=photo.toImage();
    std::array<QPushButton*,6> buttons{};
};
