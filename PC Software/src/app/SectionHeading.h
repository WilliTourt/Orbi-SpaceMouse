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
        const int ruleWidth = qMax(0, firstSlash - ruleLeft - 6);
        const qreal bottom = alignedY + thickness;
        const qreal titleThickness = qRound(3 * scale) / scale;
        const qreal titleTop = bottom - titleThickness;
        const qreal bevel = alignedY - titleTop;
        const int ruleEnd = ruleLeft + ruleWidth;
        const int titleEnd = ruleLeft + qMin(ruleWidth, painter.fontMetrics().horizontalAdvance(text()));
        constexpr int tickCount = 2;
        constexpr int tickWidth = 1;
        constexpr int tickSpacing = 2;
        const int thickStart = ruleLeft + tickCount * tickSpacing;
        if (titleEnd > thickStart) {
            for (int x = ruleLeft; x < thickStart; x += tickSpacing)
                painter.fillRect(QRectF(x, titleTop, tickWidth, titleThickness), rule);
            const qreal bevelStart = qMin(qreal(titleEnd), ruleEnd - bevel);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(rule);
            painter.drawPolygon(QPolygonF{
                {qreal(thickStart), titleTop}, {bevelStart, titleTop},
                {bevelStart + bevel, alignedY}, {qreal(ruleEnd), alignedY},
                {qreal(ruleEnd), bottom}, {qreal(thickStart), bottom}
            });
        } else {
            painter.fillRect(QRectF(ruleLeft, alignedY, ruleWidth, thickness), rule);
        }

        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(rule, 1.2, Qt::SolidLine, Qt::FlatCap));
        const qreal slashBottom = alignedY + thickness / 2;
        for (int x = firstSlash; x <= lastSlash; x += slashSpacing)
            painter.drawLine(QPointF(x, slashBottom), QPointF(x + slashSize, slashBottom - slashSize));
    }
};
