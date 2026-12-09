#include <QApplication>
#include "CurveView.h"

#include "Theme.h"

#include <QColor>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>

#include <cmath>

namespace theme = orbi::theme;

namespace {

QColor col(const char* hex)
{
    return QColor(QLatin1String(hex));
}

// 与 AxisProcessor::process 的前四步保持一致
float shapeOf(float x, float dz, float curve)
{
    const float a = std::fabs(x);
    if (a <= dz)
        return 0.0f;
    float s = (a - dz) / (1.0f - dz);
    if (std::fabs(curve - 1.0f) > 1e-4f)
        s = std::pow(s, curve);
    return (x < 0.0f) ? -s : s;
}

}  // namespace

CurveView::CurveView(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(280, 240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void CurveView::setParams(float deadzone, float curve)
{
    const float dz = deadzone < 0.0f ? 0.0f : (deadzone > 0.4f ? 0.4f : deadzone);
    const float cv = curve < 0.2f ? 0.2f : (curve > 4.0f ? 4.0f : curve);
    if (std::fabs(dz - m_deadzone) < 1e-5f && std::fabs(cv - m_curve) < 1e-5f)
        return;
    m_deadzone = dz;
    m_curve    = cv;
    update();
}

void CurveView::setReversed(bool on)
{
    if (m_reversed == on)
        return;
    m_reversed = on;
    update();
}

void CurveView::setLive(float raw, float out)
{
    m_raw     = raw;
    m_out     = out;
    m_hasLive = true;
    update();
}

void CurveView::clearLive()
{
    if (!m_hasLive)
        return;
    m_hasLive = false;
    update();
}

float CurveView::shape(float x) const
{
    float y = shapeOf(x, m_deadzone, m_curve);
    return m_reversed ? -y : y;
}

QPointF CurveView::mapPoint(const QRectF& plot, float x, float y) const
{
    const QPointF c = plot.center();
    return QPointF(c.x() + double(x) * plot.width() * 0.5,
                   c.y() - double(y) * plot.height() * 0.5);
}

void CurveView::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const QRectF plot = QRectF(rect()).adjusted(22, 16, -22, -22);

    // 网格
    p.setPen(QPen(col(theme::kBorder), 1.0));
    for (int i = 1; i < 4; ++i) {
        const double fx = plot.left() + plot.width() * i / 4.0;
        const double fy = plot.top() + plot.height() * i / 4.0;
        p.drawLine(QPointF(fx, plot.top()), QPointF(fx, plot.bottom()));
        p.drawLine(QPointF(plot.left(), fy), QPointF(plot.right(), fy));
    }

    // 中线
    p.setPen(QPen(col(theme::kBorder), 1.4));
    p.drawLine(QPointF(plot.left(), plot.center().y()), QPointF(plot.right(), plot.center().y()));
    p.drawLine(QPointF(plot.center().x(), plot.top()), QPointF(plot.center().x(), plot.bottom()));

    // 参考对角线（线性手感）
    QPen dash(col(theme::kTextFaint), 1.0, Qt::DashLine);
    dash.setDashPattern({4, 4});
    p.setPen(dash);
    p.drawLine(mapPoint(plot, -1.0f, -1.0f), mapPoint(plot, 1.0f, 1.0f));

    // 曲线
    QPainterPath path;
    constexpr int kSteps = 240;
    for (int i = 0; i <= kSteps; ++i) {
        const float x = -1.0f + 2.0f * float(i) / float(kSteps);
        const QPointF pt = mapPoint(plot, x, shape(x));
        if (i == 0)
            path.moveTo(pt);
        else
            path.lineTo(pt);
    }
    p.setPen(QPen(QApplication::palette().color(QPalette::Highlight), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(path);

    // 死区标记（底部的两小段）
    if (m_deadzone > 0.001f) {
        p.setPen(QPen(col(theme::kTextFaint), 2.0));
        const double y = plot.bottom();
        p.drawLine(QPointF(mapPoint(plot, -m_deadzone, 0).x(), y),
                   QPointF(mapPoint(plot, 0, 0).x(), y));
        p.drawLine(QPointF(mapPoint(plot, 0, 0).x(), y),
                   QPointF(mapPoint(plot, m_deadzone, 0).x(), y));
    }

    // 当前值游标
    if (m_hasLive) {
        const float x = m_raw < -1.0f ? -1.0f : (m_raw > 1.0f ? 1.0f : m_raw);
        const float y = m_out < -1.0f ? -1.0f : (m_out > 1.0f ? 1.0f : m_out);
        const QPointF pt = mapPoint(plot, x, y);

        p.setPen(QPen(col(theme::kOk), 1.0));
        p.drawLine(QPointF(pt.x(), plot.center().y()), pt);
        p.drawLine(QPointF(plot.center().x(), pt.y()), pt);

        p.setBrush(col(theme::kOk));
        p.setPen(Qt::NoPen);
        p.drawEllipse(pt, 4.0, 4.0);
        p.setBrush(Qt::NoBrush);
    }

    // 轴标注
    p.setPen(QPen(col(theme::kTextFaint), 1.0));
    QFont f = p.font();
    f.setPointSizeF(8.0);
    p.setFont(f);
    p.drawText(QRectF(plot.left() - 20, plot.bottom() + 2, 40, 16), Qt::AlignCenter, QStringLiteral("-1"));
    p.drawText(QRectF(plot.center().x() - 20, plot.bottom() + 2, 40, 16), Qt::AlignCenter, QStringLiteral("0"));
    p.drawText(QRectF(plot.right() - 20, plot.bottom() + 2, 40, 16), Qt::AlignCenter, QStringLiteral("1"));
}
