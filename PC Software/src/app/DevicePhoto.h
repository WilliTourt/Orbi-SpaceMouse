#pragma once
#include <QWidget>
#include <QPainter>
#include <QPushButton>
#include <QMouseEvent>
#include <functional>
#include <array>

class DevicePhoto : public QWidget {
public:
    std::function<void(int)> selected;
    explicit DevicePhoto(QWidget* parent=nullptr) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        for (int i=0;i<3;++i) {
            auto* b=new QPushButton(this);
            buttons[i]=b;
            b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            b->setObjectName("PartLabel");
            connect(b,&QPushButton::clicked,this,[this,i]{selected(i);});
        }
    }
    void setDark(bool dark) {
        photo = QPixmap(dark ? ":/art/device-dark.png" : ":/art/device.png");
        update();
    }
    void setLabels(const QStringList& names,int active) {
        for(int i=0;i<3;++i){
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
        p.drawPixmap(frame(),photo,photo.rect());
        for(int i=0;i<3;++i){
            QPoint dot=anchor(i);
            p.setPen(QPen(QColor("#a09baa"),1.5));
            p.drawLine(dot,buttons[i]->geometry().center());
            p.setPen(QPen(Qt::white,2));
            p.setBrush(QColor("#7355b7"));
            p.drawEllipse(dot,5,5);
        }
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        auto r=frame();
        if(e->button()!=Qt::LeftButton || !r.contains(e->pos()) || mask.isNull())return;
        QPoint d=e->pos()-r.topLeft();
        int id=mask.pixelColor(d.x()*mask.width()/r.width(),d.y()*mask.height()/r.height()).red();
        if(id>=1 && id<=3)selected(id-1);
    }
private:
    QRect frame() const {
        QSize sz=photo.size(); sz.scale(size() * 0.84,Qt::KeepAspectRatio);
        return QRect(QPoint((width()-sz.width())/2,int((height()-sz.height())*.38)),sz);
    }
    QPoint anchor(int i) const {
        static const QPointF xy[]={{.51,.30},{.715,.64},{.254,.487}};
        auto r=frame();
        return r.topLeft()+QPoint(xy[i].x()*r.width(),xy[i].y()*r.height());
    }
    void positionLabels(){
        for(int i=0;i<3;++i){
            auto* b=buttons[i];
            auto a=anchor(i);
            int x=i==2?a.x()-b->width()-24:a.x()+24;
            b->move(qBound(0,x,qMax(0,width()-b->width())),qBound(0,a.y()-(i==0?65:18),qMax(0,height()-b->height())));
        }
    }
    QPixmap photo{":/art/device.png"};
    QImage mask{":/art/mask.png"};
    std::array<QPushButton*,3> buttons{};
};
