#pragma once
#include <QApplication>
#include "HoverButton.h"
#include <QWidget>
#include <QPainter>
#include <QPushButton>
#include <QMouseEvent>
#include <functional>
#include <array>

class DevicePhoto : public QWidget {
public:
    std::function<void(int)> selected;
    explicit DevicePhoto(bool sideKeys=false) : keys(sideKeys) {
        if(keys)photo=QPixmap(":/art/side-keys.png");
        silhouette=photo.toImage();
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        for (int i=0;i<4;++i) {
            auto* b=new HoverButton(this);
            buttons[i]=b;
            b->setVisible(!keys || i==1 || i==2);
            b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            b->setObjectName("PartLabel");
            addControlShadow(b);
            connect(b,&QPushButton::clicked,this,[this,i]{selected(i);});
        }
    }
    void setConnected(bool connected) {
        online=connected;
        for(int i=0;i<4;++i)buttons[i]->setVisible(connected && (!keys || i==1 || i==2));
        update();
    }
    bool backgroundAt(const QPoint& pos) const {
        auto r=frame();
        if(!r.contains(pos))return true;
        const QPoint d=pos-r.topLeft();
        const auto c=silhouette.pixelColor(d.x()*silhouette.width()/r.width(),d.y()*silhouette.height()/r.height());
        return c.alpha()<120 || c.lightness()>180;
    }
    void setDark(bool dark) {
        if(keys)return;
        photo = QPixmap(dark ? ":/art/device-dark.png" : ":/art/device.png");
        update();
    }
    void setLabels(const QStringList& names,int active) {
        for(int i=0;i<4;++i){
            buttons[i]->setText(names[i]);
            buttons[i]->setChecked(i==active);
            buttons[i]->adjustSize();
        }
        positionLabels();
        update();
    }
protected:
    void resizeEvent(QResizeEvent*) override { positionLabels(); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        p.setOpacity(online ? 1. : .32);
        p.drawPixmap(frame(),photo,photo.rect());
        for(int i=0;i<4;++i){
            if(buttons[i]->isHidden())continue;
            QPoint dot=anchor(i);
            p.setPen(QPen(QColor("#a09baa"),1.5));
            p.drawLine(dot,buttons[i]->geometry().center());
            p.setPen(QPen(Qt::white,2));
            p.setBrush(QApplication::palette().color(QPalette::Highlight));
            p.drawEllipse(dot,5,5);
        }
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        auto r=frame();
        if(!online || e->button()!=Qt::LeftButton || !r.contains(e->pos()) || mask.isNull())return;
        QPoint d=e->pos()-r.topLeft();
        if(keys){
            for(int i=1;i<=2;++i){
                QPoint delta=e->pos()-anchor(i);
                if(std::abs(delta.x())<r.width()*.037 && std::abs(delta.y())<r.height()*.12)selected(i);
            }
            return;
        }
        int id=mask.pixelColor(d.x()*mask.width()/r.width(),d.y()*mask.height()/r.height()).red();
        if(id>=1 && id<=3)selected(id-1);
    }
private:
    QRect frame() const {
        QSize sz=photo.size(); sz.scale(size() * 0.84,Qt::KeepAspectRatio);
        return QRect(QPoint((width()-sz.width())/2,int((height()-sz.height())*.38)),sz);
    }
    QPoint anchor(int i) const {
        static const QPointF xy[]={{.51,.30},{.715,.64},{.254,.487},{.49,.605}};
        auto r=frame();
        if(keys)return r.topLeft()+QPoint((i==1?.79:.21)*r.width(),.50*r.height());
        return r.topLeft()+QPoint(xy[i].x()*r.width(),xy[i].y()*r.height());
    }
    void positionLabels(){
        for(int i=0;i<4;++i){
            auto* b=buttons[i];
            auto a=anchor(i);
            int x=(i==2 || i==3)?a.x()-b->width()-24:a.x()+24;
            b->move(qBound(0,x,qMax(0,width()-b->width())),qBound(0,a.y()-(i==0?65:18),qMax(0,height()-b->height())));
        }
    }
    bool keys;
    bool online=true;
    QPixmap photo{":/art/device.png"};
    QImage silhouette;
    QImage mask{":/art/mask.png"};
    std::array<QPushButton*,4> buttons{};
};
