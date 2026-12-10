#pragma once

#include <QApplication>
#include <QPainter>
#include <QWidget>

class BatteryIndicator final : public QWidget {
public:
    BatteryIndicator() { setFixedSize(28, 18); }

    void setCharge(int percent, bool charging)
    {
        level = percent < 0 ? -1 : qMin(100, percent);
        isCharging = charging;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const bool dark = qApp->property("darkTheme").toBool();
        const QColor outline(dark ? "#a6bcb6" : "#52706a");
        QColor fill(dark ? "#82dfa4" : "#2b8a51");
        if (level >= 0 && level <= 10)
            fill = QColor(dark ? "#ff9e9a" : "#bd4248");
        else if (level >= 0 && level <= 25)
            fill = QColor(dark ? "#ffda79" : "#c39019");

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(outline, 1.5, Qt::SolidLine, Qt::RoundCap));
        painter.drawRoundedRect(QRectF(1.5, 3, 22, 12), 3, 3);
        painter.drawLine(QPointF(26, 7), QPointF(26, 11));
        if (isCharging) {
            painter.setPen(QPen(fill, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPolygonF bolt{{14, 5}, {10, 9}, {15, 9}, {11, 13}};
            painter.drawPolyline(bolt);
        } else if (level < 0) {
            painter.drawLine(QPointF(10, 9), QPointF(15, 9));
        } else if (level > 0) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
            painter.drawRoundedRect(QRectF(3.5, 5, 18 * level / 100.0, 8), 1, 1);
        }
    }

private:
    int level = -1;
    bool isCharging = false;
};
