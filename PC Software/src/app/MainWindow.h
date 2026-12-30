#pragma once

#include <QMainWindow>
#include <QString>
#include <QKeySequence>
#include <QVector>
#include "DeviceConfig.h"
#include "AppProfiles.h"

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
class BatteryIndicator;
class QPixmap;
class QSlider;
class QCheckBox;
class QProcess;
class GlView;
class DevicePhoto;
class AxisSelector;
class QProgressBar;
class QSpinBox;
class QLineEdit;
class ShortcutRecorder;
class QButtonGroup;
class QVariantAnimation;
class QPropertyAnimation;
class QTcpServer;
class QTcpSocket;
class QSystemTrayIcon;

class SoftwareBar;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;
    void enableTray();
    void restoreWindow();
    Q_INVOKABLE void setLcedaBridgeEnabled(bool enabled);
    bool lcedaBridgeEnabled() const;

    // 供无头截图 / 自动化使用
    Q_INVOKABLE void switchToPage(int index) { goTo(index); }

    // 把窗口连同 OpenGL 视图一起渲染成图片（不需要窗口在屏幕上可见）
    QPixmap screenshot();

private:

    void closeEvent(QCloseEvent* event) override;
    QSystemTrayIcon* m_tray = nullptr;
    QTcpServer* m_lcedaBridge = nullptr;
    QList<QTcpSocket*> m_lcedaClients;
    QByteArray lcedaStateFrame() const;
    bool eventFilter(QObject* watched,QEvent* event) override;
    QWidget* m_blankTarget=nullptr;
    QPoint m_blankPress;
    bool m_use3D=true;
    QWidget* buildTopBar();
    QWidget* buildSidebar();
    QStackedWidget* m_workspace = nullptr;
    QWidget* buildContent();
    QStackedWidget* m_views = nullptr;
    DevicePhoto* m_keysPhoto = nullptr;
    QWidget* buildFeelPage();
    void goTo(int index);
    void refreshLabels();
    void updateDeviceTitle();
    void applyTheme(bool dark);
    DevicePhoto* m_photo = nullptr;
    QWidget* m_panel = nullptr;
    QWidget *m_pageFade=nullptr,*m_detailFade=nullptr,*m_viewsFade=nullptr;
    QVariantAnimation* m_inspectorSlide = nullptr;
    QPropertyAnimation* m_viewControlsFade = nullptr;
    QButtonGroup* m_actions = nullptr;
    static constexpr int bambuProfile = 4;
    bool m_bambuInForeground = false;
    bool m_lceda2DInForeground = false;
    static constexpr int lcedaProfile = 5;
    static constexpr int photoshopProfile = 6;
    static constexpr int premiereProfile = 7;
    static constexpr int fusionProfile = 8;
    static constexpr int catiaProfile = 9;
    static constexpr int nxProfile = 10;
    static constexpr int profileCount = nxProfile + 1;
    QProcess* m_catiaBridge = nullptr;
    void syncCatiaBridge();
    int m_assign[profileCount][2] = {};
    int m_editProfile=0, m_activeProfile=-1, m_page=0, m_returnPage=0;
    orbi::core::AxisSettings m_settings[profileCount];
    void activateProfile(int profile);
    bool useRotationAxesFor2D() const;
    void apply2DAxisPreference(const AppProfile& app);
    QWidget* buildSettings();
    QWidget* buildAxisReset();
    QWidget* m_header=nullptr;
    bool m_managementLayout=false;
    QWidget* configPage(bool lighting);
    QWidget *m_sidebar=nullptr, *m_profiles=nullptr, *m_footer=nullptr;
    SoftwareBar* m_softwareBar=nullptr;
    QWidget* m_axisReset = nullptr;
    QLabel* m_axisResetHint = nullptr;
    QCheckBox* m_hostMapping=nullptr;
    QWidget* m_mouseOutputControl=nullptr;
    QLabel* m_mouseOutputLabel=nullptr;
    QWidget *m_manage=nullptr, *m_light=nullptr, *m_preferences=nullptr;
    QPushButton *m_back=nullptr, *m_gear=nullptr, *m_apply=nullptr;
    QPushButton *m_name=nullptr;
    AxisSelector *m_selector=nullptr,*m_modelAxes=nullptr;
    BatteryIndicator* m_batteryIcon=nullptr;
    QLineEdit* m_search=nullptr;
    ShortcutRecorder* m_recorder=nullptr;
    QKeySequence m_shortcuts[profileCount][2];
    QProgressBar* m_live=nullptr;
    int m_selected = -1;
    QWidget* m_previewDisconnect = nullptr;
    QWidget* m_configDisconnect = nullptr;
    bool m_connected=true;

    void connectDevice();
    void syncLighting(int generation);
    DeviceSnapshot m_snapshot;
    QWidget* m_manageConfig=nullptr;
    int m_lightGeneration = 0;
    QString m_usbDeviceId;
    std::vector<uint8_t> m_usbButtonChanges;
    qint64 m_flashUntil = 0;
    quint8 m_previousKeys = 0;
    void onTick();
    void setLinkStatus(bool connected, const QString& text);
    void showBatteryReading(int percent, bool charging);
    void refreshBattery();
    bool m_batteryReadPending = false;

    QStackedWidget*       m_stack     = nullptr;
    QLabel*               m_pageTitle = nullptr;
    QVector<QPushButton*> m_nav;
    GlView*               m_gl        = nullptr;
    QLabel*               m_linkLabel = nullptr;
    QLabel*               m_rateValue = nullptr;
    QLabel*               m_battText  = nullptr;

    // ---- 手感页 ----
    QSlider*              m_dzSlider     = nullptr;
    QSlider*              m_scaleSlider  = nullptr;
    QLabel*               m_dzValue      = nullptr;
    QLabel*               m_scaleValue   = nullptr;
    QCheckBox*            m_reverseCheck = nullptr;
    QCheckBox*            m_extendOutput = nullptr;
    QSpinBox*             m_outputLimit = nullptr;
    int                   m_editAxis     = 0;

    // 从控件读值写进处理链并存盘
    void applyFeel();
    void saveFeel();
    // 从处理链读值刷新控件
    void refreshFeelControls();
    void updateAxisSettings(int profile, const orbi::core::AxisSettings& settings);
    void setProfileTitle(const QString& title);

    // ---- 设备 ----
    orbi::core::HidDevice     m_dev;
    orbi::core::AxisProcessor m_axis;
    orbi::core::AxisProcessor m_axisPreview;
    orbi::core::AxisProcessor m_lcedaAxis;
    std::mutex                m_frameMutex;
    orbi::core::OrbiFrame     m_latest;
    std::atomic<bool>         m_hasFrame{false};
    float                     m_axisOut[orbi::core::OrbiFrame::kAxisCount] = {0};
    float                     m_lcedaAxisOut[orbi::core::OrbiFrame::kAxisCount] = {0};

    // ---- 映射与输出 ----
    orbi::core::MappingEngine m_mapping;
    orbi::core::Profile       m_profile;
    orbi::core::AppWatcher    m_watcher;
    AppProfiles               m_apps;          // 按应用生效的配置（%APPDATA%\Orbi\apps\*.json）
    QString                   m_currentApp;    // 当前套用的应用配置 id，空 = 用内置三套之一
    QString                   m_lastForeground;// 上一次记日志的前台窗口，避免刷屏
    void                      applyAppProfile(const AppProfile& app);
    qint64                    m_lastTick     = 0;
    qint64                    m_lastAppCheck = 0;
    quintptr                  m_lastForegroundWindow = 0;

    // ---- 给插件用的共享内存 ----
    orbi::core::SharedStateWriter m_shared;
    uint32_t                      m_lastRateHz = 0;

    // ---- 顶替 3Dconnexion 服务的桥接进程已移除（不再依赖 3DxWare）----

    // 速率统计
    uint64_t m_lastFrameCount = 0;
    uint64_t m_lastRateTick   = 0;
};
