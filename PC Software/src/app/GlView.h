#pragma once

#include <QOpenGLWidget>
#include <QOpenGLFunctions_3_3_Core>
#include <QMatrix4x4>
#include <QVector3D>
#include <QPoint>
#include <QPushButton>
#include <QVariantAnimation>
#include <array>

#include "StlModel.h"
#include "device/OrbiFrame.h"

class QOpenGLShaderProgram;
class QOpenGLBuffer;
class QOpenGLVertexArrayObject;

// 设备视图。
// 优先渲染真实设备模型（STL），加载不到就退回占位立方体。
// 支持：鼠标拖动旋转、滚轮缩放、外部驱动姿态旋转。
class GlView : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core
{
    Q_OBJECT

public:
    explicit GlView(QWidget* parent = nullptr);
    ~GlView() override;

    // 设备姿态驱动：弧度或任意单位，内部只取方向
    void setJoystickPose(const orbi::core::OrbiFrame& frame);
    void setLedColors(const orbi::core::OrbiFrame::LedColors& colors);
    void setTopView(bool on);
    void setButtonView(bool on);
    bool axisViewReady() const { return m_topView && m_orbit.currentTime()==m_orbit.duration(); }
    void setDark(bool dark) { m_dark = dark; update(); }
    void setInteriorVisible(bool visible) { m_interiorVisible = visible; update(); }
    void setGuides(bool visible);
    void setLabels(const QStringList& labels,int active);
    void setAutoSpin(bool on);

signals:
    void orbitFinished();
    void backgroundClicked();
    void partClicked(int part);
protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;

private:
    std::array<QPushButton*,4> m_labels{};
    QWidget* m_leaders=nullptr;
    bool m_guides=false;
    void positionGuides(const QMatrix4x4& transform);
    void buildCube();
    bool buildModel();

    QOpenGLShaderProgram*      m_prog  = nullptr;
    QOpenGLVertexArrayObject*  m_vao   = nullptr;
    QOpenGLBuffer*             m_vbo   = nullptr;
    QOpenGLBuffer*             m_ibo   = nullptr;
    int                        m_indexCount = 0;

    QVector<int> m_counts;
    QVector<QVector3D> m_internalColors;
    orbi::core::OrbiFrame::LedColors m_ledColors = orbi::core::OrbiFrame{}.ledColors;
    GLuint m_behindLens=0;
    QSize m_lensBufferSize;
    bool m_topView = false;
    QVariantAnimation m_orbit;
    QVariantAnimation m_buttonOrbit;
    bool m_buttonView=false;
    bool m_dark = false;
    bool m_interiorVisible = false;
    QPoint m_press;
    bool m_moved = false;
    bool m_picking = false;
    QOpenGLVertexArrayObject*  m_modelVao   = nullptr;
    QOpenGLBuffer*             m_modelVbo   = nullptr;
    int                        m_modelVerts = 0;
    bool                       m_haveModel  = false;

    // 相机（轨道）
    float m_yaw   = 30.8f;
    float m_pitch = 26.0f;
    float m_dist  = 15.2f;

    // 设备姿态（叠加在模型上）
    QMatrix4x4 m_joystickPose;

    // 交互
    QPoint m_lastPos;
    bool   m_dragging = false;
    bool   m_autoSpin = false;
    float  m_spinAngle = 0.0f;
};
