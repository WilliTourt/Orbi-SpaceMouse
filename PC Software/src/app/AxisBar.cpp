#include "AxisBar.h"

#include <QPainter>
#include <QPaintEvent>
#include <QtMath>
#include <algorithm>

AxisBar::AxisBar(QString label, QColor color, QWidget* parent)
    : QWidget(parent)
    , m_label(std::move(label))
    , m_color(std::move(color))
{
    setMinimumHeight(30);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void AxisBar::setValue(double v)
{
    v = std::clamp(v, -1.0, 1.0);
    if (qFuzzyCompare(v + 1.0, m_value + 1.0))
        return;
    m_value = v;
    update();
}

QSize AxisBar::sizeHint() const
{
    return QSize(320, 30);
}

void AxisBar::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const int h        = height();
    const int labelW   = 40;
    const int valueW   = 52;
    const int gap      = 10;
    const int trackH   = 8;

    QFont f = font();
    f.setPointSizeF(9.0);
    p.setFont(f);

    // 轴标签
    p.setPen(QColor("#8b8b9e"));
    p.drawText(QRect(0, 0, labelW, h), Qt::AlignLeft | Qt::AlignVCenter, m_label);

    // 轨道
    QRect track(labelW + gap, 0,
                std::max(20, width() - labelW - valueW - gap * 2), h);
    QRect tr(track.left(), (h - trackH) / 2, track.width(), trackH);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#26262f"));
    p.drawRoundedRect(tr, trackH / 2.0, trackH / 2.0);

    // 双向填充
    const int cx = tr.center().x();
    if (std::abs(m_value) > 0.002) {
        int w = static_cast<int>((tr.width() / 2.0) * std::abs(m_value));
        w = std::max(w, 3);
        QRect fill = (m_value > 0)
                         ? QRect(cx, tr.top(), w, trackH)
                         : QRect(cx - w, tr.top(), w, trackH);
        p.setBrush(m_color);
        p.drawRoundedRect(fill, trackH / 2.0, trackH / 2.0);
    }

    // 中心刻度
    p.setPen(QPen(QColor("#4a4a60"), 1));
    p.drawLine(cx, tr.top() - 3, cx, tr.bottom() + 3);

    // 数值
    p.setPen(QColor(m_value > 0.002 ? "#e6e6f0" : (m_value < -0.002 ? "#e6e6f0" : "#5f5f72")));
    p.drawText(QRect(tr.right() + gap, 0, valueW, h),
               Qt::AlignRight | Qt::AlignVCenter,
               QString::number(m_value, 'f', 2));
}
