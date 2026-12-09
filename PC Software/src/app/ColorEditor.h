#pragma once
#include "HoverButton.h"

#include <QDial>
#include <QtMath>
#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include "ConfigSpinBox.h"
#include <array>
#include <cmath>

class ChannelRing final : public QDial {
public:
    explicit ChannelRing(QWidget* parent) : QDial(parent) {
        setMinimumSize(56,56);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
    }
    QSize sizeHint() const override { return {68,68}; }
    void setRamp(const QString& name,const QGradientStops& stops) {
        m_name=name;
        m_stops=stops;
        setAccessibleName(name);
        update();
    }
protected:
    void wheelEvent(QWheelEvent* event) override { event->ignore(); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const qreal radius=qMin(width(),height())*.5-7;
        const QPointF center=rect().center();
        const QRectF track(center.x()-radius,center.y()-radius,2*radius,2*radius);
        // The open arc runs clockwise from lower left to lower right.
        // Put the gradient seam in the middle of the gap so each round cap
        // samples its own endpoint color on both sides of the arc endpoint.
        QConicalGradient gradient(center,270);
        for(const auto& stop:m_stops)
            gradient.setColorAt(.875-stop.first*.75,stop.second);
        p.setPen(QPen(QBrush(gradient),7,Qt::SolidLine,Qt::RoundCap));
        p.drawArc(track,225*16,-270*16);
        const double angle=qDegreesToRadians(135.0+270.0*value()/maximum());
        const QPointF thumb=center+QPointF(std::cos(angle),std::sin(angle))*radius;
        p.setPen(QPen(QColor("#35483f"),1.4));p.setBrush(Qt::white);
        p.drawEllipse(thumb,isSliderDown()?6:4,isSliderDown()?6:4);
        p.setPen(hasFocus()?QColor("#32a389"):palette().color(QPalette::WindowText));
        p.drawText(rect(),Qt::AlignCenter,m_name);
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton){setFocus();setSliderDown(true);pick(e->position());update();e->accept();}
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton){setSliderDown(false);update();e->accept();}
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(e->buttons()&Qt::LeftButton)pick(e->position());
    }
private:
    void pick(QPointF pos) {
        const auto d=pos-QPointF(rect().center());
        if(std::hypot(d.x(),d.y())<5)return;
        const double degrees=std::fmod(qRadiansToDegrees(std::atan2(d.y(),d.x()))+585.,360.);
        const double fraction=degrees<=270 ? degrees/270 : degrees<315 ? 1 : 0;
        setValue(qRound(fraction*maximum()));
    }
    QString m_name;
    QGradientStops m_stops;
};

class ColorEditor final : public QWidget {
public:
    explicit ColorEditor(const QString& title) {
        auto* grid=new QGridLayout(this);
        grid->setContentsMargins(0,4,0,6);
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(5);
        grid->addWidget(new QLabel(title),0,0,1,2);
        mode=new HoverButton;
        mode->setObjectName("Mode");
        mode->setToolTip("切换 RGB / HSV");
        grid->addWidget(mode,0,2,Qt::AlignRight);
        connect(mode,&QPushButton::clicked,this,[this]{hsv=!hsv;refresh();});
        for(int i=0;i<3;++i){
            rings[i]=new ChannelRing(this);
            grid->addWidget(rings[i],1,i);
            numbers[i]=new ConfigSpinBox<QDoubleSpinBox>;
            numbers[i]->setObjectName("ChannelValue");
            numbers[i]->setButtonSymbols(QAbstractSpinBox::NoButtons);
            numbers[i]->setAlignment(Qt::AlignCenter);
            grid->addWidget(numbers[i],2,i);
            grid->setColumnStretch(i,1);
            connect(rings[i],&QDial::valueChanged,this,[this,i](int n){edit(i,n);});
            connect(numbers[i],&QDoubleSpinBox::valueChanged,this,[this,i](double n){edit(i,qRound(hsv && i==0 && !degrees?qRadiansToDegrees(n):n));});
        }
        preview=new QLabel;
        preview->setObjectName("ColorPreview");
        preview->setAlignment(Qt::AlignCenter);
        preview->setMinimumHeight(26);
        grid->addWidget(preview,3,0,1,3);
        setColor(Qt::black);
    }
    void setDegrees(bool on){degrees=on;refresh();}
    QColor color() const {return rgb;}
    void setColor(QColor c) {
        rgb=c.toRgb();
        hsvValues={qMax(0,rgb.hsvHue()),qRound(rgb.hsvSaturationF()*100),qRound(rgb.valueF()*100)};
        refresh();
    }
private:
    QColor fromChannels(const std::array<int,3>& v) const {
        if(hsv)return QColor::fromHsvF(v[0]/360.,v[1]/100.,v[2]/100.).toRgb();
        return QColor(v[0],v[1],v[2]);
    }
    std::array<int,3> channels() const {
        return hsv?hsvValues:std::array<int,3>{rgb.red(),rgb.green(),rgb.blue()};
    }
    void edit(int index,int value) {
        auto v=channels();
        v[index]=value;
        if(hsv){hsvValues=v;rgb=fromChannels(v);refresh();}
        else setColor(fromChannels(v));
    }
    void refresh() {
        mode->setText(hsv?"HSV ⇄":"RGB ⇄");
        const auto v=channels();
        for(int i=0;i<3;++i){
            QSignalBlocker blockRing(rings[i]),blockNumber(numbers[i]);
            const int hi=hsv?(i==0?359:100):255;
            const QString name=QString(hsv?"HSV":"RGB").mid(i,1);
            QGradientStops stops;
            for(int k=0;k<=12;++k){
                auto sample=v;
                sample[i]=qRound(hi*k/12.);
                QColor c=fromChannels(sample);
                if(hsv && i==0)c=QColor::fromHsv(sample[0],255,255);
                stops.append({k/12.,c});
            }
            rings[i]->setRange(0,hi);rings[i]->setValue(v[i]);rings[i]->setRamp(name,stops);
            const bool radians=hsv && i==0 && !degrees;
            numbers[i]->setDecimals(radians?4:0);
            numbers[i]->setSingleStep(radians?qDegreesToRadians(1.):1.);
            numbers[i]->setRange(0,radians?qDegreesToRadians(double(hi)):hi);
            numbers[i]->setValue(radians?qDegreesToRadians(double(v[i])):v[i]);
            numbers[i]->setSuffix(hsv?(i==0?(degrees?"°":" rad"):"%"):"");
            numbers[i]->setAccessibleName(name);
        }
        const auto hex=rgb.name().toUpper();
        preview->setText(hex);
        const bool light=rgb.redF()*.299+rgb.greenF()*.587+rgb.blueF()*.114>.55;
        preview->setStyleSheet(QString("background:%1;color:%2;font-weight:500").arg(hex,light?"#16201c":"white"));
    }
    bool degrees=false;
    bool hsv=false;
    QColor rgb;
    std::array<int,3> hsvValues{};
    std::array<ChannelRing*,3> rings{};
    std::array<QDoubleSpinBox*,3> numbers{};
    QLabel* preview;
    QPushButton* mode;
};
