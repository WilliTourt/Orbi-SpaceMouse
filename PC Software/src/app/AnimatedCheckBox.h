#pragma once

#include <QCheckBox>
#include <QPainter>
#include <QStyleOptionButton>
#include <QVariantAnimation>

class AnimatedCheckBox final : public QCheckBox {
public:
    using QCheckBox::QCheckBox;

protected:
    void nextCheckState() override
    {
        const qreal start = transition.state() == QAbstractAnimation::Running
            ? transition.currentValue().toReal() : (isChecked() ? 1.0 : 0.0);
        QCheckBox::nextCheckState();
        transition.stop();
        transition.setStartValue(start);
        transition.setEndValue(isChecked() ? 1.0 : 0.0);
        transition.setDuration(140);
        transition.setEasingCurve(QEasingCurve::OutCubic);
        connect(&transition, &QVariantAnimation::valueChanged,
                this, &AnimatedCheckBox::refreshIndicator, Qt::UniqueConnection);
        transition.start();
    }

    void paintEvent(QPaintEvent* event) override
    {
        if (transition.state() != QAbstractAnimation::Running) {
            QCheckBox::paintEvent(event);
            return;
        }

        QStyleOptionButton option;
        initStyleOption(&option);
        const QRect box = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &option, this);
        QPainter painter(this);
        painter.save();
        painter.setClipRegion(QRegion(rect()).subtracted(QRegion(box)));
        style()->drawControl(QStyle::CE_CheckBox, &option, &painter, this);
        painter.restore();

        option.rect = box;
        option.state &= ~(QStyle::State_On | QStyle::State_NoChange);
        option.state |= QStyle::State_Off;
        style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &option, &painter, this);
        option.state &= ~QStyle::State_Off;
        option.state |= QStyle::State_On;
        painter.setOpacity(transition.currentValue().toReal());
        style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &option, &painter, this);
    }

private:
    void refreshIndicator() { update(); }
    QVariantAnimation transition;
};
