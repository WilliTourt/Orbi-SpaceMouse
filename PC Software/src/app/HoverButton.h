#pragma once

#include <QPushButton>
#include <QStyleOptionButton>
#include <QPainter>
#include <QVariantAnimation>

class HoverButton : public QPushButton {
public:
    explicit HoverButton(QWidget* parent=nullptr) : HoverButton(QString(),parent) {}
    explicit HoverButton(const QString& text,QWidget* parent=nullptr) : QPushButton(text,parent) {
        fade.setDuration(150);
        fade.setStartValue(0.);
        fade.setEndValue(1.);
        fade.setEasingCurve(QEasingCurve::InOutSine);
        connect(&fade,&QVariantAnimation::valueChanged,this,[this]{update();});
    }
protected:
    void enterEvent(QEnterEvent* e) override { QPushButton::enterEvent(e);animate(true); }
    void leaveEvent(QEvent* e) override { QPushButton::leaveEvent(e);animate(false); }
    void paintEvent(QPaintEvent*) override {
        QStyleOptionButton opt;
        initStyleOption(&opt);
        const double t=isEnabled()?fade.currentValue().toDouble():0.;
        QPainter p(this);
        if(t<1.){
            opt.state &= ~QStyle::State_MouseOver;
            style()->drawControl(QStyle::CE_PushButton,&opt,&p,this);
        }
        if(t>0.){
            opt.state |= QStyle::State_MouseOver;
            p.setOpacity(t);
            style()->drawControl(QStyle::CE_PushButton,&opt,&p,this);
        }
    }
private:
    void animate(bool hover){
        fade.setDirection(hover?QAbstractAnimation::Forward:QAbstractAnimation::Backward);
        if(fade.state()!=QAbstractAnimation::Running)fade.start();
    }
    QVariantAnimation fade;
};
