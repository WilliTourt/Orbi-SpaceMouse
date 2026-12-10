#pragma once

#include "ControlShadow.h"
#include <QPushButton>
#include <QStyleOptionButton>
#include <QPainter>
#include <QVariantAnimation>

class HoverButton : public QPushButton {
public:
    explicit HoverButton(QWidget* parent=nullptr) : HoverButton(QString(),parent) {}
    explicit HoverButton(const QString& text,QWidget* parent=nullptr) : QPushButton(text,parent) {
        press.setDuration(95);
        press.setStartValue(0.);
        press.setEndValue(1.);
        connect(&press,&QVariantAnimation::valueChanged,this,[this]{update();});
        connect(this,&QPushButton::pressed,this,[this]{press.setDirection(QAbstractAnimation::Forward);if(!press.state())press.start();});
        connect(this,&QPushButton::released,this,[this]{press.setDirection(QAbstractAnimation::Backward);if(!press.state())press.start();});
        fade.setDuration(150);
        fade.setStartValue(0.);
        fade.setEndValue(1.);
        fade.setEasingCurve(QEasingCurve::InOutSine);
        connect(&fade,&QVariantAnimation::valueChanged,this,[this]{update();});
    }
    void setHoverIcon(const QIcon& icon) { hoverIcon = icon; update(); }
    void setIconCentered(bool centered) { centerIcon = centered; update(); }
protected:
    void enterEvent(QEnterEvent* e) override { QPushButton::enterEvent(e);animate(true); }
    void leaveEvent(QEvent* e) override { QPushButton::leaveEvent(e);animate(false); }
    void paintEvent(QPaintEvent*) override {
        QStyleOptionButton opt;
        initStyleOption(&opt);
        const double t=isEnabled()?fade.currentValue().toDouble():0.;
        
        QPainter p(this);
        const double inset=press.currentValue().toDouble();
        p.translate(width()*.5,height()*.5);
        p.scale(1.-.025*inset,1.-(centerIcon?.025:.045)*inset);
        p.translate(-width()*.5,-height()*.5);
        const QIcon normalIcon = opt.icon;
        auto drawButton = [&] {
            const QIcon buttonIcon = opt.state.testFlag(QStyle::State_MouseOver)
                && !normalIcon.isNull() && !hoverIcon.isNull() ? hoverIcon : normalIcon;
            opt.icon = centerIcon ? QIcon{} : buttonIcon;
            style()->drawControl(QStyle::CE_PushButton, &opt, &p, this);
            if (centerIcon && !buttonIcon.isNull()) {
                QRect iconRect(QPoint(), opt.iconSize);
                iconRect.moveCenter(rect().center());
                buttonIcon.paint(&p, iconRect, Qt::AlignCenter,
                                 isEnabled() ? QIcon::Normal : QIcon::Disabled);
            }
        };
        if(t<1.){
            opt.state &= ~QStyle::State_MouseOver;
            drawButton();
        }
        if(t>0.){
            opt.state |= QStyle::State_MouseOver;
            p.setOpacity(t);
            drawButton();
        }
    }
private:
    void animate(bool hover){
        fade.setDirection(hover?QAbstractAnimation::Forward:QAbstractAnimation::Backward);
        if(fade.state()!=QAbstractAnimation::Running)fade.start();
    }
    QIcon hoverIcon;
    bool centerIcon = false;
    QVariantAnimation fade,press;
};
