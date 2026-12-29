#pragma once

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QHelpEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QTextLayout>
#include <memory>
#include <QVariantAnimation>
#include <QWidget>

class TooltipBubble final : public QWidget {
    enum class Placement { Above, Below, Left };
    static constexpr int horizontalPadding = 13;
    static constexpr int verticalPadding = 9;
    static constexpr int anchorGap = 6;

public:
    explicit TooltipBubble()
        : QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        setWindowFlag(Qt::WindowStaysOnTopHint);
        opacity = new QGraphicsOpacityEffect(this);
        setGraphicsEffect(opacity);
        fade.setDuration(140);
        fade.setStartValue(0.0);
        fade.setEndValue(1.0);
        fade.setEasingCurve(QEasingCurve::OutCubic);
        connect(&fade, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            opacity->setOpacity(value.toReal());
        });
    }

    void showText(QWidget* target, const QString& text) {
        if (text.isEmpty()) {
            hideBubble();
            return;
        }

        QWidget* anchor = target;
        for (QWidget* parent = target; parent; parent = parent->parentWidget()) {
            if (parent->objectName() == "MouseOutputControl" ||
                parent->objectName() == "StatusBadge") {
                anchor = parent;
                break;
            }
        }
        if (anchor == m_anchor && text == m_text && isVisible())
            return;

        m_target = target;
        m_anchor = anchor;
        m_text = text;
        m_placement = placementFor(m_anchor);
        QFont bubbleFont = QApplication::font();
        bubbleFont.setPixelSize(qMax(11, bubbleFont.pixelSize() - 2));
        setFont(bubbleFont);
        QRect targetRect(m_anchor->mapToGlobal(QPoint(0, 0)), m_anchor->size());
        const bool cardPath = m_anchor->property("tooltipPlacement").toString() == "cardLeft";
        if (cardPath) {
            m_placement = Placement::Left;
            targetRect.setLeft(m_anchor->parentWidget()->mapToGlobal(QPoint()).x());
        }
        auto* screenAt = QGuiApplication::screenAt(targetRect.center());
        const QRect screen = screenAt ? screenAt->availableGeometry()
                                      : QRect(targetRect.center() - QPoint(400, 300), QSize(800, 600));
        int maxTextWidth = 360;
        if (cardPath) {
            const int available = targetRect.left() - screen.left() - anchorGap
                                  - tailDepth() - 2 * horizontalPadding - 5;
            if (available >= 80)
                maxTextWidth = qMin(maxTextWidth, available);
        }
        m_layout = std::make_unique<QTextLayout>(QString(m_text).replace(QLatin1Char('\n'),
                                                                      QChar::LineSeparator),
                                                 font(), this);
        QTextOption textOption;
        textOption.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        m_layout->setTextOption(textOption);
        qreal textWidth = 0;
        qreal textHeight = 0;
        m_layout->beginLayout();
        for (auto line = m_layout->createLine(); line.isValid(); line = m_layout->createLine()) {
            line.setLineWidth(maxTextWidth);
            line.setPosition(QPointF(0, textHeight));
            textHeight += line.height();
            textWidth = qMax(textWidth, line.naturalTextWidth());
        }
        m_layout->endLayout();
        for (int i = 0; i < m_layout->lineCount(); ++i) {
            auto line = m_layout->lineAt(i);
            line.setPosition(QPointF((textWidth - line.naturalTextWidth()) / 2, line.y()));
        }
        const int bodyWidth = qCeil(textWidth) + 2 * horizontalPadding;
        const int bodyHeight = qCeil(textHeight) + 2 * verticalPadding;
        if (m_placement == Placement::Left &&
            targetRect.left() - screen.left() < bodyWidth + tailDepth() + anchorGap + 4) {
            m_placement = Placement::Above;
        }
        resize(bodyWidth + (m_placement == Placement::Left ? tailDepth() : 0),
               bodyHeight + (m_placement == Placement::Left ? 0 : tailDepth()));

        QPoint position;
        if (m_placement == Placement::Above) {
            position = QPoint(targetRect.center().x() - width() / 2,
                              targetRect.top() - height() - anchorGap);
        } else if (m_placement == Placement::Left) {
            position = QPoint(targetRect.left() - width() - anchorGap,
                              targetRect.center().y() - height() / 2);
        } else {
            position = QPoint(targetRect.center().x() - width() / 2,
                              targetRect.bottom() + 1 + anchorGap);
        }
        position.setX(qBound(screen.left() + 4, position.x(), screen.right() - width() - 3));
        position.setY(qBound(screen.top() + 4, position.y(), screen.bottom() - height() - 3));
        move(position);

        fade.stop();
        opacity->setOpacity(0);
        show();
        raise();
        fade.start();
        update();
    }

    void hideBubble() {
        m_target = nullptr;
        m_anchor = nullptr;
        fade.stop();
        hide();
    }

    bool pointerOverAnchor() const {
        return m_anchor &&
            QRect(m_anchor->mapToGlobal(QPoint(0, 0)), m_anchor->size()).contains(QCursor::pos());
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal inset = 1;
        const qreal tail = tailDepth();
        const qreal radius = 8;
        const qreal centerX = width() / 2.0;
        const qreal centerY = height() / 2.0;
        const qreal halfTail = 7;
        const bool sideTail = m_placement == Placement::Left;
        const qreal bodyLeft = inset;
        const qreal bodyRight = width() - inset - (sideTail ? tail : 0);
        const qreal bodyTop = m_placement == Placement::Above ? inset : inset + (sideTail ? 0 : tail);
        const qreal bodyBottom = height() - inset - (m_placement == Placement::Above ? tail : 0);
        const bool dark = qApp->property("darkTheme").toBool();
        const QColor fill(dark ? "#edf0ef" : "#343a39");

        QPainterPath bubble;
        bubble.moveTo(bodyLeft + radius, bodyTop);
        bubble.lineTo(centerX - halfTail, bodyTop);
        if (m_placement == Placement::Below)
            bubble.lineTo(centerX, inset);
        bubble.lineTo(centerX + halfTail, bodyTop);
        bubble.lineTo(bodyRight - radius, bodyTop);
        bubble.quadTo(bodyRight, bodyTop, bodyRight, bodyTop + radius);
        if (sideTail) {
            bubble.lineTo(bodyRight, centerY - halfTail);
            bubble.lineTo(width() - inset, centerY);
            bubble.lineTo(bodyRight, centerY + halfTail);
        }
        bubble.lineTo(bodyRight, bodyBottom - radius);
        bubble.quadTo(bodyRight, bodyBottom, bodyRight - radius, bodyBottom);
        bubble.lineTo(centerX + halfTail, bodyBottom);
        if (m_placement == Placement::Above)
            bubble.lineTo(centerX, height() - inset);
        bubble.lineTo(centerX - halfTail, bodyBottom);
        bubble.lineTo(bodyLeft + radius, bodyBottom);
        bubble.quadTo(bodyLeft, bodyBottom, bodyLeft, bodyBottom - radius);
        bubble.lineTo(bodyLeft, bodyTop + radius);
        bubble.quadTo(bodyLeft, bodyTop, bodyLeft + radius, bodyTop);
        bubble.closeSubpath();

        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawPath(bubble);
        painter.setPen(QColor(dark ? "#29312f" : "#f4f6f5"));
        if (m_layout)
            m_layout->draw(&painter, QPointF(horizontalPadding, bodyTop - inset + verticalPadding));
    }

private:
    static Placement placementFor(QWidget* target) {
        for (QWidget* widget = target; widget; widget = widget->parentWidget()) {
            if (widget->property("tooltipPlacement").toString() == QStringLiteral("left"))
                return Placement::Left;
            const QString name = widget->objectName();
            if (name == "MouseOutputControl" || name == "DeviceStatusIcon")
                return Placement::Below;
            if (name == "Gear")
                return Placement::Left;
            if (name == "StatusBadge")
                return Placement::Above;
        }
        return Placement::Below;
    }

    int tailDepth() const {
        return 7;
    }

    QWidget* m_target = nullptr;
    QPointer<QWidget> m_anchor;
    QString m_text;
    std::unique_ptr<QTextLayout> m_layout;
    Placement m_placement = Placement::Below;
    QGraphicsOpacityEffect* opacity = nullptr;
    QVariantAnimation fade;
};

class TooltipBubbleFilter final : public QObject {
public:
    explicit TooltipBubbleFilter(QObject* parent = nullptr)
        : QObject(parent), bubble(new TooltipBubble) {}

    void installOn(QWidget* root) {
        if (!root || m_installed.contains(root))
            return;
        m_installed.insert(root);
        root->installEventFilter(this);
        for (auto* child : root->findChildren<QWidget*>())
            installOn(child);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        auto* widget = qobject_cast<QWidget*>(watched);
        if (event->type() == QEvent::ChildAdded) {
            auto* childEvent = static_cast<QChildEvent*>(event);
            if (auto* child = qobject_cast<QWidget*>(childEvent->child()))
                installOn(child);
        }
        if (event->type() == QEvent::ToolTip && widget && !widget->toolTip().isEmpty()) {
            bubble->showText(widget, widget->toolTip());
            event->accept();
            return true;
        }
        if (event->type() == QEvent::Leave && !bubble->pointerOverAnchor())
            bubble->hideBubble();
        if (event->type() == QEvent::MouseMove && !bubble->pointerOverAnchor())
            bubble->hideBubble();
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Wheel)
            bubble->hideBubble();
        return QObject::eventFilter(watched, event);
    }

private:
    QSet<QWidget*> m_installed;
    TooltipBubble* bubble;
};
