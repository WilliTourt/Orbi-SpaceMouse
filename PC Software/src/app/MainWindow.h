#pragma once

#include <QMainWindow>
#include <QString>
#include <QVector>

#include <atomic>
#include <mutex>

#include "device/HidDevice.h"
#include "engine/AxisProcessor.h"
#include "engine/MappingEngine.h"
#include "config/Profile.h"
#include "app/AppWatcher.h"
#include "shared/OrbiSharedState.h"

class QStackedWidget;
class QPushButton;
class QLabel;
class QPixmap;
class QSlider;
class QCheckBox;
class QProcess;
class GlView;
class DevicePhoto;
class QButtonGroup;
class AxisBar;
class CurveView;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    // 供无头截图 / 自动化使用
    Q_INVOKABLE void switchToPage(int index) { goTo(index); }

    // 把窗口连同 OpenGL 视图一起渲染成图片（不需要窗口在屏幕上可见）
    QPixmap screenshot();

private:
    struct PageInfo { QString title; QString subtitle; };

    QWidget* buildTopBar();
    QWidget* buildSidebar();
    QStackedWidget* m_workspace = nullptr;
    QWidget* buildContent();
    QWidget* m_modeBar = nullptr;
    QWidget* m_axisBar = nullptr;
    QStackedWidget* m_views = nullptr;
    DevicePhoto* m_keysPhoto = nullptr;
    QWidget* buildDevicePage();
    QWidget* buildFeelPage();
    QWidget* buildPlaceholderPage(const QString& title, const QString& desc);
    QWidget* makeInfoChip(const QString& caption, const QString& value,
                          const QString& unit, const QString& accent,
                          QLabel** valueOut = nullptr);
    void goTo(int index);
    void refreshLabels();
    void applyTheme(bool dark);
    DevicePhoto* m_photo = nullptr;
    QWidget* m_panel = nullptr;
    QButtonGroup* m_actions = nullptr;
    int m_assign[2] = {1,2};
    int m_selected = -1;

    void connectDevice();
    void syncLighting(int generation);
    QByteArray m_lightConfig;
    int m_lightGeneration = 0;
    qint64 m_flashUntil = 0;
    quint8 m_previousKeys = 0;
    void onTick();
    void setLinkStatus(bool connected, const QString& text);

    QStackedWidget*       m_stack     = nullptr;
    QLabel*               m_pageTitle = nullptr;
    QLabel*               m_pageSub   = nullptr;
    QVector<QPushButton*> m_nav;
    QVector<PageInfo>     m_pages;
    GlView*               m_gl        = nullptr;
    QVector<QLabel*>      m_axisValues;
    bool                  m_axisActive[6] = {false, false, false, false, false, false};
    float                 m_axisShown[6]  = {0, 0, 0, 0, 0, 0};
    QLabel*               m_linkLabel = nullptr;
    QLabel*               m_rateValue = nullptr;
    QLabel*               m_battText  = nullptr;

    // ---- 手感页 ----
    CurveView*            m_curve        = nullptr;
    QVector<QPushButton*> m_axisButtons;
    QSlider*              m_dzSlider     = nullptr;
    QSlider*              m_curveSlider  = nullptr;
    QSlider*              m_smoothSlider = nullptr;
    QSlider*              m_scaleSlider  = nullptr;
    QLabel*               m_dzValue      = nullptr;
    QLabel*               m_curveValue   = nullptr;
    QLabel*               m_smoothValue  = nullptr;
    QLabel*               m_scaleValue   = nullptr;
    QCheckBox*            m_reverseCheck = nullptr;
    int                   m_editAxis     = 0;
    bool                  m_feelReady    = false;

    // 从控件读值写进处理链并存盘
    void applyFeel();
    // 从处理链读值刷新控件
    void refreshFeelControls();

    // ---- 设备 ----
    orbi::core::HidDevice     m_dev;
    orbi::core::AxisProcessor m_axis;
    std::mutex                m_frameMutex;
    orbi::core::OrbiFrame     m_latest;
    std::atomic<bool>         m_hasFrame{false};
    float                     m_axisOut[orbi::core::OrbiFrame::kAxisCount] = {0};

    // ---- 映射与输出 ----
    orbi::core::MappingEngine m_mapping;
    orbi::core::Profile       m_profile;
    orbi::core::AppWatcher    m_watcher;
    QPushButton*              m_outputToggle = nullptr;
    QLabel*                   m_appLabel     = nullptr;
    qint64                    m_lastTick     = 0;
    qint64                    m_lastAppCheck = 0;

    // ---- 给插件用的共享内存 ----
    orbi::core::SharedStateWriter m_shared;
    uint32_t                      m_lastRateHz = 0;

    // ---- 顶替 3Dconnexion 服务的桥接进程（由本程序自动拉起）----
    QProcess*                     m_bridge = nullptr;

    // 速率统计
    uint64_t m_lastFrameCount = 0;
    uint64_t m_lastRateTick   = 0;
};
