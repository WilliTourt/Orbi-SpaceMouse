#pragma once

#include <QApplication>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QPainter>
#include <QRadioButton>
#include <QVariantAnimation>

#include "Theme.h"

class SegmentedChoice final : public QWidget {
public:
    explicit SegmentedChoice(const QStringList& options) {
        setFixedHeight(orbi::theme::formControlHeight);
        setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(3, 3, 3, 3);
        layout->setSpacing(2);
        for (int index = 0; index < options.size(); ++index) {
            auto* button = new QRadioButton(options[index]);
            button->setObjectName("SegmentedOption");
            button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
            group.addButton(button, index);
            layout->addWidget(button);
        }
        slide.setDuration(200);
        slide.setEasingCurve(QEasingCurve::OutCubic);
        connect(&slide, &QVariantAnimation::valueChanged, this, [this]{ update(); });
        connect(&group, &QButtonGroup::idToggled, this, [this](int id, bool checked){
            if (!checked) return;
            const auto next = QRectF(group.button(id)->geometry());
            const auto previous = selection.isNull() ? next : slide.state() == QAbstractAnimation::Running
                ? slide.currentValue().toRectF() : selection;
            slide.stop();
            selection = next;
            if (isVisible() && previous != next) {
                slide.setStartValue(previous);
                slide.setEndValue(next);
                slide.start();
            }
            update();
        });
        setCurrentIndex(0);
    }

    void setOptionIcon(int index, const QIcon& icon, QSize size) {
        if (auto* button = group.button(index)) {
            button->setIcon(icon);
            button->setIconSize(size);
        }
    }

    int currentIndex() const { return group.checkedId(); }

    void setCurrentIndex(int index) {
        if (auto* button = group.button(index)) {
            button->setChecked(true);
        } else if (auto* checked = group.checkedButton()) {
            group.setExclusive(false);
            checked->setChecked(false);
            group.setExclusive(true);
            slide.stop();
            selection = {};
            update();
        }
    }

    template<class Handler>
    void onSelection(QWidget* context, Handler handler) {
        connect(&group, &QButtonGroup::idToggled, context, [handler](int id, bool checked){
            if (checked) handler(id);
        });
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const bool dark = qApp->property("darkTheme").toBool();
        const int corners = qApp->property("controlCorners").toInt();
        const auto drawSurface = [&](const QRectF& bounds, const QColor& fill) {
            const QRectF outline = bounds.adjusted(.5, .5, -.5, -.5);
            const qreal radius = corners == 3 ? outline.height() / 2
                                              : orbi::theme::controlRadius(corners);
            painter.setBrush(fill);
            painter.drawRoundedRect(outline, radius, radius);
        };

        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QColor(orbi::theme::formControlBorder(dark)));
        drawSurface(QRectF(rect()), QColor(dark ? "#394140" : "#e9eeeb"));
        if (group.checkedButton())
            drawSurface(highlightRect(), QColor(dark ? "#29312f" : "#ffffff"));
    }


    void resizeEvent(QResizeEvent* event) override {
        slide.stop();
        QWidget::resizeEvent(event);
        if (group.checkedButton()) selection = group.checkedButton()->geometry();
    }

private:
    QRectF highlightRect() const {
        if (slide.state() == QAbstractAnimation::Running)
            return slide.currentValue().toRectF();
        return QRectF(group.checkedButton()->geometry());
    }

    QButtonGroup group;
    QVariantAnimation slide;
    QRectF selection;
};
