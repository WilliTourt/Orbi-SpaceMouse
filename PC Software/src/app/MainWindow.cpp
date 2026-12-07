#include "MainWindow.h"
#include "DeviceConfig.h"
#include <QtEndian>
#include <bit>
#include <QColor>
#include "GlView.h"
#include "CurveView.h"
#include "ProfileStore.h"
#include "Theme.h"
#include "DevicePhoto.h"
#include <QSettings>
#include <QScrollArea>

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QButtonGroup>
#include <QSlider>
#include <QCheckBox>
#include <QSignalBlocker>
#include <QProcess>
#include <QFile>
#include <QCoreApplication>
#include <QTimer>
#include <QDateTime>
#include <QPainter>
#include <QImage>
#include <QPixmap>

#include <cmath>
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <string>

#include <windows.h>

using namespace orbi::theme;
namespace oc = orbi::core;

namespace {
const QStringList& actionNames() {
    static const QStringList names={"无动作","鼠标左键","鼠标右键","鼠标中键","Esc","退格","撤销"};
    return names;
}
oc::Action buttonAction(int id) {
    oc::Action a;
    if(id>=1 && id<=3){
        a.type=oc::ActionType::MouseClick;
        a.mouseButton=id-1;
    } else if(id>=4 && id<=6){
        a.type=oc::ActionType::Key;
        if(id==4) a.key={oc::scancode::Esc};
        if(id==5) a.key={oc::scancode::Backspace};
        if(id==6) a.key={oc::scancode::Z,false,oc::ModCtrl};
    }
    return a;
}
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    m_pages = {{"设备总览",{}},{"摇杆手感",{}},{"侧键 A",{}},{"侧键 B",{}}};
    for(int i=0;i<2;++i)
        m_assign[i]=qBound(0,QSettings().value(QString("buttons/%1").arg(i),i+1).toInt(),6);

    setWindowTitle(QStringLiteral("Orbi Studio"));
    resize(1200, 780);
    setMinimumSize(960, 640);

    auto* root = new QWidget;
    root->setObjectName(QStringLiteral("Root"));

    auto* v = new QVBoxLayout(root);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    v->addWidget(buildTopBar(), 0);

    auto* body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    body->addWidget(buildSidebar(), 0);
    m_workspace = new QStackedWidget;
    m_workspace->addWidget(buildContent());
    body->addWidget(m_workspace, 1);
    v->addLayout(body, 1);

    setCentralWidget(root);
    applyTheme(QSettings().value("view/dark",false).toBool());

    goTo(0);

    // ---- 默认配置：通用鼠标 ----
    m_profile = oc::profiles::mouseWheel();
    for(int i=0;i<2;++i) m_profile.buttons[i]=buttonAction(m_assign[i]);
    m_mapping.setProfile(&m_profile);
    {
        oc::AxisSettings as;
        as.curve    = m_profile.responseCurve;
        as.deadzone = m_profile.deadzone;
        as.smooth   = m_profile.smooth;
        for (int i = 0; i < oc::OrbiFrame::kAxisCount; ++i) {
            as.scale[i]    = m_profile.axisScale[i];
            as.reversed[i] = m_profile.axisReversed[i];
        }
        m_axis.setSettings(as);
    }

    // ---- 用户上次调好的手感（没有就用默认）----
    {
        oc::AxisSettings as = m_axis.settings();
        if (ProfileStore::load(as))
            m_axis.setSettings(as);
    }
    refreshFeelControls();

    // ---- 设备与刷新 ----
    m_shared.open();          // 给插件读的共享内存
    auto* discovery = new QTimer(this);
    connect(discovery, &QTimer::timeout, this, [this] {
        if (!m_dev.isOpen()) connectDevice();
    });
    discovery->start(1500);
    connectDevice();

    // ---- 自动拉起桥接进程：让原厂 CAD 插件能直接找到"驱动" ----
    {
        const QString bridgePath =
            QCoreApplication::applicationDirPath() + QStringLiteral("/OrbiRpcBridge.exe");
        if (QFile::exists(bridgePath)) {
            m_bridge = new QProcess(this);
            m_bridge->setProgram(bridgePath);
            m_bridge->setArguments({QStringLiteral("--gain"), QStringLiteral("2048")});
            m_bridge->start();
        }
    }

    m_lastRateTick = QDateTime::currentMSecsSinceEpoch();
    m_lastTick     = m_lastRateTick;

    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &MainWindow::onTick);
    // Qt 默认是 CoarseTimer，写 16ms 实际会漂到 20ms 以上而且不均匀，
    // 表现出来就是「不跟手」。精确定时器能把这个抖动压下去。
    timer->setTimerType(Qt::PreciseTimer);
    timer->start(12);   // ~83Hz：够新，也不至于把界面线程压满
}

MainWindow::~MainWindow()
{
    if (m_bridge) {
        m_bridge->terminate();
        m_bridge->waitForFinished(2000);
    }
    m_dev.close();
}

// ------------------------------------------------------------------ 设备

void MainWindow::connectDevice()
{
    oc::HidDeviceInfo info;
    if (!oc::findMultiAxisDevice(info)) {
        setLinkStatus(false, QStringLiteral("等待设备连接"));
        return;
    }

    if (!m_dev.open(info)) {
        setLinkStatus(false, QStringLiteral("打开失败"));
        return;
    }

    m_dev.start(
        [this](const oc::OrbiFrame& f) {
            std::lock_guard<std::mutex> lk(m_frameMutex);
            m_latest   = f;
            m_hasFrame = true;
        },
        [this](bool ok, const std::string&) {
            QMetaObject::invokeMethod(this, [this, ok] {
                if (ok) {
                    syncLighting(++m_lightGeneration);
                    setLinkStatus(true, QStringLiteral("已连接"));
                    return;
                }
                ++m_lightGeneration;
                m_lightConfig.clear();
                m_flashUntil=0;
                m_previousKeys=0;
                if(m_gl) m_gl->setLedColors({});
                m_dev.close();
                m_hasFrame = false;
                m_battText->setText("电量 —");
                m_axis.reset();
                m_mapping.processButtons(0);
                if (m_gl) m_gl->setJoystickPose({});
                if (m_shared.isOpen()) m_shared.publish(oc::OrbiSharedState{});
                setLinkStatus(false, QStringLiteral("已断开，等待重连"));

            }, Qt::QueuedConnection);
        });
    setLinkStatus(false, QStringLiteral("等待设备数据"));
}

void MainWindow::syncLighting(int generation)
{
    if(generation!=m_lightGeneration)return;
    readLightingConfig(this,[this,generation](const QByteArray& cfg){
        if(generation!=m_lightGeneration)return;
        if(cfg.isEmpty()){
            QTimer::singleShot(5000,this,[this,generation]{syncLighting(generation);});
        } else {
            m_lightConfig=cfg;
        }
    });
}

namespace {
oc::OrbiFrame::LedColors lightingPreview(const QByteArray& blob,const oc::OrbiFrame& frame,
                                         qint64 ms,float flash)
{
    oc::OrbiFrame::LedColors leds{};
    const auto* cfg=reinterpret_cast<const quint8*>(blob.constData()+10);
    if(!cfg[17])return leds;
    const QColor plain=QColor::fromRgb(qFromLittleEndian<quint32>(cfg+28));
    const QColor key=QColor::fromRgb(qFromLittleEndian<quint32>(cfg+40));
    const float gamma=qBound(1.f,std::bit_cast<float>(qFromLittleEndian<quint32>(cfg+20)),4.f);
    const float x=float(frame.axis[3])/350, y=float(frame.axis[4])/350;
    const double tilt=.1+.9*std::min(1.f,std::hypot(x,y));
    constexpr double tau=6.283185307;
    for(int i=0;i<10;++i){
        QColor c=plain;
        double level=1;
        const double phase=i/10.;
        switch(cfg[32]){
        case 1: level=.55-.45*std::cos(tau*(ms%3000)/3000.);break;
        case 2: level=.575+.425*std::cos(tau*(phase-(ms%2000)/2000.));break;
        case 3: case 4: case 6: {
            double hue=phase;
            if(cfg[32]==4) hue+=((ms/8)%256)/256.;
            if(cfg[32]==6){hue+=.5+std::atan2(y,x)/tau;level=tilt;}
            c=QColor::fromHsvF(hue-std::floor(hue),1,180./255.);
            break;
        }
        case 5: level=tilt;break;
        }
        const double base[]={c.redF(),c.greenF(),c.blueF()};
        const double overlay[]={key.redF(),key.greenF(),key.blueF()};
        for(int ch=0;ch<3;++ch){
            double signal=base[ch]*level*(1-flash)+overlay[ch]*flash;
            double pwm=std::pow(signal,gamma)*cfg[18]/100.*cfg[24+ch]/255.;
            leds[i][ch]=quint8(std::lround(255*std::pow(std::clamp(pwm,0.,1.),1./2.2)));
        }
    }
    return leds;
}
}

void MainWindow::onTick()
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    double dt = m_lastTick ? double(nowMs - m_lastTick) / 1000.0 : 0.016;
    dt = std::clamp(dt, 0.001, 0.100);
    m_lastTick = nowMs;

    oc::OrbiFrame f;
    bool has = false;
    {
        std::lock_guard<std::mutex> lk(m_frameMutex);
        if (m_hasFrame) {
            f   = m_latest;
            has = true;
        }
    }

    if (has) {
        m_axis.process(f, m_axisOut);
        if (m_gl) {
            if(m_lightConfig.size()==120){
                const auto* cfg=reinterpret_cast<const quint8*>(m_lightConfig.constData()+10);
                const int duration=qFromLittleEndian<quint16>(cfg+36);
                const int pressed=f.buttons & ~m_previousKeys;
                const int sides=((pressed&7)?1:0) | ((pressed&56)?2:0);
                if(cfg[33] && (sides&cfg[34]))m_flashUntil=nowMs+duration;
                m_previousKeys=f.buttons;
                const float flash=duration && cfg[33] ? std::clamp(float(m_flashUntil-nowMs)/duration,0.f,1.f):0.f;
                m_gl->setLedColors(lightingPreview(m_lightConfig,f,nowMs,flash));
            }
            m_gl->setJoystickPose(f);
        }

        for (int i = 0; i < m_axisValues.size() && i < oc::OrbiFrame::kAxisCount; ++i) {
            const float v = m_axisOut[i];

            // 只有显示值真的变了才改文字；只有"亮/暗"状态翻转才改样式表。
            // setStyleSheet 会触发整个控件的样式重算，每帧调六次足够把界面拖垮。
            if (std::fabs(v - m_axisShown[i]) > 0.004f || (v == 0.0f && m_axisShown[i] != 0.0f)) {
                m_axisShown[i] = v;
                m_axisValues[i]->setText(QString::number(v, 'f', 2));
            }

            const bool active = std::fabs(v) > 0.02f;
            if (active != m_axisActive[i]) {
                m_axisActive[i] = active;
                m_axisValues[i]->setStyleSheet(
                    QStringLiteral("color:%1;font-size:16px;font-weight:600;")
                        .arg(active ? QString::fromLatin1(kAccent) : QString::fromLatin1(kText)));
            }
        }

        // 手感页的曲线游标：画「现在推的力度」落在哪
        if (m_curve && m_editAxis >= 0 && m_editAxis < oc::OrbiFrame::kAxisCount) {
            const float raw = float(f.axis[m_editAxis]) / float(oc::OrbiFrame::kLogicalMax);
            m_curve->setLive(raw, m_axisOut[m_editAxis]);
        }

        // 输出到系统（开关关着时内部直接返回）
        m_mapping.processAxes(m_axisOut, dt);
        m_mapping.processButtons(f.buttons);

        // 同步给插件
        if (m_shared.isOpen()) {
            oc::OrbiSharedState s;
            for (int i = 0; i < oc::OrbiFrame::kAxisCount; ++i)
                s.axis[i] = m_axisOut[i];
            s.buttons = f.buttons;
            s.period  = float(dt);
            s.rateHz  = m_lastRateHz;
            s.flags   = oc::FlagConnected | (m_mapping.enabled() ? oc::FlagOutputOn : 0u);
            std::snprintf(s.deviceName, sizeof(s.deviceName), "Orbi SpaceMouse");
            m_shared.publish(s);
        }
    }

    // 宏队列
    {
        using namespace std::chrono;
        const uint64_t nowUs =
            uint64_t(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
        m_mapping.tick(nowUs);
    }

    // 前台应用（每 500ms）
    if (nowMs - m_lastAppCheck >= 500) {
        m_lastAppCheck = nowMs;
        const auto app = m_watcher.query();
        if (m_appLabel) {
            if (app.valid)
                m_appLabel->setText(QStringLiteral("当前：%1").arg(QString::fromStdString(app.exeName)));
            else
                m_appLabel->setText(QStringLiteral("当前：—"));
        }
    }

    // 采样率统计（每秒一次）
    if (m_rateValue && nowMs - qint64(m_lastRateTick) >= 1000) {
        const uint64_t c    = m_dev.frameCount();
        const uint64_t rate = c - m_lastFrameCount;
        m_lastFrameCount = c;
        m_lastRateTick   = uint64_t(nowMs);
        m_lastRateHz     = uint32_t(rate);
        m_rateValue->setText(QString::number(rate));
    }
}

void MainWindow::setLinkStatus(bool connected, const QString& text)
{
    if (m_linkLabel) {
        m_linkLabel->setText(text);
        m_linkLabel->setStyleSheet(
            QStringLiteral("color:%1;font-size:12px;")
                .arg(connected ? QString::fromLatin1(kTextDim) : QString::fromLatin1(kErr)));
    }
}

// ------------------------------------------------------------------ 顶栏

QWidget* MainWindow::buildTopBar()
{
    auto* w = new QWidget;
    w->setObjectName(QStringLiteral("TopBar"));
    w->setFixedHeight(72);

    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(26, 0, 24, 0);
    h->setSpacing(10);

    auto* name = new QLabel(QStringLiteral("ORBI SPACEMOUSE"));
    name->setObjectName(QStringLiteral("DeviceName"));
    h->addWidget(name);

    m_appLabel = new QLabel(QStringLiteral("当前：—"));
    m_appLabel->setObjectName(QStringLiteral("Dim"));
    h->addSpacing(16);
    h->addWidget(m_appLabel);

    h->addStretch(1);

    for(const auto& app:QStringList{"Blender","SolidWorks"}){
        auto* icon=new QLabel;
        icon->setPixmap(QPixmap(":/art/"+app.toLower()+".png").scaled(24,24,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        icon->setToolTip(app);
        h->addWidget(icon);
    }
    h->addSpacing(12);
    m_rateValue=new QLabel("0");
    h->addWidget(m_rateValue);
    h->addWidget(new QLabel("Hz"));
    h->addSpacing(12);
    m_outputToggle=new QPushButton("系统输出 · 关");
    m_outputToggle->setObjectName("Mode");
    m_outputToggle->setCheckable(true);
    connect(m_outputToggle,&QPushButton::toggled,this,[this](bool on){
        m_mapping.setEnabled(on);
        m_outputToggle->setText(on ? "系统输出 · 开" : "系统输出 · 关");
    });
    h->addWidget(m_outputToggle);
    auto* dark = new QPushButton("深色模式");
    dark->setObjectName("Mode");
    dark->setCheckable(true);
    dark->setChecked(QSettings().value("view/dark",false).toBool());
    h->addWidget(dark);
    connect(dark,&QPushButton::toggled,this,[this](bool enabled){
        applyTheme(enabled);
        QSettings().setValue("view/dark",enabled);
    });
    return w;
}

// ------------------------------------------------------------------ 侧栏

QWidget* MainWindow::buildSidebar()
{
    auto* w = new QWidget;
    w->setObjectName(QStringLiteral("Sidebar"));
    w->setFixedWidth(148);

    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(14, 18, 14, 16);
    v->setSpacing(3);

    v->addStretch(1);
    auto* group = new QButtonGroup(this);
    group->setExclusive(true);

    for (int i = 0; i < 3; ++i) {
        auto* btn = new QPushButton(QStringList{"设备总览","摇杆","侧键"}[i]);
        btn->setObjectName(QStringLiteral("NavBtn"));
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setMinimumHeight(36);
        group->addButton(btn, i);
        m_nav.append(btn);
        v->addWidget(btn);
        connect(btn, &QPushButton::clicked, this, [this, i] { goTo(i); });
    }

    auto* configButton=new QPushButton(QStringLiteral("设备配置"));
    configButton->setObjectName("NavBtn");
    configButton->setCheckable(true);
    group->addButton(configButton);
    v->addWidget(configButton);
    connect(configButton,&QPushButton::clicked,this,[this]{
        if(m_workspace->count()==1) m_workspace->addWidget(createDeviceConfig(m_workspace,[this](const QByteArray& cfg){
            ++m_lightGeneration;
            m_lightConfig=cfg;
        }));
        m_workspace->setCurrentIndex(1);
    });

    v->addStretch(1);

    auto* status = new QWidget;
    auto* sh = new QHBoxLayout(status);
    sh->setContentsMargins(8, 8, 8, 4);
    sh->setSpacing(8);

    auto* dot = new QWidget;
    dot->setObjectName(QStringLiteral("StatusDot"));
    dot->setFixedSize(8, 8);

    m_linkLabel = new QLabel(QStringLiteral("连接中…"));
    m_linkLabel->setObjectName(QStringLiteral("Dim"));

    sh->addWidget(dot);
    sh->addWidget(m_linkLabel);
    sh->addStretch(1);
    m_battText=new QLabel("电量 —");
    m_battText->setObjectName("Dim");
    v->addWidget(m_battText);
    v->addWidget(status);
    auto updateBattery=[this]{
        if(!m_hasFrame)return;
        readDeviceBattery(this,[this](int percent){
            m_battText->setText(percent>=0 && m_hasFrame ? QString("电量 %1%").arg(percent) : QString("电量 —"));
        });
    };
    auto* batteryTimer=new QTimer(this);
    connect(batteryTimer,&QTimer::timeout,this,updateBattery);
    batteryTimer->start(60000);
    QTimer::singleShot(3500,this,updateBattery);

    return w;
}

// ------------------------------------------------------------------ 内容

QWidget* MainWindow::buildContent()
{
    auto* page = new QWidget;
    page->setObjectName("Content");
    auto* row = new QHBoxLayout(page);
    row->setContentsMargins(8,16,16,16);
    auto* center = new QVBoxLayout;
    m_modeBar=new QWidget;
    auto* modes = new QHBoxLayout(m_modeBar);
    auto* group = new QButtonGroup(this);
    modes->addStretch();
    auto* views = new QStackedWidget;
    m_views=views;
    auto* photo = new DevicePhoto;
    m_photo = photo;
    views->addWidget(photo);
    m_gl = new GlView;
    views->addWidget(m_gl);
    m_keysPhoto=new DevicePhoto(true);
    views->addWidget(m_keysPhoto);
    m_keysPhoto->selected=[this](int part){goTo(part+1);};
    for(int i=0;i<2;++i){
        auto* b = new QPushButton(i ? "3D 模型" : "渲染图");
        b->setObjectName("Mode");
        b->setCheckable(true);
        group->addButton(b,i);
        modes->addWidget(b);
    }
    int mode = QSettings().value("view/model",false).toBool() ? 1 : 0;
    group->button(mode)->setChecked(true);
    views->setCurrentIndex(mode);
    connect(group,&QButtonGroup::idClicked,this,[views](int i){
        views->setCurrentIndex(i);
        QSettings().setValue("view/model",i==1);
    });
    auto* interior = new QCheckBox("查看内部");
    modes->insertWidget(1,interior);
    interior->setVisible(mode == 1);
    connect(interior,&QCheckBox::toggled,m_gl,&GlView::setInteriorVisible);
    connect(group,&QButtonGroup::idClicked,interior,[interior](int i){interior->setVisible(i == 1);});
    center->addWidget(m_modeBar);
    center->addWidget(views,1);
    m_axisBar=new QWidget;
    auto* axisStrip=new QHBoxLayout(m_axisBar);
    axisStrip->addStretch();
    auto* axes=new QButtonGroup(this);
    for(const auto& axis:QStringList{"X","Y","Z","Rx","Ry","Rz"}){
        auto* button=new QPushButton(axis);
        button->setObjectName("Mode");
        button->setCheckable(true);
        int index=axes->buttons().size();
        axes->addButton(button,index);
        axisStrip->addWidget(button);
        connect(button,&QPushButton::clicked,this,[this,index]{m_axisButtons[index]->click();});
    }
    axes->button(0)->setChecked(true);
    axisStrip->addStretch();
    center->addWidget(m_axisBar);
    row->addLayout(center,1);

    auto* panel = new QWidget;
    panel->setObjectName("Inspector");
    panel->setFixedWidth(334);
    m_panel = panel;
    auto* side = new QVBoxLayout(panel);
    side->setContentsMargins(16,18,16,16);
    auto* heading = new QHBoxLayout;
    m_pageTitle = new QLabel;
    m_pageTitle->setObjectName("DeviceName");
    heading->addWidget(m_pageTitle,1);
    auto* close = new QPushButton("×");
    close->setAccessibleName("关闭设置");
    close->setObjectName("Mode");
    connect(close,&QPushButton::clicked,this,[this]{goTo(0);});
    heading->addWidget(close);
    side->addLayout(heading);
    m_stack = new QStackedWidget;
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(buildFeelPage());
    m_stack->addWidget(scroll);
    auto* actions = new QWidget;
    auto* list = new QVBoxLayout(actions);
    list->setContentsMargins(0,16,0,0);
    list->addWidget(new QLabel("按下时执行"));
    m_actions = new QButtonGroup(this);
    for(int i=0;i<actionNames().size();++i){
        auto* b = new QPushButton(actionNames()[i]);
        b->setCheckable(true);
        b->setObjectName("Action");
        list->addWidget(b);
        m_actions->addButton(b,i);
    }
    list->addStretch();
    connect(m_actions,&QButtonGroup::idClicked,this,[this](int action){
        const int button=m_selected-1;
        if(button<0 || button>1)return;
        m_assign[button]=action;
        m_profile.buttons[button]=buttonAction(action);
        QSettings().setValue(QString("buttons/%1").arg(button),action);
        refreshLabels();
    });
    m_stack->addWidget(actions);
    side->addWidget(m_stack,1);
    row->addWidget(panel);
    photo->selected=[this](int part){goTo(part+1);};
    connect(m_gl,&GlView::partClicked,this,[this](int part){goTo(part+1);});
    return page;
}


QWidget* MainWindow::buildFeelPage()
{
    auto* page = new QWidget;
    auto* h    = new QVBoxLayout(page);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(12);

    // ---------------- 左：曲线 ----------------
    auto* left = new QWidget;
    left->setObjectName(QStringLiteral("Card"));
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(16, 14, 16, 14);
    lv->setSpacing(6);

    auto* title = new QLabel(QStringLiteral("响应曲线"));
    title->setObjectName(QStringLiteral("CardTitle"));

    auto* hint = new QLabel(
        QStringLiteral("横轴是你推的力度，纵轴是实际送出去的输出。绿点跟着你的手走，虚线是线性参考。"));
    hint->setObjectName(QStringLiteral("PageSub"));
    hint->setWordWrap(true);

    m_curve = new CurveView;

    lv->addWidget(title);
    lv->addWidget(hint);
    lv->addWidget(m_curve, 1);
    m_curve->setFixedHeight(95);
    h->addWidget(left);

    // ---------------- 右：参数 ----------------
    auto* right = new QWidget;
    right->setObjectName(QStringLiteral("Card"));
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(16, 14, 16, 14);
    rv->setSpacing(9);

    auto* t2 = new QLabel(QStringLiteral("参数"));
    t2->setObjectName(QStringLiteral("CardTitle"));
    rv->addWidget(t2);

    // 轴选择
    static const char* kAxisNames[6] = {"X", "Y", "Z", "Rx", "Ry", "Rz"};
    auto* group = new QButtonGroup(this);
    group->setExclusive(true);

    auto* axisRow = new QHBoxLayout;
    axisRow->setSpacing(2);
    for (int i = 0; i < 6; ++i) {
        auto* b = new QPushButton(QString::fromLatin1(kAxisNames[i]));
        b->setObjectName(QStringLiteral("ToggleBtn"));
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setMinimumHeight(30);
        b->setMinimumWidth(24);
        b->setChecked(i == 0);
        group->addButton(b, i);
        m_axisButtons.append(b);
        b->setStyleSheet("padding: 2px;");
        axisRow->addWidget(b);
    }
    rv->addLayout(axisRow);
    for(auto* axis:m_axisButtons)axis->hide();

    connect(group, &QButtonGroup::idClicked, this, [this](int id) {
        m_editAxis = id;
        refreshFeelControls();
    });

    // 滑块行：标题 + 当前值 + 滑块
    auto makeRow = [&](const QString& name, QSlider*& slider, QLabel*& value, int lo, int hi,
                       int init) -> QWidget* {
        auto* box = new QWidget;
        auto* v   = new QVBoxLayout(box);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(2);

        auto* head = new QHBoxLayout;
        auto* cap  = new QLabel(name);
        cap->setObjectName(QStringLiteral("PageSub"));

        value = new QLabel(QStringLiteral("—"));
        value->setStyleSheet(QStringLiteral("color:%1;font-size:12px;font-weight:600;")
                                 .arg(QString::fromLatin1(kAccent)));

        head->addWidget(cap);
        head->addStretch(1);
        head->addWidget(value);

        slider = new QSlider(Qt::Horizontal);
        slider->setRange(lo, hi);
        slider->setValue(init);
        slider->setCursor(Qt::PointingHandCursor);

        v->addLayout(head);
        v->addWidget(slider);

        connect(slider, &QSlider::valueChanged, this, [this] { applyFeel(); });
        return box;
    };

    rv->addWidget(makeRow(QStringLiteral("死区"), m_dzSlider, m_dzValue, 0, 400, 20));
    rv->addWidget(makeRow(QStringLiteral("曲线（1.0 线性，越大越精细）"), m_curveSlider, m_curveValue,
                          20, 400, 100));
    rv->addWidget(makeRow(QStringLiteral("平滑"), m_smoothSlider, m_smoothValue, 0, 95, 30));
    rv->addWidget(makeRow(QStringLiteral("当前轴倍率"), m_scaleSlider, m_scaleValue, 5, 300, 100));

    m_reverseCheck = new QCheckBox(QStringLiteral("反相（这个轴的方向反过来）"));
    m_reverseCheck->setCursor(Qt::PointingHandCursor);
    connect(m_reverseCheck, &QCheckBox::toggled, this, [this] { applyFeel(); });
    rv->addWidget(m_reverseCheck);

    rv->addStretch(1);

    auto* reset = new QPushButton(QStringLiteral("恢复默认"));
    reset->setObjectName(QStringLiteral("ToggleBtn"));
    reset->setCursor(Qt::PointingHandCursor);
    reset->setMinimumHeight(32);
    connect(reset, &QPushButton::clicked, this, [this] {
        oc::AxisSettings s;
        m_axis.setSettings(s);
        ProfileStore::save(s);
        refreshFeelControls();
    });
    rv->addWidget(reset);

    h->addWidget(right,1);
    return page;
}

void MainWindow::applyFeel()
{
    if (!m_feelReady)
        return;

    oc::AxisSettings s = m_axis.settings();
    if (m_dzSlider)
        s.deadzone = float(m_dzSlider->value()) / 1000.0f;
    if (m_curveSlider)
        s.curve = float(m_curveSlider->value()) / 100.0f;
    if (m_smoothSlider)
        s.smooth = float(m_smoothSlider->value()) / 100.0f;

    const int ax = (m_editAxis >= 0 && m_editAxis < 6) ? m_editAxis : 0;
    if (m_scaleSlider)
        s.scale[ax] = float(m_scaleSlider->value()) / 100.0f;
    if (m_reverseCheck)
        s.reversed[ax] = m_reverseCheck->isChecked();

    m_axis.setSettings(s);
    ProfileStore::save(s);

    if (m_dzValue)
        m_dzValue->setText(QString::number(s.deadzone, 'f', 3));
    if (m_curveValue)
        m_curveValue->setText(QString::number(s.curve, 'f', 2));
    if (m_smoothValue)
        m_smoothValue->setText(QString::number(s.smooth, 'f', 2));
    if (m_scaleValue)
        m_scaleValue->setText(QString::number(s.scale[ax], 'f', 2));

    if (m_curve) {
        m_curve->setParams(s.deadzone, s.curve);
        m_curve->setReversed(s.reversed[ax]);
    }
}

void MainWindow::refreshFeelControls()
{
    const oc::AxisSettings& s = m_axis.settings();
    const int ax = (m_editAxis >= 0 && m_editAxis < 6) ? m_editAxis : 0;

    auto setSlider = [](QSlider* slider, int v) {
        if (!slider)
            return;
        QSignalBlocker block(slider);
        slider->setValue(v);
    };

    setSlider(m_dzSlider, int(s.deadzone * 1000.0f + 0.5f));
    setSlider(m_curveSlider, int(s.curve * 100.0f + 0.5f));
    setSlider(m_smoothSlider, int(s.smooth * 100.0f + 0.5f));
    setSlider(m_scaleSlider, int(s.scale[ax] * 100.0f + 0.5f));

    if (m_reverseCheck) {
        QSignalBlocker block(m_reverseCheck);
        m_reverseCheck->setChecked(s.reversed[ax]);
    }

    if (m_dzValue)
        m_dzValue->setText(QString::number(s.deadzone, 'f', 3));
    if (m_curveValue)
        m_curveValue->setText(QString::number(s.curve, 'f', 2));
    if (m_smoothValue)
        m_smoothValue->setText(QString::number(s.smooth, 'f', 2));
    if (m_scaleValue)
        m_scaleValue->setText(QString::number(s.scale[ax], 'f', 2));

    if (m_curve) {
        m_curve->setParams(s.deadzone, s.curve);
        m_curve->setReversed(s.reversed[ax]);
    }

    m_feelReady = true;
}

QWidget* MainWindow::makeInfoChip(const QString& caption, const QString& value,
                                  const QString& unit, const QString& accent,
                                  QLabel** valueOut)
{
    auto* chip = new QWidget;
    chip->setObjectName(QStringLiteral("Card"));
    chip->setMinimumHeight(62);
    chip->setMaximumHeight(62);

    auto* v = new QVBoxLayout(chip);
    v->setContentsMargins(14, 8, 14, 8);
    v->setSpacing(1);

    auto* cap = new QLabel(caption);
    cap->setObjectName(QStringLiteral("CardTitle"));

    auto* row = new QHBoxLayout;
    row->setSpacing(4);

    auto* val = new QLabel(value);
    val->setStyleSheet(QStringLiteral("color:%1;font-size:16px;font-weight:600;").arg(accent));

    row->addWidget(val);
    if (!unit.isEmpty()) {
        auto* u = new QLabel(unit);
        u->setObjectName(QStringLiteral("MetricUnit"));
        row->addWidget(u, 0, Qt::AlignBottom);
    }
    row->addStretch(1);

    v->addWidget(cap);
    v->addLayout(row);

    if (valueOut)
        *valueOut = val;
    return chip;
}

QWidget* MainWindow::buildPlaceholderPage(const QString& title, const QString& desc)
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);

    auto* card = new QWidget;
    card->setObjectName(QStringLiteral("Card"));

    auto* cv = new QVBoxLayout(card);
    cv->setContentsMargins(28, 40, 28, 40);
    cv->setAlignment(Qt::AlignCenter);

    auto* t = new QLabel(title);
    t->setAlignment(Qt::AlignCenter);
    t->setStyleSheet(QStringLiteral("font-size:15px;font-weight:600;color:#3a3a42;"));

    auto* d = new QLabel(desc);
    d->setObjectName(QStringLiteral("Dim"));
    d->setAlignment(Qt::AlignCenter);

    cv->addWidget(t);
    cv->addSpacing(6);
    cv->addWidget(d);

    v->addWidget(card, 1);
    return page;
}

void MainWindow::goTo(int index)
{
    if(index<0 || index>=m_pages.size())return;
    m_workspace->setCurrentIndex(0);
    m_selected=index-1;
    m_panel->setVisible(index!=0);
    if(index){
        m_pageTitle->setText(m_pages[index].title);
        m_stack->setCurrentIndex(index==1 ? 0 : 1);
        if(index>=2)m_actions->button(m_assign[index-2])->setChecked(true);
    }
    m_nav[qMin(index,2)]->setChecked(true);
    m_modeBar->setVisible(index==0);
    m_axisBar->setVisible(index==1);
    m_gl->setTopView(index==1);
    m_views->setCurrentIndex(index==0 ? int(QSettings().value("view/model",false).toBool()) : index==1 ? 1 : 2);
    refreshLabels();
}

void MainWindow::applyTheme(bool dark)
{
    qApp->setStyleSheet(orbi::theme::colors(dark));
    m_photo->setDark(dark);
    m_gl->setDark(dark);
}

void MainWindow::refreshLabels(){
    m_keysPhoto->setLabels({"","侧键 A · "+actionNames()[m_assign[0]],"侧键 B · "+actionNames()[m_assign[1]]},m_selected);
    m_photo->setLabels({"摇杆手感", "侧键 A · "+actionNames()[m_assign[0]],
        "侧键 B · "+actionNames()[m_assign[1]]},m_selected);
}

// ------------------------------------------------------------------ 截图

QPixmap MainWindow::screenshot()
{
    QPixmap base = grab();

    if (m_gl && m_gl->isVisible()) {
        const QImage gl = m_gl->grabFramebuffer();
        if (!gl.isNull()) {
            const QPoint pt = m_gl->mapTo(this, QPoint(0, 0));
            const qreal dpr = base.devicePixelRatio();
            QPainter p(&base);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            const QRectF target(pt.x(), pt.y(),
                                gl.width() / dpr, gl.height() / dpr);
            p.drawImage(target, gl, QRectF(0, 0, gl.width(), gl.height()));
            p.end();
        }
    }
    return base;
}
