#pragma once

#include <QWidget>
#include <QColor>
#include <QString>

// 单根轴的可视化条：标签 + 中心零点 + 双向填充 + 数值
class AxisBar : public QWidget
{
    Q_OBJECT

public:
    explicit AxisBar(QString label, QColor color, QWidget* parent = nullptr);

    void setValue(double v);          // 归一化值 -1.0 .. 1.0
    double value() const { return m_value; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* e) override;

private:
    QString m_label;
    QColor  m_color;
    double  m_value = 0.0;
};
