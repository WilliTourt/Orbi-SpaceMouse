#pragma once

#include <QApplication>
#include <QLabel>
#include <QPainter>

class SectionHeading final : public QLabel {
public:
    static constexpr int ruleLeft = 12;
    static constexpr int ruleRight = 3;

    explicit SectionHeading(const QString& title) : QLabel(title) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setContentsMargins(ruleLeft, 0, 0, 9);
        setObjectName("SectionHeading");
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const QColor accent = QApplication::palette().color(QPalette::Highlight);
        const int ruleY = height() - 4;
        painter.fillRect(0, 1, 3, ruleY, accent);
        painter.setFont(font());
        painter.setPen(accent);
        painter.drawText(contentsRect(), Qt::AlignLeft | Qt::AlignVCenter, text());

        const QColor rule(qApp->property("darkTheme").toBool() ? "#77787f" : "#a4a5ad");
        constexpr int slashCount = 14;
        constexpr int slashSpacing = 5;
        constexpr int slashSize = 3;
        const int lastSlash = width() - ruleRight - slashSize;
        const int firstSlash = lastSlash - (slashCount - 1) * slashSpacing;

        // Round the top edge and thickness separately so scrolling changes only the position.
        const QTransform device = painter.deviceTransform();
        const qreal scale = device.m22();
        const qreal deviceY = device.map(QPointF(0, ruleY)).y();
        const qreal alignedY = ruleY + (qRound(deviceY) - deviceY) / scale;
        const qreal thickness = qMax(1, qRound(1.5 * scale)) / scale;
        painter.fillRect(QRectF(ruleLeft, alignedY, qMax(0, firstSlash - ruleLeft - 6), thickness), rule);

        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(rule, 1.2, Qt::SolidLine, Qt::FlatCap));
        const qreal slashBottom = alignedY + thickness / 2;
        for (int x = firstSlash; x <= lastSlash; x += slashSpacing)
            painter.drawLine(QPointF(x, slashBottom), QPointF(x + slashSize, slashBottom - slashSize));
    }
};
