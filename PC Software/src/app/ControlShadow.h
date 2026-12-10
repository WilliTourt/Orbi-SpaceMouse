#pragma once

#include <QGraphicsDropShadowEffect>
#include <QWidget>

inline void addControlShadow(QWidget* control, qreal blur = 9, qreal offset = 2, int alpha = 36)
{
    auto* shadow = new QGraphicsDropShadowEffect(control);
    shadow->setBlurRadius(blur);
    shadow->setOffset(0, offset);
    shadow->setColor(QColor(15, 23, 29, alpha));
    control->setGraphicsEffect(shadow);
}
