#pragma once

#include <QWidget>

// 响应曲线预览。
//
// 横轴 = 设备原始输入（-1…1），纵轴 = 送出去的输出（-1…1）。
// 曲线形状完全照 AxisProcessor 的真实流水线画：
//   死区重映射 → 保号幂曲线 →（倍率/反相不在图上体现，那是逐轴的缩放）
// 图上那个点就是「你现在推的力度」经过这条曲线之后会变成什么。
class CurveView : public QWidget
{
    Q_OBJECT

public:
    explicit CurveView(QWidget* parent = nullptr);

    void setParams(float deadzone, float curve);

    // raw: 当前原始输入 -1…1；out: 处理后输出 -1…1
    void setLive(float raw, float out);
    void clearLive();

    // 反相时曲线会镜像，图上要能看出来
    void setReversed(bool on);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    float shape(float x) const;
    QPointF mapPoint(const QRectF& plot, float x, float y) const;

    float m_deadzone = 0.02f;
    float m_curve    = 1.0f;
    float m_raw      = 0.0f;
    float m_out      = 0.0f;
    bool  m_reversed = false;
    bool  m_hasLive  = false;
};
