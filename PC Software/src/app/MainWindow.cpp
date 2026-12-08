#include "HoverButton.h"
#include "MainWindow.h"
#include "DeviceConfig.h"
#include "AxisSelector.h"
#include <QGridLayout>
#include <QAbstractSpinBox>
#include <QVariantAnimation>
#include <QProgressBar>
#include <QLineEdit>
#include <QKeySequenceEdit>
#include "ConfigComboBox.h"
#include <QMessageBox>
#include <QShortcut>
#include <QtEndian>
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
#include <QGraphicsOpacityEffect>
#include <QGraphicsColorizeEffect>
#include <QButtonGroup>
#include <QSlider>
#include <QWheelEvent>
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
constexpr int sidebarWidth = 155;
constexpr int inspectorWidth = 350;

// Fade a single captured frame over the live destination. Input always
// reaches the new controls, including during an interrupted transition.
class FrameFade final : public QLabel {
    QVariantAnimation fade;
public:
    explicit FrameFade(QWidget* surface) : QLabel(surface){
        hide();
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setScaledContents(true);
        auto* opacity=new QGraphicsOpacityEffect(this);
        setGraphicsEffect(opacity);
        fade.setStartValue(1.);
        fade.setEndValue(0.);
        fade.setDuration(180);
        fade.setEasingCurve(QEasingCurve::InOutSine);
        connect(&fade,&QVariantAnimation::valueChanged,this,[opacity](const QVariant& v){opacity->setOpacity(v.toDouble());});
        connect(&fade,&QVariantAnimation::finished,this,[this]{hide();clear();});
        surface->installEventFilter(this);
    }
    void capture(){
        QWidget* surface=parentWidget();
        if(!surface->isVisible())return;
        const QPixmap frame=surface->grab();
        fade.stop();
        setPixmap(frame);
        setGeometry(surface->rect());
        static_cast<QGraphicsOpacityEffect*>(graphicsEffect())->setOpacity(1.0);
        raise();show();fade.start();
    }
protected:
    bool eventFilter(QObject* obj,QEvent* event) override {
        if(event->type()==QEvent::Resize)setGeometry(parentWidget()->rect());
        return QLabel::eventFilter(obj,event);
    }
};

class ConfigSlider final : public QSlider {
public:
    using QSlider::QSlider;
protected:
    void wheelEvent(QWheelEvent* event) override {event->ignore();}
};

class DeviceViews final : public QStackedWidget {
    FrameFade overlay{this};
public:
    void switchView(int index,bool dissolve){
        if(index==currentIndex())return;
        if(dissolve)overlay.capture();
        else overlay.hide();
        setCurrentIndex(index);
        overlay.raise();
    }
};

// Reveal a fixed-width page without reflowing its form during the slide.
class SlidingColumn : public QWidget {
public:
    SlidingColumn(QWidget* content, Qt::Edge edge) : m_content(content), m_edge(edge) {
        content->setParent(this);
    }
protected:
    void resizeEvent(QResizeEvent*) override {
        const int x = m_edge == Qt::LeftEdge ? width() - m_content->width() : 0;
        m_content->setGeometry(x, 0, m_content->width(), height());
    }
private:
    QWidget* m_content;
    Qt::Edge m_edge;
};

const QStringList& actionNames() {
    static const QStringList names={"无动作","鼠标左键","鼠标右键","鼠标中键","Esc","退格","撤销","自定义快捷键"};
    return names;
}
oc::KeyStroke shortcutStroke(const QKeySequence& sequence){
    if(sequence.isEmpty())return {};
    const auto chord=sequence[0];
    const int key=chord.key();
    int usage=0;
    if(key>=Qt::Key_A && key<=Qt::Key_Z)usage=4+key-Qt::Key_A;
    else if(key>=Qt::Key_1 && key<=Qt::Key_9)usage=0x1e+key-Qt::Key_1;
    else if(key==Qt::Key_0)usage=0x27;
    else if(key>=Qt::Key_F1 && key<=Qt::Key_F12)usage=0x3a+key-Qt::Key_F1;
    else {
        static const QMap<int,int> keys={{Qt::Key_Escape,0x29},{Qt::Key_Return,0x28},{Qt::Key_Enter,0x28},
            {Qt::Key_Tab,0x2b},{Qt::Key_Space,0x2c},{Qt::Key_Backspace,0x2a},{Qt::Key_Insert,0x49},
            {Qt::Key_Home,0x4a},{Qt::Key_PageUp,0x4b},{Qt::Key_Delete,0x4c},{Qt::Key_End,0x4d},
            {Qt::Key_PageDown,0x4e},{Qt::Key_Right,0x4f},{Qt::Key_Left,0x50},{Qt::Key_Down,0x51},{Qt::Key_Up,0x52}};
        usage=keys.value(key);
    }
    const auto mods=chord.keyboardModifiers();
    const int mask=(mods.testFlag(Qt::ControlModifier)?oc::ModCtrl:0) |
        (mods.testFlag(Qt::AltModifier)?oc::ModAlt:0) |
        (mods.testFlag(Qt::ShiftModifier)?oc::ModShift:0) |
        (mods.testFlag(Qt::MetaModifier)?oc::ModWin:0);
    return {quint16(usage),false,quint8(mask)};
}
QString buttonPath(int profile,int key){
    return profile ? QString("profiles/%1/buttons/%2").arg(profile).arg(key) : QString("buttons/%1").arg(key);
}
oc::Action buttonAction(int id,const QKeySequence& shortcut) {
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
    if(id==7){a.type=oc::ActionType::Key;a.key=shortcutStroke(shortcut);}
    return a;
}
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle("Orbi Studio");
    resize(1200,728);
    setMinimumSize(900,560);
    auto* root=new QWidget;
    root->setObjectName("Root");
    auto* grid=new QGridLayout(root);
    grid->setContentsMargins(0,0,0,0);
    grid->setSpacing(0);
    m_header=buildTopBar();
    grid->addWidget(m_header,0,0,1,3);
    m_sidebar=new SlidingColumn(buildSidebar(),Qt::LeftEdge);
    grid->addWidget(m_sidebar,1,0);
    m_workspace=new QStackedWidget;
    m_workspace->addWidget(buildContent());
    grid->addWidget(m_workspace,1,1);
    grid->addWidget(m_panel,1,2,2,1);
    m_inspectorSlide=new QVariantAnimation(this);
    m_inspectorSlide->setStartValue(0.);
    m_inspectorSlide->setEndValue(1.);
    m_inspectorSlide->setDuration(260);
    m_inspectorSlide->setEasingCurve(QEasingCurve::InOutCubic);
    auto layoutColumns=[this](double t){
        const int left=qRound(sidebarWidth*(1-t));
        const int right=qRound(inspectorWidth*t);
        m_sidebar->setFixedWidth(left);
        m_sidebar->setVisible(left>0 && (m_page<=5));
        m_panel->setFixedWidth(right);
        m_panel->setVisible(right>0);
    };
    connect(m_inspectorSlide,&QVariantAnimation::valueChanged,this,[layoutColumns](const QVariant& value){
        layoutColumns(value.toDouble());
    });
    layoutColumns(0);
    grid->setColumnStretch(1,1);
    grid->setRowStretch(1,1);
    m_footer=new QWidget;
    auto* foot=new QHBoxLayout(m_footer);
    foot->setContentsMargins(28,10,24,16);
    auto* badge=new QWidget;
    badge->setAttribute(Qt::WA_Hover);
    badge->setObjectName("StatusBadge");
    auto* status=new QHBoxLayout(badge);
    status->setContentsMargins(12,6,12,6);
    status->setSpacing(7);
    m_battText=new QLabel("电量 —");
    m_linkLabel=new QLabel;
    status->addWidget(m_battText);
    m_batteryIcon=new QLabel;
    m_batteryIcon->setPixmap(QIcon(":/art/battery.svg").pixmap(QSize(28,18),devicePixelRatioF()));
    status->addWidget(m_batteryIcon);
    status->addWidget(m_linkLabel);
    foot->addWidget(badge);
    foot->addStretch();
    m_gear=new HoverButton;
    m_gear->setIcon(QIcon(":/art/settings.svg"));
    m_gear->setCursor(Qt::PointingHandCursor);
    m_gear->setIconSize(QSize(25,25));
    m_gear->setFixedSize(40,40);
    // Keep the home-page status row when the gear is hidden or reparented.
    badge->setMinimumHeight(m_gear->height());
    m_gear->setAccessibleName("软件设置");
    m_gear->setToolTip("OrbiStudio 设置");
    m_gear->setObjectName("Gear");
    connect(m_gear,&QPushButton::clicked,this,[this]{m_returnPage=m_page;goTo(6);});
    auto* corner=new QHBoxLayout;
    corner->setContentsMargins(0,0,32,16);
    corner->addWidget(m_gear);
    grid->addLayout(corner,2,2,Qt::AlignRight|Qt::AlignBottom);
    grid->addWidget(m_footer,2,0,1,2);
    m_preferences=buildSettings();
    m_workspace->addWidget(m_preferences);
    setCentralWidget(root);
    m_pageFade=new FrameFade(root);
    applyTheme(QSettings().value("view/dark",false).toBool());
    connect(new QShortcut(QKeySequence(Qt::Key_Escape),this),&QShortcut::activated,this,[this]{if(m_back->isVisible())m_back->click();});

    m_profile=oc::profiles::mouseWheel();
    for(int profile=0;profile<3;++profile){
        auto& settings=m_settings[profile];
        settings.deadzone=m_profile.deadzone;
        settings.smooth=m_profile.smooth;
        settings.curve=m_profile.responseCurve;
        ProfileStore::load(settings,profile);
        for(int key=0;key<2;++key){
            const auto path=buttonPath(profile,key);
            m_shortcuts[profile][key]=QKeySequence::fromString(QSettings().value(path+"/shortcut").toString());
            m_assign[profile][key]=qBound(0,QSettings().value(path,key+1).toInt(),7);
        }
    }
    activateProfile(0);
    goTo(0);
    qApp->installEventFilter(this);
    auto updateBattery=[this]{
        if(!m_hasFrame)return;
        readDeviceBattery(this,[this](int percent,bool charging){
            if(!m_hasFrame)return;
            m_battText->setText(percent<0 ? "电量 —" : QString("%1%").arg(percent));
            m_batteryIcon->setPixmap(QIcon(charging?":/art/charging.svg":":/art/battery.svg").pixmap(QSize(28,18),devicePixelRatioF()));
            m_battText->parentWidget()->setToolTip(QString("电量 %1%2\n%3").arg(percent<0?"未知":QString("%1%").arg(percent),charging?" · 充电中":"",m_linkLabel->text()));
            m_battText->setStyleSheet(QString("font-weight:600;color:%1").arg(charging?"#298351":percent<0?"#84898a":percent<=10?"#ce4846":percent<=25?"#b86c20":"#298351"));
        });
    };
    auto* batteryTimer=new QTimer(this);
    connect(batteryTimer,&QTimer::timeout,this,updateBattery);
    batteryTimer->start(60000);
    QTimer::singleShot(3500,this,updateBattery);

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
                m_snapshot={};
                loadDeviceSnapshot(m_manageConfig,m_snapshot);
                loadDeviceSnapshot(m_light,m_snapshot);
                m_flashUntil=0;
                m_previousKeys=0;
                if(m_gl) m_gl->setLedColors({});
                m_dev.close();
                m_hasFrame = false;
                m_battText->setText("电量 —");
                m_axis.reset();
                m_live->setValue(0);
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
    readLightingConfig(this,[this,generation](const DeviceSnapshot& snapshot){
        if(generation!=m_lightGeneration)return;
        if(snapshot.config.isEmpty()){
            QTimer::singleShot(5000,this,[this,generation]{syncLighting(generation);});
        } else {
            m_snapshot=snapshot;
            loadDeviceSnapshot(m_manageConfig,snapshot);
            loadDeviceSnapshot(m_light,snapshot);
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
    // The picker supplies display RGB. Gamma and white balance calibrate the
    // physical LEDs, while the monitor preview only needs a brightness scale.
    const double brightness=std::pow(std::min(1.,cfg[18]/100.),1./2.2);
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
            const double signal=base[ch]*level*(1-flash)+overlay[ch]*flash;
            leds[i][ch]=quint8(std::lround(255*brightness*std::clamp(signal,0.,1.)));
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
            if(m_snapshot.config.size()==120){
                const auto* cfg=reinterpret_cast<const quint8*>(m_snapshot.config.constData()+10);
                const int duration=qFromLittleEndian<quint16>(cfg+36);
                const int pressed=f.buttons & ~m_previousKeys;
                const int sides=((pressed&7)?1:0) | ((pressed&56)?2:0);
                if(cfg[33] && (sides&cfg[34]))m_flashUntil=nowMs+duration;
                m_previousKeys=f.buttons;
                const float flash=duration && cfg[33] ? std::clamp(float(m_flashUntil-nowMs)/duration,0.f,1.f):0.f;
                m_gl->setLedColors(lightingPreview(m_snapshot.config,f,nowMs,flash));
            }
            m_gl->setJoystickPose(f);
        }

        if(m_page==1 && m_editAxis>=0)
            m_live->setValue(qRound(100.f*f.axis[m_editAxis]/oc::OrbiFrame::kLogicalMax));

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
        const int active=app.exeName=="sldworks.exe" ? 1 : app.exeName=="blender.exe" ? 2 : 0;
        if(active!=m_activeProfile)activateProfile(active);

    }

    // 采样率统计（每秒一次）
    if (nowMs - qint64(m_lastRateTick) >= 1000) {
        const uint64_t c    = m_dev.frameCount();
        const auto rate=qRound64(1000.0*(c-m_lastFrameCount)/double(nowMs-m_lastRateTick));
        m_lastFrameCount = c;
        m_lastRateTick   = uint64_t(nowMs);
        m_lastRateHz     = uint32_t(rate);
        if(m_rateValue)m_rateValue->setText(m_connected?QString("%1 Hz").arg(rate):"—");
    }
}

void MainWindow::setLinkStatus(bool connected, const QString& text)
{
    if(m_connected!=connected){
        m_connected=connected;
        m_photo->setConnected(connected);
        m_gl->setEnabled(connected);
        m_gl->update();
        if(m_manageConfig){
            m_manageConfig->setEnabled(connected);
            m_manageConfig->graphicsEffect()->setEnabled(!connected);
        }
        m_gl->setGuides(connected && m_page<=4 && m_page!=1);
        if(!connected && m_page>=1 && m_page<=4)goTo(0);
        if(m_page==0)m_views->setCurrentIndex(m_viewToggle->isChecked()?1:0);
    }
    m_battText->setVisible(connected);
    m_batteryIcon->setVisible(connected);
    m_battText->parentWidget()->setEnabled(connected);
    if (m_linkLabel) {
        m_linkLabel->setText(connected?text:QStringLiteral("正在等待连接"));
        m_linkLabel->parentWidget()->setToolTip(text);
        m_linkLabel->setStyleSheet(
            QStringLiteral("color:%1;font-size:12px;")
                .arg(connected ? QString("#298351") : QString::fromLatin1(kTextDim)));
    }
}

// ------------------------------------------------------------------ 顶栏

bool MainWindow::eventFilter(QObject* watched,QEvent* event){
    if(event->type()==QEvent::Resize || event->type()==QEvent::Show || event->type()==QEvent::StyleChange){
        auto* control=qobject_cast<QWidget*>(watched);
        if(control && (qobject_cast<QPushButton*>(control) || qobject_cast<QComboBox*>(control) ||
            qobject_cast<QAbstractSpinBox*>(control) || control->objectName()=="NameField" ||
            control->objectName()=="ColorPreview" || control->objectName()=="StatusBadge")){
            applyControlOutline(control,qApp->property("controlCorners").toInt(),control->height());
        }
    }
    if(m_page<1 || m_page>4 || (event->type()!=QEvent::MouseButtonPress && event->type()!=QEvent::MouseButtonRelease))
        return false;
    auto* w=qobject_cast<QWidget*>(watched);
    auto* mouse=static_cast<QMouseEvent*>(event);
    if(!w || w->window()!=this || mouse->button()!=Qt::LeftButton)return false;
    const QPoint pos=mouse->position().toPoint();
    auto blank=[&]{
        if(w==m_photo || w==m_keysPhoto)return static_cast<DevicePhoto*>(w)->backgroundAt(pos);
        if(w==m_selector || w==m_modelAxes)return static_cast<AxisSelector*>(w)->backgroundAt(pos);
        if(w==m_gl)return false;
        // Only the uncovered surface of a layout counts as whitespace.
        return !w->childAt(pos) && w->metaObject()==&QWidget::staticMetaObject;
    };
    if(event->type()==QEvent::MouseButtonPress){
        m_blankTarget=blank()?w:nullptr;
        m_blankPress=mouse->globalPosition().toPoint();
        return m_blankTarget!=nullptr;
    }
    if(m_blankTarget!=w)return false;
    m_blankTarget=nullptr;
    if(blank() && (mouse->globalPosition().toPoint()-m_blankPress).manhattanLength()<QApplication::startDragDistance())
        goTo(0);
    return true;
}

QWidget* MainWindow::buildTopBar()
{
    auto* w = new QWidget;
    w->setObjectName(QStringLiteral("TopBar"));
    w->setFixedHeight(94);

    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(32, 10, 30, 4);
    h->setSpacing(10);

    m_back=new HoverButton("←");
    m_back->setObjectName("BackButton");
    m_back->setAccessibleName("返回");
    connect(m_back,&QPushButton::clicked,this,[this]{goTo(m_page==6 ? m_returnPage : 0);});
    h->addWidget(m_back);
    m_name=new QLabel;
    m_name->setObjectName("DeviceName");
    h->addWidget(m_name);
    h->addStretch();
    m_profiles=new QWidget;
    auto* apps=new QHBoxLayout(m_profiles);
    auto* group=new QButtonGroup(this);
    const QStringList names={"通用","SolidWorks","Blender"};
    for(int i=0;i<names.size();++i){
        auto* button=new HoverButton;
        button->setObjectName("ProfileTab");
        button->setCheckable(true);
        button->setAccessibleName(names[i]);
        button->setToolTip(names[i]);
        if(i)button->setIcon(QIcon(":/art/"+names[i].toLower()+".png"));
        else button->setText("通用");
        button->setIconSize(QSize(23,23));
        button->setMinimumSize(44,38);
        apps->addWidget(button);
        group->addButton(button,i);
    }
    group->button(0)->setChecked(true);
    connect(group,&QButtonGroup::idClicked,this,[this](int i){
        if(m_editProfile==i)return;
        if(m_page==0)static_cast<FrameFade*>(m_viewsFade)->capture();
        else static_cast<FrameFade*>(m_detailFade)->capture();
        m_editProfile=i;
        goTo(m_page);
    });
    auto* views=new QVBoxLayout;
    views->setContentsMargins(0,0,0,0);
    views->setSpacing(1);
    apps->setContentsMargins(0,0,0,0);
    views->addWidget(m_profiles);
    m_viewToggle=new HoverButton;
    m_viewToggle->setObjectName("ViewToggle");
    m_viewToggle->setCheckable(true);
    m_viewToggle->setChecked(true);
    m_viewToggle->setFixedSize(36,30);
    auto togglePolicy=m_viewToggle->sizePolicy();
    togglePolicy.setRetainSizeWhenHidden(true);
    m_viewToggle->setSizePolicy(togglePolicy);
    m_viewToggle->setIconSize(QSize(24,24));
    connect(m_viewToggle,&QPushButton::clicked,this,[this]{
        goTo(0);
    });
    views->addWidget(m_viewToggle,0,Qt::AlignRight);
    h->addLayout(views);
    return w;
}

QWidget* MainWindow::buildSettings(){
    auto* page=new QWidget;
    auto* row=new QHBoxLayout(page);
    row->setContentsMargins(48,30,48,40);
    row->addStretch(2);
    auto* content=new QWidget;
    content->setMaximumWidth(520);
    auto* box=new QVBoxLayout(content);
    box->setContentsMargins(0,0,0,0);
    box->setSpacing(16);
    auto heading=[&](const QString& text){
        auto* label=new QLabel(text);
        label->setObjectName("SectionHeading");
        box->addWidget(label);
    };
    heading("外观");
    auto* dark=new QCheckBox("深色模式");
    dark->setChecked(QSettings().value("view/dark",false).toBool());
    box->addWidget(dark);
    auto* corners=new QHBoxLayout;
    box->addWidget(new QLabel("控件边框"));
    auto* shapes=new QButtonGroup(this);
    const int current=qBound(0,QSettings().value("view/corners",2).toInt(),3);
    for(const auto& label:QStringList{"矩形","小圆角","大圆角","全圆角"}){
        const int id=shapes->buttons().size();
        auto* b=new HoverButton(label);
        b->setObjectName("ShapeChoice");
        b->setCheckable(true);
        QPixmap swatch(56,28);swatch.fill(Qt::transparent);
        QPainter pen(&swatch);pen.setRenderHint(QPainter::Antialiasing);
        pen.setPen(QPen(QColor("#68a897"),3));pen.setBrush(Qt::NoBrush);
        const int rounding[]={0,6,9,12};
        pen.drawRoundedRect(QRectF(2,2,52,24),rounding[id],rounding[id]);pen.end();
        b->setIcon(QIcon(swatch));b->setIconSize(QSize(28,14));
        shapes->addButton(b,id);
        b->setChecked(id==current);
        corners->addWidget(b);
    }
    corners->addStretch();
    box->addLayout(corners);
    connect(shapes,&QButtonGroup::idClicked,this,[this,dark](int id){
        QSettings().setValue("view/corners",id);
        applyTheme(dark->isChecked());
    });
    connect(dark,&QCheckBox::toggled,this,[this](bool enabled){
        applyTheme(enabled);
        QSettings().setValue("view/dark",enabled);
    });
    box->addSpacing(18);
    heading("输入");
    auto* units=new QHBoxLayout;
    units->addWidget(new QLabel("角度单位"));
    auto* angleUnit=new ConfigComboBox;
    angleUnit->addItems({"弧度 (rad)","角度 (°)"});
    angleUnit->setCurrentIndex(QSettings().value("view/degrees",false).toBool()?1:0);
    units->addWidget(angleUnit);
    units->addStretch();
    box->addLayout(units);
    connect(angleUnit,&QComboBox::currentIndexChanged,this,[this](int index){
        const bool degrees=index==1;
        QSettings().setValue("view/degrees",degrees);
        setConfigDegrees(m_manageConfig,degrees);
        setConfigDegrees(m_light,degrees);
    });
    box->addStretch();
    row->addWidget(content,5);
    row->addStretch(1);
    return page;
}

QWidget* MainWindow::buildSidebar(){
    auto* w=new QWidget;
    w->setFixedWidth(sidebarWidth);
    auto* box=new QVBoxLayout(w);
    box->setContentsMargins(22,0,0,0);
    box->addStretch();
    for(const QString& title:QStringList{"交互配置","设备管理"}){
        auto* b=new HoverButton(title);
        b->setObjectName("NavBtn");
        b->setCheckable(true);
        box->addWidget(b);
        m_nav.append(b);
        connect(b,&QPushButton::clicked,this,[this,b]{goTo(b==m_nav.first()?0:5);});
    }
    box->addStretch();
    return w;
}

QWidget* MainWindow::buildContent()
{
    auto* page = new QWidget;
    page->setObjectName("Content");
    auto* row = new QHBoxLayout(page);
    row->setContentsMargins(8,16,16,16);
    auto* center = new QVBoxLayout;
    m_views=new DeviceViews;
    m_viewsFade=new FrameFade(page);
    m_photo=new DevicePhoto;
    m_gl=new GlView;
    connect(m_gl,&GlView::backgroundClicked,this,[this]{if(m_page>=1 && m_page<=4)goTo(0);});
    m_keysPhoto=new DevicePhoto(true);
    m_selector=new AxisSelector;
    m_views->addWidget(m_photo);
    m_views->addWidget(m_gl);
    m_views->addWidget(m_keysPhoto);
    m_views->addWidget(m_selector);
    m_keysPhoto->selected=[this](int part){goTo(part+1);};
    m_selector->selected=[this](int i){
        if(m_editAxis!=i)static_cast<FrameFade*>(m_detailFade)->capture();
        m_editAxis=i;
        m_stack->setCurrentIndex(0);
        m_pageTitle->setText(QStringList{"平移 X","平移 Y","平移 Z","旋转 X","旋转 Y","旋转 Z"}[i]);
        refreshFeelControls();
        m_apply->show();
    };
    auto* overlay=new QVBoxLayout(m_gl);
    overlay->setContentsMargins(0,0,0,0);
    m_modelAxes=new AxisSelector(m_gl,true);
    overlay->addWidget(m_modelAxes);
    connect(m_gl,&GlView::orbitFinished,this,[this]{
        m_modelAxes->setVisible(m_page==1 && m_viewToggle->isChecked() && m_gl->axisViewReady());
    });
    m_modelAxes->selected=m_selector->selected;
    center->addWidget(m_views);
    row->addLayout(center,1);

    auto* panel = new QWidget;
    panel->setObjectName("Inspector");
    panel->setFixedWidth(inspectorWidth);
    m_panel = new SlidingColumn(panel,Qt::RightEdge);
    m_detailFade=new FrameFade(panel);
    auto* side = new QVBoxLayout(panel);
    side->setContentsMargins(16,18,16,16);
    auto* heading = new QHBoxLayout;
    m_pageTitle = new QLabel;
    m_pageTitle->setObjectName("InspectorTitle");
    heading->addWidget(m_pageTitle,1);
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
    list->addWidget(new QLabel("单击时执行"));
    m_search=new QLineEdit;
    m_search->setObjectName("ActionSearch");
    m_search->setClearButtonEnabled(true);
    m_search->setPlaceholderText("搜索动作");
    list->addWidget(m_search);
    connect(m_search,&QLineEdit::textChanged,this,[this](const QString& text){
        for(auto* button:m_actions->buttons())button->setVisible(button->text().contains(text,Qt::CaseInsensitive));
    });
    m_actions = new QButtonGroup(this);
    for(int i=0;i<actionNames().size();++i){
        auto* b = new HoverButton(actionNames()[i]);
        b->setCheckable(true);
        b->setObjectName("Action");
        list->addWidget(b);
        m_actions->addButton(b,i);
    }
    m_recorder=new QKeySequenceEdit;
    m_recorder->setMaximumSequenceLength(1);
    m_recorder->setAccessibleName("录入快捷键");
    list->addWidget(m_recorder);
    connect(m_actions,&QButtonGroup::idClicked,this,[this](int id){
        m_recorder->setVisible(id==7);
        if(id==7)m_recorder->setFocus();
    });
    list->addStretch();
    auto* actionScroll=new QScrollArea;
    actionScroll->setFrameShape(QFrame::NoFrame);
    actionScroll->setWidgetResizable(true);
    actionScroll->setWidget(actions);
    m_stack->addWidget(actionScroll);
    auto* prompt=new QWidget;
    auto* hint=new QVBoxLayout(prompt);
    hint->setContentsMargins(0,0,0,0);
    hint->addWidget(new QLabel("选择一个轴以查看设置"));
    hint->addStretch();
    m_stack->addWidget(prompt);
    side->addWidget(m_stack,1);
    m_apply=new HoverButton("应用");
    m_apply->setObjectName("Apply");
    side->addWidget(m_apply);
    connect(m_apply,&QPushButton::clicked,this,[this]{
        if(m_page==1){
            auto settings=m_settings[m_editProfile];
            settings.axisDeadzone[m_editAxis]=m_dzSlider->value()/1000.f;
            settings.scale[m_editAxis]=m_scaleSlider->value()/100.f;
            settings.reversed[m_editAxis]=m_reverseCheck->isChecked();
            if(!ProfileStore::save(settings,m_editProfile)){
                QMessageBox::warning(this,"配置","无法保存轴设置");return;
            }
            m_settings[m_editProfile]=settings;
        } else if(m_page==2 || m_page==3){
            const int key=m_page-2;
            const int action=m_actions->checkedId();
            QSettings store;
            const auto path=buttonPath(m_editProfile,key);
            auto chord=m_recorder->keySequence();
            if(action==7){
                if(!shortcutStroke(chord).scancode){
                    QMessageBox::information(this,"快捷键","请选择字母、数字、F1–F12、方向键或导航键，可搭配修饰键。");
                    return;
                }
                store.setValue(path+"/shortcut",chord.toString());
            }
            store.setValue(path,action);
            store.sync();
            if(store.status()!=QSettings::NoError){QMessageBox::warning(this,"配置","无法保存按键设置");return;}
            m_assign[m_editProfile][key]=action;
            if(action==7)m_shortcuts[m_editProfile][key]=chord;
        }
        if(m_editProfile==m_activeProfile)activateProfile(m_activeProfile);
        refreshLabels();
    });
    m_photo->selected=[this](int part){goTo(part+1);};
    connect(m_gl,&GlView::partClicked,this,[this](int part){goTo(part+1);});
    return page;
}


QWidget* MainWindow::buildFeelPage()
{
    auto* page = new QWidget;
    auto* h    = new QVBoxLayout(page);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(12);

    auto* rv=h;
    rv->addWidget(new QLabel("实时输入"));
    m_live=new QProgressBar;
    m_live->setRange(-100,100);
    m_live->setFormat("%v%");
    m_live->setValue(0);
    rv->addWidget(m_live);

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

        slider = new ConfigSlider(Qt::Horizontal);
        slider->setRange(lo, hi);
        slider->setValue(init);
        slider->setCursor(Qt::PointingHandCursor);

        v->addLayout(head);
        v->addWidget(slider);

        connect(slider, &QSlider::valueChanged, this, [this] { applyFeel(); });
        return box;
    };

    rv->addWidget(makeRow(QStringLiteral("死区"), m_dzSlider, m_dzValue, 0, 400, 20));
    rv->addWidget(makeRow("灵敏度",m_scaleSlider,m_scaleValue,5,300,100));
    m_reverseCheck = new QCheckBox(QStringLiteral("反相（这个轴的方向反过来）"));
    m_reverseCheck->setCursor(Qt::PointingHandCursor);
    connect(m_reverseCheck, &QCheckBox::toggled, this, [this] { applyFeel(); });
    rv->addWidget(m_reverseCheck);

    rv->addStretch(1);

    return page;
}

void MainWindow::applyFeel(){
    m_dzValue->setText(QString::number(m_dzSlider->value()/10.0,'f',1)+"%");
    m_scaleValue->setText(QString::number(m_scaleSlider->value())+"%");
}

void MainWindow::refreshFeelControls(){
    if(m_editAxis<0)return;
    const auto& s=m_settings[m_editProfile];
    QSignalBlocker dz(m_dzSlider), scale(m_scaleSlider), reverse(m_reverseCheck);
    const float zone=s.axisDeadzone[m_editAxis];
    m_dzSlider->setValue(qRound((zone<0?s.deadzone:zone)*1000));
    m_scaleSlider->setValue(qRound(s.scale[m_editAxis]*100));
    m_reverseCheck->setChecked(s.reversed[m_editAxis]);
    applyFeel();
}

void MainWindow::activateProfile(int profile){
    m_activeProfile=profile;
    m_axis.setSettings(m_settings[profile]);
    m_axis.reset();
    m_profile=profile ? oc::profiles::passthrough() : oc::profiles::mouseWheel();
    for(int i=0;i<2;++i)m_profile.buttons[i*3]=buttonAction(m_assign[profile][i],m_shortcuts[profile][i]);
    m_mapping.setProfile(&m_profile);
}

QWidget* MainWindow::buildAxisReset(){
    auto* controls=new QWidget;
    auto* resetRow=new QHBoxLayout(controls);
    resetRow->setContentsMargins(0,0,0,0);

    auto* target=new ConfigComboBox;
    target->addItems({"通用","SolidWorks","Blender"});
    resetRow->addWidget(target);
    auto* reset=new HoverButton("恢复此配置的六轴参数");
    reset->setObjectName("Mode");
    resetRow->addWidget(reset);
    resetRow->addStretch();

    connect(reset,&QPushButton::clicked,this,[this,target]{
        const int i=target->currentIndex();
        if(QMessageBox::question(this,"恢复轴设置","将「"+target->currentText()+"」的六轴灵敏度、死区、方向、响应曲线和平滑参数恢复为默认值？")!=QMessageBox::Yes)return;
        oc::AxisSettings defaults;
        const auto base=oc::profiles::mouseWheel();
        defaults.deadzone=base.deadzone;defaults.curve=base.responseCurve;defaults.smooth=base.smooth;
        if(!ProfileStore::save(defaults,i)){QMessageBox::warning(this,"配置","无法保存轴设置");return;}
        m_settings[i]=defaults;
        if(i==m_activeProfile)activateProfile(i);
    });
    return controls;
}

QWidget* MainWindow::configPage(bool lighting){
    auto* page=createDeviceConfig(this,[this](const DeviceSnapshot& snapshot){
        ++m_lightGeneration;
        m_snapshot=snapshot;
    },lighting,lighting?nullptr:buildAxisReset());
    if(!lighting){
        m_rateValue=page->findChild<QLabel*>("HidReportRate");
        auto* output=page->findChild<QCheckBox*>("HostMapping");
        output->setChecked(m_mapping.enabled());
        connect(output,&QCheckBox::toggled,this,[this](bool on){m_mapping.setEnabled(on);});
        auto* offline=new QGraphicsColorizeEffect(page);
        offline->setColor(QColor(150,150,150));
        offline->setStrength(1.0);
        page->setGraphicsEffect(offline);
        offline->setEnabled(!m_connected);
        page->setEnabled(m_connected);
        m_manageConfig=page;
    }
    loadDeviceSnapshot(page,m_snapshot);
    return page;
}

void MainWindow::goTo(int index){
    if(index<0 || index>6)return;
    const bool editing=index>=1 && index<=4;
    const bool settings=index==6;
    const bool same=m_page==index;
    const int previous=m_page;
    if(!same && (index>=5 || previous>=5))static_cast<FrameFade*>(m_pageFade)->capture();
    else if(!same && editing && previous>=1 && previous<=4)static_cast<FrameFade*>(m_detailFade)->capture();
    m_page=index;
    m_selected=editing ? index-1 : -1;
    m_back->setVisible(editing || settings);
    m_back->setText(settings?"←  设置":"←");
    m_back->setAccessibleName(settings?"设置，返回":"返回");
    m_name->setVisible(!settings);m_name->setText("Orbi SpaceMouse");
    m_profiles->setVisible(index<=3);
    m_viewToggle->setVisible(index==0);
    const bool model=m_viewToggle->isChecked();
    m_viewToggle->setIcon(QIcon(model?":/art/photo.svg":":/art/cube.svg"));
    const QString switchText=model?"切换到渲染图":"切换到 3D 模型";
    m_viewToggle->setToolTip(switchText);
    m_viewToggle->setAccessibleName(switchText);
    m_sidebar->setEnabled(!editing);
    m_panel->setEnabled(editing);
    if(!same && previous<=4 && index<=4 && isVisible()){
        m_inspectorSlide->setDirection(editing?QAbstractAnimation::Forward:QAbstractAnimation::Backward);
        const int end=editing?m_inspectorSlide->duration():0;
        if(m_inspectorSlide->currentTime()!=end && m_inspectorSlide->state()!=QAbstractAnimation::Running)
            m_inspectorSlide->start();
    } else if(!same || !isVisible()){
        m_inspectorSlide->stop();
        m_inspectorSlide->setCurrentTime(editing?m_inspectorSlide->duration():0);
        m_sidebar->setVisible(index==0 || index==5);
    }
    m_footer->setVisible(!settings);
    m_gear->setVisible(!editing && !settings);
    m_nav[0]->setChecked(index==0);
    m_nav[1]->setChecked(index==5);
    if(index==5 && !m_manage){
        m_manage=new QWidget;
        auto* outer=new QHBoxLayout(m_manage);
        outer->setContentsMargins(26,0,32,0);
        outer->addStretch(1);
        auto* sheet=new QWidget;
        sheet->setMaximumWidth(640);
        outer->addWidget(sheet,6);
        outer->addStretch(1);
        auto* column=new QVBoxLayout(sheet);
        column->setContentsMargins(0,0,0,0);
        column->addWidget(configPage(false),1);
        static_cast<QGridLayout*>(centralWidget()->layout())->addWidget(m_manage,0,1,3,1);
    }
    if(index==4 && !m_light){
        m_light=configPage(true);
        m_stack->addWidget(m_light);
    }
    if(m_manage)m_manage->setVisible(index==5);
    m_workspace->setVisible(index!=5);
    if(index==5 || m_managementLayout){
        auto* grid=static_cast<QGridLayout*>(centralWidget()->layout());
        grid->removeWidget(m_header);
        grid->removeWidget(m_footer);
        grid->addWidget(m_header,0,0,1,index==5?1:3);
        grid->addWidget(m_footer,2,0,1,index==5?1:2);
        m_gear->setVisible(!editing && !settings);
    }
    m_managementLayout=index==5;
    if(settings)m_workspace->setCurrentWidget(m_preferences);
    else m_workspace->setCurrentIndex(0);
    int view=model?1:0;
    const bool buttons=index==2 || index==3;
    if(buttons && !model)view=2;
    if(index==1 && !model)view=3;
    m_gl->setButtonView(buttons && model);
    m_gl->setGuides(m_connected && index<=4 && index!=1);
    m_gl->setTopView(index==1 && model);
    m_modelAxes->setVisible(index==1 && model && m_gl->axisViewReady());
    static_cast<DeviceViews*>(m_views)->switchView(view,!model && m_views->currentIndex()!=1 && previous<=4 && index<=4);
    m_apply->setVisible(index==2 || index==3);
    if(index==1){
        if(!same){m_editAxis=-1;m_selector->clearSelection();m_modelAxes->clearSelection();}
        if(m_editAxis>=0)m_selector->selected(m_editAxis);
        else {m_pageTitle->setText("摇杆");m_stack->setCurrentIndex(2);}
    } else if(index==2 || index==3){
        m_pageTitle->setText(index==2?"侧键 A":"侧键 B");
        m_recorder->setKeySequence(m_shortcuts[m_editProfile][index-2]);
        m_recorder->setVisible(m_assign[m_editProfile][index-2]==7);
        m_search->clear();
        m_stack->setCurrentIndex(1);
        m_actions->button(m_assign[m_editProfile][index-2])->setChecked(true);
    } else if(index==4){
        m_pageTitle->setText("设备灯光");
        m_stack->setCurrentWidget(m_light);
    }
    refreshLabels();
    if(m_pageFade && m_pageFade->isVisible())m_pageFade->raise();
}

void MainWindow::applyTheme(bool dark){
    const int corners=QSettings().value("view/corners",2).toInt();
    qApp->setProperty("controlCorners",corners);
    qApp->setStyleSheet(orbi::theme::colors(dark,corners));
    m_photo->setDark(dark);
    m_gl->setDark(dark);
}

void MainWindow::refreshLabels(){
    const QStringList labels={"摇杆","侧键 A · "+actionNames()[m_assign[m_editProfile][0]],
        "侧键 B · "+actionNames()[m_assign[m_editProfile][1]],"设备灯光"};
    m_keysPhoto->setLabels(labels,m_selected);
    m_photo->setLabels(labels,m_selected);
    m_gl->setLabels(labels,m_selected);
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
