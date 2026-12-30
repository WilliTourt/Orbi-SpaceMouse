#include "HoverButton.h"
#include "MainWindow.h"
#include "SoftwareBar.h"
#include "ApplicationIntegrations.h"
#include <QPainterPath>
#include <QStackedLayout>
#include "DeviceConfig.h"
#include "AxisSelector.h"
#include <QGridLayout>
#include <QWindow>
#include <QScreen>
#include <QAbstractSpinBox>
#include <QVariantAnimation>
#include <QProgressBar>
#include <QLineEdit>
#include <QKeyEvent>
#include <QCloseEvent>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QSettings>
#include "ConfigComboBox.h"
#include "ConfigSpinBox.h"
#include "SegmentedChoice.h"
#include "StudioDialog.h"
#include "BatteryIndicator.h"
#include <QShortcut>
#include <QtEndian>
#include <QColor>
#include "GlView.h"
#include "CurveView.h"
#include "ProfileStore.h"
#include "Theme.h"
#include "SectionHeading.h"
#include "UpdateCheck.h"
#include "ColorEditor.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QStyleHints>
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
#include <QPropertyAnimation>
#include <QGraphicsColorizeEffect>
#include <QButtonGroup>
#include <QSlider>
#include <QWheelEvent>
#include "AnimatedCheckBox.h"
#include <QSignalBlocker>
#include <QProcess>
#include <QFile>
#include <QDir>
#include <QCoreApplication>
#include <QTimer>
#include <QDateTime>
#include <QPainter>
#include <QImage>
#include <QPixmap>

#include <cmath>
#include <chrono>
#include <algorithm>
#include <iterator>
#include <QDebug>
#include <algorithm>
#include <cstdio>
#include <string>

#include <windows.h>
#include "output/InputSimulator.h"
#include <dwmapi.h>

using namespace orbi::theme;
namespace oc = orbi::core;

class ShortcutRecorder final : public QLineEdit {
    QKeySequence sequence;
    bool replace=true;
public:
    bool addWin=false;
    ShortcutRecorder(){setReadOnly(true);}
    QKeySequence keySequence() const{return sequence;}
    void setKeySequence(QKeySequence value){
        sequence=value;
        replace=true;
        addWin=false;
        setText(sequence.toString(QKeySequence::NativeText).replace("Meta+","Win+"));
    }
    bool event(QEvent* event) override {
        if(event->type()==QEvent::ShortcutOverride){event->accept();return true;}
        if(event->type()!=QEvent::KeyPress)return QLineEdit::event(event);
        auto* press=static_cast<QKeyEvent*>(event);
        const int key=press->key();
        if(press->isAutoRepeat() || (key>=Qt::Key_Shift && key<=Qt::Key_Alt) ||
           key==Qt::Key_AltGr || key==Qt::Key_Super_L || key==Qt::Key_Super_R)return true;
        const int count=replace?0:sequence.count();
        if(count>=4)return true;
        QKeyCombination keys[4]={QKeyCombination::fromCombined(0),QKeyCombination::fromCombined(0),QKeyCombination::fromCombined(0),QKeyCombination::fromCombined(0)};
        for(int i=0;i<count;++i)keys[i]=sequence[i];
        auto mods=press->modifiers();
        if(addWin)mods|=Qt::MetaModifier;
        keys[count]=QKeyCombination(mods,static_cast<Qt::Key>(key));
        setKeySequence(QKeySequence(keys[0],keys[1],keys[2],keys[3]));
        replace=false;
        return true;
    }
};

namespace {
constexpr int sidebarWidth = 190;
constexpr int inspectorWidth = 451;

QByteArray webSocketFrame(quint8 opcode, const QByteArray& payload)
{
    QByteArray frame;
    frame.reserve(payload.size() + 10);
    frame.append(char(0x80 | opcode));
    if (payload.size() <= 125) {
        frame.append(char(payload.size()));
    } else if (payload.size() <= 0xffff) {
        frame.append(char(126));
        const quint16 length = qToBigEndian(quint16(payload.size()));
        frame.append(reinterpret_cast<const char*>(&length), sizeof(length));
    } else {
        frame.append(char(127));
        const quint64 length = qToBigEndian(quint64(payload.size()));
        frame.append(reinterpret_cast<const char*>(&length), sizeof(length));
    }
    frame += payload;
    return frame;
}

bool processWebSocketControlFrames(QTcpSocket* socket, QByteArray& buffer)
{
    while (buffer.size() >= 2) {
        const auto* bytes = reinterpret_cast<const uchar*>(buffer.constData());
        const quint8 first = bytes[0];
        const quint8 second = bytes[1];
        const quint8 opcode = first & 0x0f;
        const bool masked = (second & 0x80) != 0;
        quint64 payloadLength = second & 0x7f;
        qsizetype headerLength = 2;

        if ((first & 0x70) != 0)
            return false;
        if (payloadLength == 126) {
            if (buffer.size() < 4)
                return true;
            payloadLength = qFromBigEndian<quint16>(bytes + 2);
            headerLength = 4;
        } else if (payloadLength == 127) {
            if (buffer.size() < 10)
                return true;
            payloadLength = qFromBigEndian<quint64>(bytes + 2);
            headerLength = 10;
        }

        if (payloadLength > 1024 * 1024)
            return false;
        const qsizetype maskLength = masked ? 4 : 0;
        const quint64 frameLength = quint64(headerLength + maskLength) + payloadLength;
        if (quint64(buffer.size()) < frameLength)
            return true;

        QByteArray payload = buffer.mid(headerLength + maskLength, qsizetype(payloadLength));
        if (masked) {
            const auto* mask = bytes + headerLength;
            for (qsizetype i = 0; i < payload.size(); ++i)
                payload[i] = char(quint8(payload[i]) ^ mask[i % 4]);
        }
        buffer.remove(0, qsizetype(frameLength));

        if (opcode == 0x9) {
            socket->write(webSocketFrame(0xA, payload));
        } else if (opcode == 0x8) {
            socket->write(webSocketFrame(0x8, payload));
            socket->disconnectFromHost();
            return true;
        } else if (opcode >= 0x8 && payloadLength > 125) {
            return false;
        }
    }
    return true;
}

enum ThemeMode { LightTheme, DarkTheme, SystemTheme };

int savedThemeMode(){
    QSettings settings;
    const int legacy = settings.value("view/dark", false).toBool() ? DarkTheme : LightTheme;
    return qBound(int(LightTheme), settings.value("view/themeMode", legacy).toInt(), int(SystemTheme));
}

bool usesDarkTheme(int mode){
    return mode == DarkTheme ||
           (mode == SystemTheme && qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark);
}

class AccentSwatch final : public QAbstractButton {
public:
    explicit AccentSwatch(QColor color = {}, bool custom = false)
        : m_color(color), m_custom(custom) {
        setCheckable(true);
        setFixedSize(34, 34);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }

    void setColor(QColor color) {
        m_color = color;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF bounds = QRectF(rect()).adjusted(1.75, 1.75, -1.75, -1.75);
        const int corners = qApp->property("controlCorners").toInt();
        const qreal radius = corners == 3 ? bounds.height() / 2
                                          : orbi::theme::controlRadius(corners);
        const QColor ink = m_color.isValid()
            ? (m_color.lightness() > 145 ? QColor("#18201e") : QColor(Qt::white))
            : palette().color(QPalette::WindowText);
        painter.setPen(QPen(QColor("#78827f"), 1));
        painter.setBrush(m_color.isValid() ? QBrush(m_color) : QBrush(Qt::NoBrush));
        painter.drawRoundedRect(bounds, radius, radius);

        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            const QRectF focusBounds = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
            const qreal focusRadius = corners == 3 ? focusBounds.height() / 2 : radius;
            painter.setPen(QPen(palette().color(QPalette::WindowText), 1, Qt::DotLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(focusBounds, focusRadius, focusRadius);
        }

        const QPointF center = bounds.center();
        painter.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (m_custom) {
            painter.drawLine(center - QPointF(4, 0), center + QPointF(4, 0));
            painter.drawLine(center - QPointF(0, 4), center + QPointF(0, 4));
        } else if (isChecked()) {
            const QPointF check[] = {
                center + QPointF(-5, 0), center + QPointF(-1.5, 3.5), center + QPointF(5, -3.5)
            };
            painter.drawPolyline(check, 3);
        }
    }

private:
    QColor m_color;
    bool m_custom;
};

QWidget* makeManagementSheet(QWidget* page){
    auto* outer=new QHBoxLayout(page);
    outer->setContentsMargins(54,0,4,0);
    outer->addStretch(1);
    auto* sheet=new QWidget;
    sheet->setMaximumWidth(640);
    outer->addWidget(sheet,6);
    outer->addStretch(1);
    return sheet;
}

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

class LiveAxisProgress final : public QProgressBar {
public:
    LiveAxisProgress() { setFixedHeight(10); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        const QRectF track(contentsRect());
        const qreal radius = qMin(track.width(), track.height()) / 2;
        const bool dark = qApp->property("darkTheme").toBool();
        painter.setBrush(QColor(dark ? "#45474f" : "#e0e2e6"));
        painter.drawRoundedRect(track, radius, radius);

        const int range = maximum() - minimum();
        if (range <= 0 || value() <= minimum())
            return;
        const qreal fraction = qreal(value() - minimum()) / range;
        QRectF fill = track;
        // Keep a full circular cap for the smallest nonzero fill.
        fill.setWidth(qMax(2 * radius, track.width() * fraction));
        painter.setBrush(palette().color(QPalette::Highlight));
        painter.drawRoundedRect(fill, radius, radius);
    }
};

class ConfigSlider final : public QSlider {
public:
    using QSlider::QSlider;
protected:
    void wheelEvent(QWheelEvent* event) override {event->ignore();}
};

class DisconnectIcon final : public QWidget {
public:
    DisconnectIcon() {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAccessibleName(QStringLiteral("设备未连接"));
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal size = qMin(144.0, qMin(width(), height()) * 0.36);
        painter.translate(QRectF(rect()).center());
        painter.scale(size / 64, size / 64);
        painter.translate(-32, -32);
        const bool dark = qApp->property("darkTheme").toBool();
        painter.setPen(QPen(QColor(dark ? "#ffb3b8" : "#d77d85"), 3.6,
                            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setOpacity(0.65);
        painter.translate(32, 32);
        painter.rotate(-45);

        QPainterPath link;
        link.moveTo(-11, -8);
        link.lineTo(-21, -8);
        link.cubicTo(-32, -8, -32, 8, -21, 8);
        link.lineTo(-11, 8);
        painter.drawPath(link);
        painter.rotate(180);
        painter.drawPath(link);

        painter.drawLine(QPointF(0, -10), QPointF(0, -20));
        painter.drawLine(QPointF(0, 10), QPointF(0, 20));
    }
};

QWidget* withDisconnectIcon(QWidget* content, QWidget*& icon, bool connected)
{
    auto* surface = new QWidget;
    auto* layers = new QStackedLayout(surface);
    layers->setStackingMode(QStackedLayout::StackAll);
    layers->setContentsMargins(0, 0, 0, 0);
    layers->addWidget(content);
    icon = new DisconnectIcon;
    layers->addWidget(icon);
    layers->setCurrentWidget(icon);
    icon->setVisible(!connected);
    return surface;
}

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
class DeviceTitle final : public HoverButton {
public:
    DeviceTitle(){
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        setFocusPolicy(Qt::NoFocus);
    }
    void setBackIcon(const QIcon& icon){
        backIcon = icon;
        if (canGoBack)
            setIcon(backIcon);
    }
    void setBackEnabled(bool enabled){
        setSizePolicy(enabled ? QSizePolicy::Preferred : QSizePolicy::Ignored, QSizePolicy::Preferred);
        canGoBack = enabled;
        setIcon(enabled ? backIcon : QIcon{});
        setAttribute(Qt::WA_TransparentForMouseEvents, !enabled);
        setFocusPolicy(enabled ? Qt::StrongFocus : Qt::NoFocus);
        setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
        fitText();
    }
    void setDeviceName(const QString& name){
        fullName=name;
        fitText();
        updateGeometry();
    }
    QSize sizeHint() const override {
        if (!canGoBack)
            return HoverButton::sizeHint();
        QStyleOptionButton option;
        initStyleOption(&option);
        QFont titleFont = font();
        titleFont.setPointSizeF(maximumPointSize);
        option.fontMetrics = QFontMetrics(titleFont);
        option.text = fullName;
        const int width = option.fontMetrics.horizontalAdvance(fullName) + iconSize().width() + 4;
        const int height = qMax(option.fontMetrics.height(), iconSize().height());
        return style()->sizeFromContents(QStyle::CT_PushButton, &option, QSize(width, height), this);
    }
    QSize minimumSizeHint() const override {
        return QSize(0, sizeHint().height());
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        HoverButton::resizeEvent(event);
        fitText();
    }
    void changeEvent(QEvent* event) override {
        HoverButton::changeEvent(event);
        if(event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange)fitText();
    }
private:
    void fitText(){
        if (m_fitting)
            return;
        m_fitting = true;
        QFont titleFont = font();
        constexpr qreal minimumPointSize = 18;
        constexpr qreal fullSizeWidth = 460;
        const int availableWidth = qMax(1, contentsRect().width() - 20 - (canGoBack ? iconSize().width() + 4 : 0));
        const qreal preferredSize = canGoBack ? maximumPointSize :
            std::clamp(maximumPointSize * availableWidth / fullSizeWidth, minimumPointSize, maximumPointSize);
        titleFont.setPointSizeF(preferredSize);
        while (titleFont.pointSizeF() > minimumPointSize) {
            const QFontMetrics metrics(titleFont);
            if (metrics.horizontalAdvance(fullName) <= availableWidth)
                break;
            titleFont.setPointSizeF(qMax(minimumPointSize, titleFont.pointSizeF() - 1));
        }
        const QString sizeStyle = QStringLiteral("font-size:%1pt;").arg(titleFont.pointSizeF());
        if (styleSheet() != sizeStyle)
            setStyleSheet(sizeStyle);
        const auto fitted = fontMetrics().elidedText(fullName, Qt::ElideRight, availableWidth);
        setText(fitted);
        setToolTip(fitted != fullName ? fullName : QString{});
        m_fitting = false;
    }
    static constexpr qreal maximumPointSize = 36;
    QIcon backIcon;
    bool canGoBack = false;
    bool m_fitting = false;
    QString fullName;
};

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
const QStringList& profileNames() {
    static const QStringList names={"通用","SolidWorks","Blender","KiCad","Bambu Studio","LCEDA Pro",
                                    "Photoshop","Premiere Pro","Fusion","CATIA","Siemens NX"};
    return names;
}
oc::KeyStroke shortcutStroke(QKeyCombination chord){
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
    if(id==7){
        for(int i=0;i<shortcut.count();++i){
            const auto stroke=shortcutStroke(shortcut[i]);
            if(!stroke.scancode)return {};
            a.macro.push_back(stroke);
        }
        if(a.macro.size()==1){a.type=oc::ActionType::Key;a.key=a.macro.front();}
        else if(!a.macro.empty())a.type=oc::ActionType::Macro;
    }
    return a;
}
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle("Orbi Studio");
    setWindowFlag(Qt::FramelessWindowHint);
    const DWM_WINDOW_CORNER_PREFERENCE corners=DWMWCP_ROUND;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()),DWMWA_WINDOW_CORNER_PREFERENCE,
                          &corners,sizeof(corners));
    auto* titleBar=new QWidget;
    titleBar->setObjectName("WindowDragArea");
    titleBar->setFixedHeight(36);
    auto* controls=new QHBoxLayout(titleBar);
    controls->setSpacing(0);
    controls->setContentsMargins(16,0,0,0);
    auto* wordmark=new QLabel("Orbi Studio");
    wordmark->setObjectName("WindowWordmark");
    wordmark->setAttribute(Qt::WA_TransparentForMouseEvents);
    controls->addWidget(wordmark);
    controls->addStretch();
    for(bool closeButton:{false,true}){
        auto* button=new HoverButton(closeButton?"×":"−");
        button->setObjectName("WindowControl");
        button->setFixedSize(46,36);
        button->setAccessibleName(closeButton?"关闭":"最小化");
        button->setToolTip(button->accessibleName());
        button->setStyleSheet(QString("QPushButton {background:transparent;padding:0;font-size:20px;border:0;border-radius:0;} QPushButton:hover {background:%1;}")
            .arg(closeButton?"#d64b52":"rgba(128,128,128,65)"));
        controls->addWidget(button);
        connect(button,&QPushButton::clicked,this,[this,closeButton]{if(closeButton)close();else showMinimized();});
    }
    setMenuWidget(titleBar);
    const QSize available=screen()->availableGeometry().size();
    const int initialWidth=qMin(qRound(screen()->geometry().width()*0.8515625),
                                qMin(available.width(),int(available.height()*1.7)));
    setMinimumSize(QSize(900,560).boundedTo(available));
    resize(initialWidth,qRound(initialWidth/1.7));
    const QRect display=screen()->geometry();
    const QRect work=screen()->availableGeometry();
    move(qBound(work.left(),display.x()+(display.width()-width())/2,work.right()-width()+1),
         qBound(work.top(),display.y()+(display.height()-height())/2,work.bottom()-height()+1));
    auto* root=new QWidget;
    root->setObjectName("Root");
    auto* grid=new QGridLayout(root);
    grid->setContentsMargins(0,0,0,0);
    grid->setSpacing(0);
    m_header=buildTopBar();
    grid->addWidget(m_header,0,0,1,2);
    m_sidebar=new SlidingColumn(buildSidebar(),Qt::LeftEdge);
    grid->addWidget(m_sidebar,1,0);
    m_workspace=new QStackedWidget;
    m_workspace->addWidget(buildContent());
    grid->addWidget(m_workspace,1,1);
    grid->addWidget(m_panel,0,2,3,1);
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
    foot->setContentsMargins(28,10,24,orbi::theme::footerBottomMargin);
    auto* badge=new QWidget;
    badge->setAttribute(Qt::WA_Hover);
    badge->setObjectName("StatusBadge");
    addControlShadow(badge);
    auto* status=new QHBoxLayout(badge);
    status->setContentsMargins(12,6,12,6);
    status->setSpacing(7);
    m_battText=new QLabel("电量 —");
    m_linkLabel=new QLabel;
    m_battText->setObjectName("BatteryText");
    m_linkLabel->setObjectName("LinkStatus");
    status->addWidget(m_battText);
    m_batteryIcon=new BatteryIndicator;
    status->addWidget(m_batteryIcon);
    status->addWidget(m_linkLabel);
    foot->addWidget(badge, 0, Qt::AlignBottom);
    foot->addStretch();
    m_axisReset = buildAxisReset();
    foot->addWidget(m_axisReset, 0, Qt::AlignBottom);
    m_axisReset->hide();
    auto* gear = new HoverButton;
    gear->setIconCentered(true);
    m_gear = gear;
    m_gear->setIcon(QIcon(":/art/settings.svg"));
    m_gear->setCursor(Qt::PointingHandCursor);
    m_gear->setIconSize(QSize(25,25));
    m_gear->setFixedSize(orbi::theme::footerControlHeight, orbi::theme::footerControlHeight);
    // Keep the home-page status row when the gear is hidden or reparented.
    badge->setFixedHeight(orbi::theme::footerControlHeight);
    m_gear->setAccessibleName("软件设置");
    m_gear->setToolTip("Orbi Studio 设置");
    m_gear->setObjectName("Gear");
    connect(m_gear,&QPushButton::clicked,this,[this]{m_returnPage=m_page;goTo(6);});
    auto* corner=new QHBoxLayout;
    corner->setContentsMargins(0,0,32,orbi::theme::footerBottomMargin);
    corner->addWidget(m_gear);
    grid->addLayout(corner,2,0,1,3,Qt::AlignRight|Qt::AlignBottom);
    grid->addWidget(m_footer,2,0,1,2);
    m_use3D=QSettings().value("view/use3D",true).toBool();
    m_preferences=buildSettings();
    grid->addWidget(m_preferences,0,1,3,1);
    m_preferences->hide();
    setCentralWidget(root);
    m_pageFade=new FrameFade(root);
    applyTheme(usesDarkTheme(savedThemeMode()));
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme scheme){
        if (savedThemeMode() == SystemTheme)
            applyTheme(scheme == Qt::ColorScheme::Dark);
    });
    connect(new QShortcut(QKeySequence(Qt::Key_Escape),this),&QShortcut::activated,this,[this]{if(m_back->isVisible())m_back->click();else if(m_page>=1 && m_page<=4)m_name->click();});

    m_profile=oc::profiles::mouseWheel();
    m_apps.ensureDefaults();
    m_apps.reload();
    for(int profile=0;profile<profileCount;++profile){
        auto& settings=m_settings[profile];
        settings.smooth=m_profile.smooth;
        settings.curve=m_profile.responseCurve;
        ProfileStore::load(settings,profile);
        for(int key=0;key<2;++key){
            const auto path=buttonPath(profile,key);
            m_shortcuts[profile][key]=QKeySequence::fromString(QSettings().value(path+"/shortcut").toString());
            const int defaultAction = profile == bambuProfile ? 0 : key + 1;
            m_assign[profile][key]=qBound(0,QSettings().value(path,defaultAction).toInt(),7);
        }
    }
    m_lcedaAxis.setSettings(m_settings[lcedaProfile]);
    activateProfile(0);
    goTo(0);
    auto* catiaBridgeTimer = new QTimer(this);
    connect(catiaBridgeTimer, &QTimer::timeout, this, &MainWindow::syncCatiaBridge);
    catiaBridgeTimer->start(1500);
    syncCatiaBridge();
    qApp->installEventFilter(this);
    auto* batteryTimer=new QTimer(this);
    connect(batteryTimer,&QTimer::timeout,this,&MainWindow::refreshBattery);
    batteryTimer->start(10000);

    // ---- 设备与刷新 ----
    m_shared.open();          // 给插件读的共享内存
    m_lcedaBridge = new QTcpServer(this);
    connect(m_lcedaBridge, &QTcpServer::newConnection, this, [this] {
        while (auto* socket = m_lcedaBridge->nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                const auto incoming = socket->readAll();
                if (socket->property("orbiUpgraded").toBool()) {
                    auto frames = socket->property("orbiFrames").toByteArray();
                    frames += incoming;
                    if (!processWebSocketControlFrames(socket, frames)) {
                        socket->disconnectFromHost();
                        return;
                    }
                    socket->setProperty("orbiFrames", frames);
                    return;
                }

                auto request = socket->property("orbiHandshake").toByteArray();
                request += incoming;
                if (request.size() > 8192) {
                    socket->disconnectFromHost();
                    return;
                }
                const int headerEnd = request.indexOf("\r\n\r\n");
                if (headerEnd < 0) {
                    socket->setProperty("orbiHandshake", request);
                    return;
                }

                const auto headers = request.left(headerEnd + 2);
                if (headers.startsWith("POST /premiere/view/")) {
                    auto route = headers.split(' ').value(1);
                    int steps = 1;
                    if (route.endsWith("/2") || route.endsWith("/3") || route.endsWith("/4")) {
                        steps = route.back() - '0';
                        route.chop(2);
                    }
                    const bool zoom = route == "/premiere/view/zoom-in" ||
                                      route == "/premiere/view/zoom-out";
                    const bool scroll = route == "/premiere/view/up" ||
                                        route == "/premiere/view/down";
                    const bool horizontal = route == "/premiere/view/left" ||
                                            route == "/premiere/view/right";
                    const auto foreground = m_watcher.query();
                    POINT cursor{};
                    const bool canNavigate = (zoom || scroll || horizontal) && m_connected &&
                        headers.toLower().contains("\r\nx-orbi-navigation: premiere\r\n") &&
                        foreground.valid && foreground.exeName == "adobe premiere pro.exe" &&
                        GetCursorPos(&cursor) &&
                        GetAncestor(WindowFromPoint(cursor), GA_ROOT) == GetForegroundWindow() &&
                        !(GetAsyncKeyState(VK_MENU) & 0x8000) &&
                        !(GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                        !(GetAsyncKeyState(VK_SHIFT) & 0x8000) &&
                        !oc::InputSimulator::isButtonDown(oc::BtnLeft) &&
                        !oc::InputSimulator::isButtonDown(oc::BtnRight) &&
                        !oc::InputSimulator::isButtonDown(oc::BtnMiddle);
                    if (canNavigate) {
                        const int delta = route.endsWith("/up") || route.endsWith("/zoom-in") ||
                                          route.endsWith("/left") ? 120 : -120;
                        const auto modifier = zoom ? oc::ModAlt : oc::ModCtrl;
                        if (horizontal) {
                            oc::InputSimulator::wheel(delta);
                        } else if (oc::InputSimulator::modifierDown(modifier)) {
                            for (int step = 0; step < (zoom ? steps : 1); ++step)
                                oc::InputSimulator::wheel(delta);
                            oc::InputSimulator::modifierUp(modifier);
                        }
                    }
                    socket->write("HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n");
                    socket->disconnectFromHost();
                    return;
                }
                const bool photoshop = headers.startsWith("GET /photoshop ");
                const bool premiere = headers.startsWith("GET /premiere ");
                const bool fusion = headers.startsWith("GET /fusion ");
                if (photoshop || premiere || fusion) {
                    const auto foreground = m_watcher.query();
                    const int profile = photoshop ? photoshopProfile : premiereProfile;
                    const bool fusionActive = foreground.valid &&
                        (foreground.exeName == "fusion360.exe" ||
                         foreground.exeName == "fusion.exe" ||
                         foreground.exeName == "fusionlauncher.exe");
                    const bool active = fusion ? fusionActive
                        : (m_activeProfile == profile && foreground.valid && foreground.exeName ==
                           (photoshop ? "photoshop.exe" : "adobe premiere pro.exe"));
                    QJsonArray axes;
                    for (float axis : m_axisOut)
                        axes.append(m_connected && active ? axis : 0.0f);
                    const auto body = QJsonDocument(QJsonObject{
                        {"connected", m_connected}, {"active", active}, {"axis", axes}
                    }).toJson(QJsonDocument::Compact);
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                                  "Cache-Control: no-store\r\nConnection: close\r\nContent-Length: "
                                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                    return;
                }
                const int keyStart = headers.toLower().indexOf("sec-websocket-key:");
                if (!headers.startsWith("GET /eda ") || keyStart < 0) {
                    socket->disconnectFromHost();
                    return;
                }
                const int start = keyStart + int(sizeof("Sec-WebSocket-Key:")) - 1;
                const int end = headers.indexOf("\r\n", start);
                const auto key = headers.mid(start, end - start).trimmed();
                const auto accept = QCryptographicHash::hash(
                    key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11",
                    QCryptographicHash::Sha1).toBase64();
                QByteArray response = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ";
                response += accept;
                response += "\r\n\r\n";
                socket->write(response);
                socket->setProperty("orbiHandshake", {});
                socket->setProperty("orbiUpgraded", true);
                auto frames = request.mid(headerEnd + 4);
                if (!m_lcedaClients.contains(socket)) {
                    m_lcedaClients.append(socket);
                    socket->write(lcedaStateFrame());
                }
                if (!processWebSocketControlFrames(socket, frames)) {
                    socket->disconnectFromHost();
                    return;
                }
                socket->setProperty("orbiFrames", frames);
            });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                m_lcedaClients.removeAll(socket);
                socket->deleteLater();
            });
        }
    });
    if (QSettings().value("integrations/websocket/enabled",
                          QSettings().value("integrations/lceda/bridgeEnabled", false)).toBool())
        m_lcedaBridge->listen(QHostAddress::LocalHost, 29470);
    auto* lcedaPushTimer = new QTimer(this);
    connect(lcedaPushTimer, &QTimer::timeout, this, [this] {
        if (m_lcedaClients.isEmpty())
            return;
        const auto frame = lcedaStateFrame();
        for (auto* client : std::as_const(m_lcedaClients))
            client->write(frame);
    });
    lcedaPushTimer->start(16);
    auto* discovery = new QTimer(this);
    connect(discovery, &QTimer::timeout, this, [this] {
        if (!m_dev.isOpen()) connectDevice();
    });
    discovery->start(1500);
    connectDevice();

    m_lastRateTick = QDateTime::currentMSecsSinceEpoch();
    m_lastTick     = m_lastRateTick;

    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &MainWindow::onTick);
    // Qt 默认是 CoarseTimer，写 16ms 实际会漂到 20ms 以上而且不均匀，
    // 表现出来就是「不跟手」。精确定时器能把这个抖动压下去。
    timer->setTimerType(Qt::PreciseTimer);
    timer->start(12);   // ~83Hz：够新，也不至于把界面线程压满
}

QByteArray MainWindow::lcedaStateFrame() const
{
    QJsonArray axes;
    for (float value : m_lcedaAxisOut)
        axes.append(m_connected ? value : 0.0f);
    const QJsonObject state{
        {"type", "orbi-state"}, {"connected", m_connected}, {"outputOn", true}, {"axis", axes}
    };
    return webSocketFrame(0x1, QJsonDocument(state).toJson(QJsonDocument::Compact));
}

void MainWindow::setLcedaBridgeEnabled(bool enabled)
{
    QSettings().setValue("integrations/websocket/enabled", enabled);
    m_lastAppCheck = 0;
    if (!m_lcedaBridge)
        return;
    if (enabled) {
        if (!m_lcedaBridge->isListening()
            && !m_lcedaBridge->listen(QHostAddress::LocalHost, 29470))
            qWarning() << "LCEDA WebSocket bridge could not listen:" << m_lcedaBridge->errorString();
        return;
    }
    m_lcedaBridge->close();
    const auto clients = m_lcedaClients;
    for (auto* client : clients)
        client->disconnectFromHost();
}

bool MainWindow::lcedaBridgeEnabled() const
{
    return m_lcedaBridge && m_lcedaBridge->isListening();
}

MainWindow::~MainWindow()
{
    if (m_catiaBridge && m_catiaBridge->state() != QProcess::NotRunning) {
        m_catiaBridge->terminate();
        if (!m_catiaBridge->waitForFinished(1200)) {
            m_catiaBridge->kill();
            m_catiaBridge->waitForFinished(1000);
        }
    }
    m_dev.close();
}

void MainWindow::syncCatiaBridge()
{
    const QString appData = qEnvironmentVariable("APPDATA");
    const QString marker = appData + "/Orbi/integrations-catia.json";
    const QString bridge = QCoreApplication::applicationDirPath() + "/plugins/catia/OrbiRpcBridge.exe";
    const bool wanted = QFileInfo::exists(marker) && QFileInfo::exists(bridge);
    if (!wanted) {
        if (m_catiaBridge && m_catiaBridge->state() != QProcess::NotRunning)
            m_catiaBridge->terminate();
        return;
    }
    if (!m_catiaBridge)
        m_catiaBridge = new QProcess(this);
    if (m_catiaBridge->state() != QProcess::NotRunning)
        return;
    m_catiaBridge->setProgram(bridge);
    m_catiaBridge->setArguments({"--cad-pid", "0", "--gain", "-36"});
    m_catiaBridge->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
    m_catiaBridge->start();
}

void MainWindow::enableTray()
{
    if (m_tray || !QSystemTrayIcon::isSystemTrayAvailable())
        return;

    auto* menu = new QMenu(this);
    auto* open = menu->addAction("打开窗口");
    auto* quit = menu->addAction("退出程序");
    m_tray = new QSystemTrayIcon(windowIcon(), this);
    m_tray->setToolTip(windowTitle());
    m_tray->setContextMenu(menu);

    connect(open, &QAction::triggered, this, &MainWindow::restoreWindow);
    connect(m_tray, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            restoreWindow();
    });
    connect(quit, &QAction::triggered, this, [this] {
        m_tray->hide();
        QCoreApplication::quit();
    });
    m_tray->show();
}

void MainWindow::restoreWindow()
{
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (m_tray && m_tray->isVisible() && QSystemTrayIcon::isSystemTrayAvailable()
        && !qApp->isSavingSession()) {
        event->ignore();
        hide();
        return;
    }
    QMainWindow::closeEvent(event);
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

    m_usbDeviceId = info.isOrbiUsb() ? QStringLiteral("usb:") + QString::fromStdString(info.path) : QString{};
    m_snapshot.id = m_usbDeviceId;
    loadDeviceSnapshot(m_manageConfig, m_snapshot);
    loadDeviceSnapshot(m_light, m_snapshot);
    m_dev.start(
        [this, usb = info.isOrbiUsb()](const oc::OrbiFrame& f) {
            std::lock_guard<std::mutex> lk(m_frameMutex);
            if (usb && f.buttons != m_latest.buttons)
                m_usbButtonChanges.push_back(f.buttons);
            m_latest   = f;
            m_hasFrame = true;
        },
        [this](bool ok, const std::string&) {
            QMetaObject::invokeMethod(this, [this, ok] {
                if (ok) {
                    syncLighting(++m_lightGeneration);
                    setLinkStatus(true, m_usbDeviceId.isEmpty() ? QStringLiteral("已连接") : QStringLiteral("USB 已连接"));
                    refreshBattery();
                    return;
                }
                ++m_lightGeneration;
                m_snapshot={};
                updateDeviceTitle();
                loadDeviceSnapshot(m_manageConfig,m_snapshot);
                loadDeviceSnapshot(m_light,m_snapshot);
                m_flashUntil=0;
                m_previousKeys=0;
                if(m_gl) m_gl->setLedColors({});
                m_dev.close();
                m_latest = {};
                m_usbButtonChanges.clear();
                m_usbDeviceId.clear();
                m_hasFrame = false;
                m_battText->setText("电量 —");
                m_batteryIcon->setCharge(-1, false);
                m_axis.reset();
                m_axisPreview.reset();
                m_lcedaAxis.reset();
                std::fill(std::begin(m_lcedaAxisOut), std::end(m_lcedaAxisOut), 0.0f);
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
    readLightingConfig(this,m_usbDeviceId,[this,generation](const DeviceSnapshot& snapshot){
        if(generation!=m_lightGeneration)return;
        if(snapshot.config.isEmpty()){
            QTimer::singleShot(5000,this,[this,generation]{syncLighting(generation);});
        } else {
            m_snapshot=snapshot;
            if (!m_usbDeviceId.isEmpty()) {
                const auto [percent, charging] = usbBatteryReading(snapshot.status);
                showBatteryReading(percent, charging);
            }
            updateDeviceTitle();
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

// 前台切换和配置匹配写一行到 %TEMP%\OrbiStudio.log。
// GUI 程序没有控制台，出问题时让他把这个文件发过来就行。
static void logAppLine(const QString& text)
{
    static const QString path = QDir::tempPath() + QStringLiteral("/OrbiStudio.log");
    QFile file(path);
    if (!file.open(QIODevice::Append | QIODevice::Text)) {
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
            return;
    }
    if (file.size() > 256 * 1024) {
        file.close();
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
            return;
    }
    const QByteArray stamp =
        QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8();
    file.write(stamp);
    file.write(" ");
    file.write(text.toUtf8());
    file.write("\n");
}

void MainWindow::onTick()
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    double dt = m_lastTick ? double(nowMs - m_lastTick) / 1000.0 : 0.016;
    dt = std::clamp(dt, 0.001, 0.100);
    m_lastTick = nowMs;

    const auto foreground = reinterpret_cast<quintptr>(GetForegroundWindow());
    if (foreground != m_lastForegroundWindow || nowMs - m_lastAppCheck >= 500) {
        m_lastForegroundWindow = foreground;
        m_lastAppCheck = nowMs;
        const auto app = m_watcher.query();
        const bool bambuInForeground = app.valid && app.exeName == "bambu-studio.exe";
        if (m_bambuInForeground && !bambuInForeground)
            m_mapping.releaseAll();
        m_bambuInForeground = bambuInForeground;
        if (app.valid && app.exeName != "orbistudio.exe") {
            const QString exe   = QString::fromStdString(app.exeName);
            const QString title = QString::fromStdString(app.title);
            QString matchExe = exe;
            if (exe == QStringLiteral("msedgewebview2.exe") &&
                (title.contains(QStringLiteral("LCEDA"), Qt::CaseInsensitive) ||
                 title.contains(QStringLiteral("嘉立创EDA"), Qt::CaseInsensitive)))
                matchExe = QStringLiteral("lceda-pro.exe");
            const bool isLceda = matchExe == "lceda-pro.exe" || matchExe == "lceda.exe" ||
                                 matchExe == "easyeda.exe";
            m_lceda2DInForeground = isLceda &&
                (title.contains(QStringLiteral("PCB"), Qt::CaseInsensitive) ||
                 title.contains(QStringLiteral("原理图"), Qt::CaseInsensitive) ||
                 title.contains(QStringLiteral("Schematic"), Qt::CaseInsensitive) ||
                 title.contains(QStringLiteral("2D"), Qt::CaseInsensitive));
            const bool isPhotoshop = exe == "photoshop.exe";
            const bool isPremiere = exe == "adobe premiere pro.exe";
            const bool isFusion = exe == "fusionlauncher.exe" || exe == "fusion.exe";
            const bool isFusion360 = exe == "fusion360.exe";
            const bool isCatia = exe == "cnext.exe";
            const bool isNx = exe == "ugraf.exe";
            // The extension drives the view while the bridge is listening.
            const AppProfile* matched = isFusion || isFusion360 || isCatia || isNx ||
                ((isLceda || isPhotoshop || isPremiere) && lcedaBridgeEnabled())
                ? nullptr : m_apps.match(matchExe, title);

            const QString key = exe + QLatin1Char('|') + title;
            if (key != m_lastForeground) {
                m_lastForeground = key;
                logAppLine(QStringLiteral("foreground %1 | %2 | %3")
                               .arg(exe, title,
                                    matched ? matched->id : QStringLiteral("内置")));
            }

            const int active = exe == QStringLiteral("sldworks.exe") ? 1
                             : exe == QStringLiteral("blender.exe") ? 2
                             : exe == QStringLiteral("pcbnew.exe") || exe == QStringLiteral("kicad.exe") ||
                               exe == QStringLiteral("eeschema.exe") ? 3
                             : exe == QStringLiteral("bambu-studio.exe") ? bambuProfile
                             : isLceda ? lcedaProfile
                             : isPhotoshop ? photoshopProfile
                             : isPremiere ? premiereProfile
                             : isFusion || isFusion360 ? fusionProfile
                             : isCatia ? catiaProfile
                             : isNx ? nxProfile
                             : 0;
            if (active != m_activeProfile || (!matched && !m_currentApp.isEmpty())) {
                m_currentApp.clear();
                activateProfile(active);
            }
            if (matched) {
                if (m_currentApp != matched->id)
                    applyAppProfile(*matched);
            }
        }
    }

    oc::OrbiFrame f;
    std::vector<uint8_t> usbButtonChanges;
    bool has = false;
    {
        std::lock_guard<std::mutex> lk(m_frameMutex);
        if (m_hasFrame) {
            f   = m_latest;
            usbButtonChanges.swap(m_usbButtonChanges);
            has = true;
        }
    }

    if (has) {
        m_axis.process(f, m_axisOut);
        m_lcedaAxis.process(f, m_lcedaAxisOut);
        if (m_lceda2DInForeground && useRotationAxesFor2D()) {
            m_lcedaAxisOut[oc::OrbiFrame::X] = m_lcedaAxisOut[oc::OrbiFrame::Rx];
            m_lcedaAxisOut[oc::OrbiFrame::Y] = m_lcedaAxisOut[oc::OrbiFrame::Ry];
            m_lcedaAxisOut[oc::OrbiFrame::Rx] = 0.0f;
            m_lcedaAxisOut[oc::OrbiFrame::Ry] = 0.0f;
        }
        if ((m_activeProfile == photoshopProfile || m_activeProfile == premiereProfile)
            && useRotationAxesFor2D()) {
            m_axisOut[oc::OrbiFrame::X] = m_axisOut[oc::OrbiFrame::Rx];
            m_axisOut[oc::OrbiFrame::Y] = m_axisOut[oc::OrbiFrame::Ry];
            m_axisOut[oc::OrbiFrame::Rx] = 0.0f;
            m_axisOut[oc::OrbiFrame::Ry] = 0.0f;
        }

        // 设备停止上报时立刻当回中处理，否则按住的鼠标键和 J/K/L 会卡住
        {
            using namespace std::chrono;
            const uint64_t nowUs =
                uint64_t(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
            if (f.timestampUs && nowUs > f.timestampUs && (nowUs - f.timestampUs) > 250000ull) {
                std::fill(std::begin(m_axisOut), std::end(m_axisOut), 0.0f);
                std::fill(std::begin(m_lcedaAxisOut), std::end(m_lcedaAxisOut), 0.0f);
                m_lcedaAxis.reset();
                m_mapping.releaseAll();
            }
        }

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

        if (m_page == 1 && m_editAxis >= 0) {
            float preview[oc::OrbiFrame::kAxisCount];
            m_axisPreview.process(f, preview);
            m_live->setValue(qRound(100.f * preview[m_editAxis]));
        }

        const bool bambuNavigation = m_activeProfile == bambuProfile &&
            m_currentApp == "bambu-studio";
        if (m_activeProfile != bambuProfile || m_bambuInForeground)
            m_mapping.processAxes(m_axisOut, dt, bambuNavigation);
        if (m_usbDeviceId.isEmpty()) {
            m_mapping.processButtons(f.buttons);
        } else {
            for (uint8_t buttons : usbButtonChanges)
                m_mapping.processButtons(buttons);
        }

        // 同步给插件
        if (m_shared.isOpen()) {
            oc::OrbiSharedState s;
            for (int i = 0; i < oc::OrbiFrame::kAxisCount; ++i)
                s.axis[i] = m_axisOut[i];
            s.buttons = f.buttons;
            for (uint8_t buttons : usbButtonChanges)
                s.buttons |= buttons;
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

void MainWindow::refreshBattery()
{
    if (!m_connected || m_batteryReadPending)
        return;
    m_batteryReadPending = true;
    const int generation = m_lightGeneration;
    readDeviceBattery(this, m_usbDeviceId, [this, generation](int percent, bool charging) {
        m_batteryReadPending = false;
        if (!m_connected)
            return;
        if (generation != m_lightGeneration) {
            refreshBattery();
            return;
        }
        if (percent >= 0 || charging)
            showBatteryReading(percent, charging);
    });
}

void MainWindow::showBatteryReading(int percent, bool charging)
{
    const QString level = percent < 0 ? QStringLiteral("未知") : QString("%1%").arg(percent);
    m_battText->setText(percent < 0 ? QStringLiteral("电量 —") : level);
    m_batteryIcon->setCharge(percent, charging);
    m_battText->parentWidget()->setToolTip(QString("电量 %1%2\n%3")
        .arg(level, charging ? " · 充电中" : "", m_linkLabel->text()));
    const char* warning = charging ? "" : percent < 0 ? "#84898a" :
        percent <= 10 ? "#ce4846" : percent <= 25 ? "#b86c20" : "";
    m_battText->setStyleSheet(*warning ? QString("color:%1;").arg(warning) : QString{});
}

void MainWindow::setLinkStatus(bool connected, const QString& text)
{
    if(!connected)m_mapping.releaseAll();
    if(m_connected!=connected){
        m_connected=connected;
        m_previewDisconnect->setVisible(!connected);
        if (m_configDisconnect)
            m_configDisconnect->setVisible(!connected);
        m_photo->setConnected(connected);
        m_gl->setEnabled(connected);
        m_gl->update();
        if(m_manageConfig){
            m_manageConfig->setEnabled(connected);
            m_manageConfig->graphicsEffect()->setEnabled(!connected);
        }
        m_gl->setGuides(connected && m_page<=4 && m_page!=1);
        if(!connected && m_page>=1 && m_page<=4)goTo(0);
        if(m_page==0)m_views->setCurrentIndex(m_use3D?1:0);
    }
    m_battText->setVisible(connected);
    m_batteryIcon->setVisible(connected);
    m_battText->parentWidget()->setEnabled(connected);
    if (m_linkLabel) {
        m_linkLabel->setText(connected?text:QStringLiteral("正在等待连接"));
        m_linkLabel->parentWidget()->setToolTip(text);

    }
}

// ------------------------------------------------------------------ 顶栏

bool MainWindow::eventFilter(QObject* watched,QEvent* event){
    if(watched==this && (event->type()==QEvent::Show || event->type()==QEvent::Resize ||
       event->type()==QEvent::WindowStateChange || event->type()==QEvent::DevicePixelRatioChange)){
        const HWND handle=reinterpret_cast<HWND>(winId());
        if(isMaximized() || isFullScreen()){
            SetWindowRgn(handle,nullptr,TRUE);
        } else if(!isMinimized()){
            RECT bounds{};
            if(GetWindowRect(handle,&bounds)){
                const int diameter=qRound(24*devicePixelRatioF());
                auto region=CreateRoundRectRgn(0,0,bounds.right-bounds.left+1,bounds.bottom-bounds.top+1,diameter,diameter);
                if(region && !SetWindowRgn(handle,region,TRUE))DeleteObject(region);
            }
        }
    }
    if(event->type()==QEvent::MouseButtonPress || event->type()==QEvent::MouseButtonDblClick){
        auto* mouse=static_cast<QMouseEvent*>(event);
        auto* target=qobject_cast<QWidget*>(watched);
        if(target && target->window()==this && mouse->button()==Qt::LeftButton && windowHandle()){
            const QPoint pos=mapFromGlobal(mouse->globalPosition().toPoint());
            Qt::Edges edges;
            if(pos.x()<5)edges|=Qt::LeftEdge;
            if(pos.x()>=width()-5)edges|=Qt::RightEdge;
            if(pos.y()<5)edges|=Qt::TopEdge;
            if(pos.y()>=height()-5)edges|=Qt::BottomEdge;
            if(edges && !isMaximized() && windowHandle()->startSystemResize(edges))return true;
            if(target==menuWidget()){
                if(event->type()==QEvent::MouseButtonDblClick){if(isMaximized())showNormal();else showMaximized();}
                else windowHandle()->startSystemMove();
                return true;
            }
        }
    }
    if(event->type()==QEvent::Resize || event->type()==QEvent::Show || event->type()==QEvent::StyleChange){
        auto* control=qobject_cast<QWidget*>(watched);
        if(control && control->objectName()!="WindowControl" && (qobject_cast<QPushButton*>(control) || qobject_cast<QComboBox*>(control) ||
            qobject_cast<QAbstractSpinBox*>(control) || control->objectName()=="NameField" ||
            control->objectName()=="ShortcutField" || control->objectName()=="ColorPreview" || control->objectName()=="StatusBadge")){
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

    m_back=new HoverButton("设置");
    m_back->setStyleSheet("font-weight:700;");
    m_back->setIconSize(QSize(18,18));
    m_back->setObjectName("BackButton");
    m_back->setAccessibleName("返回");
    connect(m_back,&QPushButton::clicked,this,[this]{goTo(m_page==6 ? m_returnPage : 0);});
    h->addWidget(m_back,0,Qt::AlignLeft|Qt::AlignVCenter);
    m_name=new DeviceTitle;
    m_name->setIconSize(QSize(18,18));
    connect(m_name,&QPushButton::clicked,this,[this]{if(m_page>=1 && m_page<=4)goTo(0);});
    m_name->setObjectName("DeviceName");
    h->addWidget(m_name,1,Qt::AlignVCenter);
    auto* headerSpace=new QWidget;
    headerSpace->setObjectName("HeaderSpace");
    h->addWidget(headerSpace,1);
    m_profiles=new QWidget;
    auto* apps=new QHBoxLayout(m_profiles);
    apps->setSpacing(4);
    auto* mouseOutput = new QWidget(m_profiles);
    m_mouseOutputControl = mouseOutput;
    mouseOutput->setObjectName("MouseOutputControl");
    auto* mouseOutputLayout = new QHBoxLayout(mouseOutput);
    mouseOutputLayout->setContentsMargins(0,0,0,0);
    mouseOutputLayout->setSpacing(8);
    auto* mouseOutputLabel = new QLabel("模拟鼠标");
    m_mouseOutputLabel = mouseOutputLabel;
    m_hostMapping = new AnimatedCheckBox;
    m_hostMapping->setObjectName("HostMappingToggle");
    m_hostMapping->setAccessibleName("模拟鼠标");
    m_hostMapping->setChecked(m_mapping.enabled());
    const auto outputHint = [this] {
        return QStringLiteral("通用配置下，用摇杆控制鼠标指针。%1/%2 分别控制上下/左右移动。")
            .arg(useRotationAxesFor2D() ? "Rx" : "X", useRotationAxesFor2D() ? "Ry" : "Y");
    };
    mouseOutput->setToolTip(outputHint());
    mouseOutputLabel->setToolTip(outputHint());
    m_hostMapping->setToolTip(outputHint());
    mouseOutputLayout->addWidget(mouseOutputLabel, 0, Qt::AlignVCenter);
    mouseOutputLayout->addWidget(m_hostMapping, 0, Qt::AlignVCenter);
    apps->addWidget(mouseOutput, 0, Qt::AlignVCenter);
    apps->addSpacing(8);
    connect(m_hostMapping, &QCheckBox::toggled, this, [this](bool enabled){
        m_mapping.setEnabled(enabled);
    });
    m_softwareBar = new SoftwareBar(w);
    m_softwareBar->setCurrentProfile(m_editProfile);
    apps->addWidget(m_softwareBar, 0, Qt::AlignVCenter);
    connect(m_softwareBar, &SoftwareBar::profileSelected, this, [this](int i) {
        if (m_editProfile == i)
            return;
        if (m_page == 0)
            static_cast<FrameFade*>(m_viewsFade)->capture();
        else
            static_cast<FrameFade*>(m_detailFade)->capture();
        m_editProfile = i;
        goTo(m_page);
    });
    auto* viewControls=new QWidget;
    auto policy=viewControls->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    viewControls->setSizePolicy(policy);
    auto* views=new QVBoxLayout(viewControls);
    views->setContentsMargins(0,0,0,0);
    views->setSpacing(1);
    apps->setContentsMargins(0,0,0,0);
    views->addWidget(m_profiles);
    h->addWidget(viewControls);
    auto* opacity=new QGraphicsOpacityEffect(viewControls);
    opacity->setOpacity(1.0);
    viewControls->setGraphicsEffect(opacity);
    m_viewControlsFade=new QPropertyAnimation(opacity,"opacity",viewControls);
    m_viewControlsFade->setDuration(180);
    m_viewControlsFade->setEasingCurve(QEasingCurve::InOutSine);
    connect(m_viewControlsFade,&QPropertyAnimation::finished,viewControls,[viewControls,opacity]{
        viewControls->setVisible(opacity->opacity()>0.);
    });
    return w;
}

QWidget* MainWindow::buildSettings(){
    auto* page=new QWidget;
    auto* columns=new QHBoxLayout(page);
    columns->setContentsMargins(54,0,4,0);
    columns->addStretch(1);
    auto* scroll=new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setMaximumWidth(640);
    auto* content=new QWidget;
    scroll->setWidget(content);
    columns->addWidget(scroll,6);
    columns->addStretch(1);
    auto* box=new QVBoxLayout(content);
    box->setContentsMargins(0,20,22,22);
    box->setSpacing(16);
    auto heading=[&](const QString& text){
        box->addWidget(new SectionHeading(text));
    };
    const auto settingLabel = [](const QString& text){
        auto* label = new QLabel(text);
        label->setObjectName("SettingLabel");
        return label;
    };
    const auto addSettingRow = [box, settingLabel](const QString& text, QWidget* control,
                                                   const QString& hint = QString()){
        auto* row = new QHBoxLayout;
        row->setContentsMargins(SectionHeading::ruleLeft,0,SectionHeading::ruleRight,0);
        row->setSpacing(3);
        auto* label = settingLabel(text);
        row->addWidget(label);
        if (!hint.isEmpty()) {
            auto* help = new QLabel;
            help->setPixmap(QIcon(":/art/question.svg").pixmap(14, 14));
            help->setFixedSize(14, 14);
            help->setAlignment(Qt::AlignCenter);
            help->setToolTip(hint);
            row->addWidget(help, 0, Qt::AlignVCenter);
        }
        row->addStretch();
        row->addWidget(control);
        box->addLayout(row);
    };

    heading("关于");
    addSettingRow("软件版本", new QLabel(QCoreApplication::applicationVersion()));
    auto* updateRow = new QHBoxLayout;
    updateRow->setContentsMargins(SectionHeading::ruleLeft, 0, 0, 0);
    auto* checkUpdates = new HoverButton("检查更新");
    checkUpdates->setObjectName("Command");
    updateRow->addWidget(checkUpdates);
    box->addLayout(updateRow);
    connectUpdateCheck(checkUpdates);

    heading("外观");
    auto* modes = new SegmentedChoice({"浅色模式", "深色模式", "跟随操作系统"});
    modes->setCurrentIndex(savedThemeMode());
    addSettingRow("主题模式", modes);
    modes->onSelection(this, [this](int mode){
        QSettings().setValue("view/themeMode", mode);
        applyTheme(usesDarkTheme(mode));
    });

    auto* accentLabel = settingLabel("主题色");
    accentLabel->setIndent(SectionHeading::ruleLeft);
    box->addWidget(accentLabel);
    auto* accentRow = new QHBoxLayout;
    accentRow->setContentsMargins(SectionHeading::ruleLeft,0,SectionHeading::ruleRight,0);
    accentRow->setSpacing(8);
    auto* accentChoice = new QButtonGroup(page);
    const QStringList colors{
        "#126c69", "#387343", "#647025", "#925918", "#a63e46",
        "#964466", "#7554a3", "#465ba0", "#246a9a", "#596575"
    };
    for (int id = 0; id < colors.size(); ++id) {
        auto* button = new AccentSwatch(QColor(colors[id]));
        button->setAccessibleName(tr("主题色 %1").arg(colors[id]));
        button->setToolTip(colors[id].toUpper());
        accentChoice->addButton(button, id);
        accentRow->addWidget(button);
    }
    const int customId = colors.size();
    auto* custom = new AccentSwatch({}, true);
    custom->setAccessibleName("自定义主题色");
    custom->setToolTip("自定义主题色");
    accentChoice->addButton(custom, customId);
    accentRow->addWidget(custom);
    accentRow->addStretch();
    box->addLayout(accentRow);

    const auto updateSwatches = [accentChoice, colors, customId, custom]{
        QSettings settings;
        const int preset = colors.indexOf(settings.value("view/accent", colors.first()).toString());
        accentChoice->button(preset < 0 ? customId : preset)->setChecked(true);
        custom->setColor(QColor(settings.value("view/customAccent").toString()));
        for (auto* button : accentChoice->buttons())
            button->update();
    };
    updateSwatches();
    connect(accentChoice, &QButtonGroup::idClicked, this,
            [this, colors, customId, updateSwatches](int id){
        QSettings settings;
        if (id == customId) {
            const QColor initial(settings.value("view/customAccent",
                                 settings.value("view/accent", colors.first())).toString());
            QDialog dialog(this);
            dialog.setWindowTitle("自定义主题色");
            auto* layout = StudioDialog::layoutFor(dialog);
            layout->addLayout(StudioDialog::heading("自定义主题色", {}, ":/art/dialog-color.svg"));
            auto* editor = new ColorEditor("颜色");
            editor->setDegrees(true);
            editor->setColor(initial);
            layout->addWidget(editor);
            auto* actions = new QDialogButtonBox;
            auto* cancel = actions->addButton("取消", QDialogButtonBox::RejectRole);
            StudioDialog::styleButton(*cancel, false);
            auto* apply = actions->addButton("应用", QDialogButtonBox::AcceptRole);
            StudioDialog::styleButton(*apply, true);
            apply->setDefault(true);
            apply->setFocus();
            layout->addWidget(actions);
            connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            dialog.setMinimumWidth(320);
            if (dialog.exec() != QDialog::Accepted) {
                updateSwatches();
                return;
            }
            const QColor selected = editor->color();
            settings.setValue("view/customAccent", selected.name());
            settings.setValue("view/accent", selected.name());
        } else {
            settings.setValue("view/accent", colors[id]);
        }
        updateSwatches();
        applyTheme(usesDarkTheme(savedThemeMode()));
    });

    auto* shapes = new SegmentedChoice({"矩形", "小圆角", "大圆角", "全圆角"});
    constexpr int previewSize = 16;
    constexpr int previewScale = 3;
    const qreal previewRadii[] = {0, 3, 5, 7};
    for (int id = 0; id < 4; ++id) {
        QPixmap preview(previewSize * previewScale, previewSize * previewScale);
        preview.setDevicePixelRatio(previewScale);
        preview.fill(Qt::transparent);
        QPainter painter(&preview);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#7e8884"), 1.3));
        const qreal radius = previewRadii[id];
        painter.drawRoundedRect(QRectF(1, 1, 14, 14), radius, radius);
        painter.end();
        shapes->setOptionIcon(id, QIcon(preview), QSize(previewSize, previewSize));
    }
    shapes->setCurrentIndex(qBound(0, QSettings().value("view/corners", 2).toInt(), 3));
    addSettingRow("控件边框", shapes);
    shapes->onSelection(this, [this, updateSwatches](int id){
        QSettings().setValue("view/corners", id);
        updateSwatches();
        applyTheme(usesDarkTheme(savedThemeMode()));
    });
    auto* viewMode=new SegmentedChoice({"3D 模型","渲染图"});
    viewMode->setCurrentIndex(m_use3D?0:1);
    addSettingRow("设备预览", viewMode);
    viewMode->onSelection(this, [this](int index){
        m_use3D=index==0;
        QSettings().setValue("view/use3D",m_use3D);
        goTo(m_page);
    });
    box->addSpacing(18);
    heading("偏好");
    auto* angleUnit=new SegmentedChoice({"弧度 (rad)","角度 (°)"});
    angleUnit->setCurrentIndex(QSettings().value("view/degrees",false).toBool()?1:0);
    addSettingRow("角度单位", angleUnit);
    angleUnit->onSelection(this, [this](int index){
        const bool degrees=index==1;
        QSettings().setValue("view/degrees",degrees);
        setConfigDegrees(m_manageConfig,degrees);
        setConfigDegrees(m_light,degrees);
    });
    auto* axes2D = new SegmentedChoice({"XY", "RxRy"});
    axes2D->setCurrentIndex(useRotationAxesFor2D() ? 1 : 0);
    addSettingRow("2D 视图控制轴", axes2D,
                  "选择在 2D 平面视图下和模拟鼠标控制时的二维控制轴。");
    axes2D->onSelection(this, [this](int index) {
        QSettings().setValue("view/useRotationAxesFor2D", index == 1);
        const auto hint = QStringLiteral("通用配置下，用摇杆控制鼠标指针。%1/%2 分别控制上下/左右移动。")
            .arg(useRotationAxesFor2D() ? "Rx" : "X", useRotationAxesFor2D() ? "Ry" : "Y");
        m_mouseOutputControl->setToolTip(hint);
        m_mouseOutputLabel->setToolTip(hint);
        m_hostMapping->setToolTip(hint);
        if (m_activeProfile >= 0)
            activateProfile(m_activeProfile);
    });
    box->addSpacing(18);
    heading("应用集成");
    box->addWidget(buildApplicationIntegrations(page));
    box->addStretch();
    return page;
}

QWidget* MainWindow::buildSidebar(){
    auto* w=new QWidget;
    w->setFixedWidth(sidebarWidth);
    auto* box=new QVBoxLayout(w);
    box->setContentsMargins(18,0,0,0);
    box->setSpacing(12);
    box->addStretch();
    for(const QString& title:QStringList{"交互配置","设备管理"}){
        auto* b=new HoverButton(title);
        b->setObjectName("NavBtn");
        b->setMinimumHeight(54);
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
        setProfileTitle(QStringList{"平移 X","平移 Y","平移 Z","旋转 X","旋转 Y","旋转 Z"}[i]);
        refreshFeelControls();

    };
    auto* overlay=new QVBoxLayout(m_gl);
    overlay->setContentsMargins(0,0,0,0);
    m_modelAxes=new AxisSelector(m_gl,true);
    overlay->addWidget(m_modelAxes);
    connect(m_gl,&GlView::orbitFinished,this,[this]{
        m_modelAxes->setVisible(m_page==1 && m_use3D && m_gl->axisViewReady());
    });
    m_modelAxes->selected=m_selector->selected;
    center->addWidget(withDisconnectIcon(m_views, m_previewDisconnect, m_connected));
    row->addLayout(center,1);

    auto* panel = new QWidget;
    panel->setObjectName("Inspector");
    panel->setFixedWidth(inspectorWidth);
    m_panel = new SlidingColumn(panel,Qt::RightEdge);
    m_detailFade=new FrameFade(panel);
    auto* side = new QVBoxLayout(panel);
    side->setContentsMargins(16,18,16,orbi::theme::footerBottomMargin);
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
    auto* actionTitle = new QLabel("单击时执行");
    actionTitle->setObjectName("ActionTitle");
    list->addWidget(actionTitle);
    list->addSpacing(8);
    m_search=new QLineEdit;
    m_search->setObjectName("ActionSearch");
    m_search->setFixedHeight(orbi::theme::formControlHeight);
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
    m_recorder=new ShortcutRecorder;
    m_recorder->setObjectName("ShortcutField");
    m_recorder->setFixedHeight(42);
    m_recorder->setTextMargins(15,0,15,0);
    m_recorder->setPlaceholderText("按下要录入的快捷键");
    m_recorder->setAccessibleName("录入快捷键");
    auto* editor=new QWidget;
    auto* editorLayout=new QVBoxLayout(editor);
    editorLayout->setContentsMargins(8,12,12,20);
    editorLayout->setSpacing(12);
    editorLayout->addWidget(m_recorder);
    auto* shortcutHint=new QLabel("最多连续录入四组。含 Win 时，先点「加入 Win」，再按其余键。");
    shortcutHint->setWordWrap(true);
    editorLayout->addWidget(shortcutHint);
    auto* tools=new QHBoxLayout;
    auto* retry=new HoverButton("重新录入");
    auto* cancel=new HoverButton("取消修改");
    auto* win=new HoverButton("加入 Win");
    tools->setSpacing(8);
    tools->addWidget(win);
    connect(win,&QPushButton::clicked,this,[this]{
        m_recorder->addWin=true;
        m_recorder->setText(m_recorder->text()+"  Win+…");
        m_recorder->setFocus();
    });
    tools->addWidget(retry);
    tools->addWidget(cancel);
    tools->addStretch();
    editorLayout->addLayout(tools);
    list->addWidget(editor);
    connect(retry,&QPushButton::clicked,this,[this]{m_recorder->setKeySequence({});m_recorder->setFocus();});
    connect(cancel,&QPushButton::clicked,this,[this]{
        if(m_page==2 || m_page==3)goTo(m_page);
    });
    connect(m_actions,&QButtonGroup::idClicked,this,[this](int id){
        m_recorder->parentWidget()->setVisible(id==7);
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
    auto* axisHint=new QLabel("选择一个轴以查看设置");
    axisHint->setAlignment(Qt::AlignCenter);
    hint->addWidget(axisHint);
    m_stack->addWidget(prompt);
    side->addWidget(m_stack,1);
    m_apply=new HoverButton("应用");
    m_apply->setObjectName("Apply");
    m_apply->setFixedHeight(orbi::theme::footerControlHeight);
    side->addWidget(m_apply);
    connect(m_apply,&QPushButton::clicked,this,[this]{
        if(m_page==2 || m_page==3){
            const int key=m_page-2;
            const int action=m_actions->checkedId();
            QSettings store;
            const auto path=buttonPath(m_editProfile,key);
            auto chord=m_recorder->keySequence();
            if(action==7){
                if(buttonAction(7,chord).type==oc::ActionType::None){
                    StudioDialog::information(this,"快捷键","请选择字母、数字、F1–F12、方向键或导航键，可搭配修饰键。");
                    return;
                }
                store.setValue(path+"/shortcut",chord.toString());
            }
            store.setValue(path,action);
            store.sync();
            if(store.status()!=QSettings::NoError){StudioDialog::warning(this,"配置","无法保存按键设置");return;}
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
    h->setContentsMargins(0, 16, 0, 0);
    h->setSpacing(12);

    auto* rv=h;
    rv->addWidget(new QLabel("处理后预览"));
    m_live=new LiveAxisProgress;
    m_live->setRange(-100,100);
    m_live->setTextVisible(false);
    m_live->setValue(0);
    auto* liveRow=new QHBoxLayout;
    liveRow->setSpacing(10);
    liveRow->addWidget(m_live,1);
    auto* liveValue=new QLabel("0%");
    liveValue->setObjectName("AxisValue");
    liveValue->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    liveValue->setMinimumWidth(48);
    liveRow->addWidget(liveValue);
    connect(m_live,&QProgressBar::valueChanged,liveValue,[liveValue](int value){
        liveValue->setText(QString::number(value)+"%");
    });
    rv->addLayout(liveRow);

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
        value->setObjectName("AxisValue");

        head->addWidget(cap);
        head->addStretch(1);
        head->addWidget(value);

        slider = new ConfigSlider(Qt::Horizontal);
        slider->setRange(lo, hi);
        slider->setValue(init);
        slider->setCursor(Qt::PointingHandCursor);

        v->addLayout(head);
        v->addWidget(slider);

        connect(slider,&QSlider::valueChanged,this,[this,slider]{
            applyFeel();
            if(!slider->isSliderDown())saveFeel();
        });
        connect(slider,&QSlider::sliderReleased,this,&MainWindow::saveFeel);
        return box;
    };

    auto addDescription=[rv](const QString& text){
        auto* label=new QLabel(text);
        label->setWordWrap(true);
        rv->addWidget(label);
    };
    rv->addWidget(makeRow(QStringLiteral("死区"), m_dzSlider, m_dzValue, 0, 400,
                         qRound(oc::AxisSettings::defaultDeadzone * 1000)));
    addDescription("以单侧满量程为基准。设为 10% 时，中心两侧各 10% 的输入归零。");
    rv->addWidget(makeRow("灵敏度",m_scaleSlider,m_scaleValue,5,300,100));
    addDescription("处理后信号的倍率。100% 为原倍率，200% 加倍，达到满量程后封顶。");
    m_reverseCheck = new AnimatedCheckBox(QStringLiteral("反相（这个轴的方向反过来）"));
    m_reverseCheck->setCursor(Qt::PointingHandCursor);
    connect(m_reverseCheck,&QCheckBox::toggled,this,&MainWindow::saveFeel);
    rv->addWidget(m_reverseCheck);
    auto* outputRow = new QHBoxLayout;
    m_extendOutput = new AnimatedCheckBox(QStringLiteral("扩展输出"));
    m_outputLimit = new ConfigSpinBox<QSpinBox>;
    m_outputLimit->setObjectName("OutputLimit");
    m_outputLimit->setAccessibleName(QStringLiteral("最大输出"));
    m_outputLimit->setRange(oc::AxisSettings::minOutputPercent, oc::AxisSettings::maxOutputPercent);
    m_outputLimit->setSuffix(QStringLiteral("%"));
    m_outputLimit->setFixedHeight(orbi::theme::formControlHeight);
    m_outputLimit->setKeyboardTracking(false);
    m_outputLimit->setEnabled(false);
    outputRow->addWidget(m_extendOutput);
    outputRow->addStretch();
    outputRow->addWidget(m_outputLimit);
    rv->addLayout(outputRow);
    connect(m_extendOutput, &QCheckBox::toggled, this, &MainWindow::saveFeel);
    connect(m_outputLimit, &QSpinBox::valueChanged, this, &MainWindow::saveFeel);
    rv->addWidget(new QLabel("设置自动保存到当前软件配置。"));

    rv->addStretch(1);

    return page;
}

void MainWindow::applyFeel(){
    m_dzValue->setText(QString::number(m_dzSlider->value()/10.0,'f',1)+"%");
    m_scaleValue->setText(QString::number(m_scaleSlider->value())+"%");

}

void MainWindow::saveFeel(){
    if(m_page!=1 || m_editAxis<0)return;
    auto settings=m_settings[m_editProfile];
    settings.axisDeadzone[m_editAxis]=m_dzSlider->value()/1000.f;
    settings.scale[m_editAxis]=m_scaleSlider->value()/100.f;
    settings.reversed[m_editAxis]=m_reverseCheck->isChecked();
    settings.extendedOutput[m_editAxis] = m_extendOutput->isChecked();
    settings.outputPercent[m_editAxis] = m_outputLimit->value();
    if(!ProfileStore::save(settings,m_editProfile)){
        refreshFeelControls();
        StudioDialog::warning(this,"配置","无法保存轴设置，已恢复上次保存的值。");
        return;
    }
    updateAxisSettings(m_editProfile, settings);
    m_axisPreview.setSettings(settings);
    m_axisPreview.reset();
    m_outputLimit->setEnabled(settings.extendedOutput[m_editAxis]);
    const int limit = settings.extendedOutput[m_editAxis] ? settings.outputPercent[m_editAxis] : 100;
    m_live->setRange(-limit, limit);
}

void MainWindow::updateAxisSettings(int profile, const oc::AxisSettings& settings)
{
    m_settings[profile] = settings;
    if (profile == lcedaProfile) {
        m_lcedaAxis.setSettings(settings);
        m_lcedaAxis.reset();
    }
    if (profile == m_activeProfile)
        activateProfile(profile);
}

void MainWindow::refreshFeelControls(){
    if(m_editAxis<0)return;
    const auto& s=m_settings[m_editProfile];
    m_axisPreview.setSettings(s);
    m_axisPreview.reset();
    QSignalBlocker dz(m_dzSlider), scale(m_scaleSlider), reverse(m_reverseCheck);
    const QSignalBlocker extension(m_extendOutput), outputLimit(m_outputLimit);
    const float zone=s.axisDeadzone[m_editAxis];
    m_dzSlider->setValue(qRound((zone<0?s.deadzone:zone)*1000));
    m_scaleSlider->setValue(qRound(s.scale[m_editAxis]*100));
    m_reverseCheck->setChecked(s.reversed[m_editAxis]);
    m_extendOutput->setChecked(s.extendedOutput[m_editAxis]);
    m_outputLimit->setValue(s.outputPercent[m_editAxis]);
    m_outputLimit->setEnabled(s.extendedOutput[m_editAxis]);
    const int limit = s.extendedOutput[m_editAxis] ? s.outputPercent[m_editAxis] : 100;
    m_live->setRange(-limit, limit);
    applyFeel();
}

void MainWindow::activateProfile(int profile){
    if (profile != m_activeProfile)
        m_mapping.releaseAll();
    m_activeProfile=profile;
    m_axis.setSettings(m_settings[profile]);
    m_axis.reset();
    m_profile=profile ? oc::profiles::passthrough() : oc::profiles::mouseWheel();
    if (profile == 0 && !useRotationAxesFor2D()) {
        m_profile.axis[oc::OrbiFrame::X] = m_profile.axis[oc::OrbiFrame::Rx];
        m_profile.axis[oc::OrbiFrame::X].kind = oc::AxisOutput::MouseY;
        m_profile.axis[oc::OrbiFrame::Y] = m_profile.axis[oc::OrbiFrame::Ry];
        m_profile.axis[oc::OrbiFrame::Y].kind = oc::AxisOutput::MouseX;
        m_profile.axis[oc::OrbiFrame::Rx] = {};
        m_profile.axis[oc::OrbiFrame::Ry] = {};
    }
    for(int i=0;i<2;++i)m_profile.buttons[i*3]=buttonAction(m_assign[profile][i],m_shortcuts[profile][i]);
    m_mapping.setProfile(&m_profile);

    // 回到内置配置时把输出速度也复位，别把上一个应用的速度带过来
    m_mapping.setMouseSpeedPps(1100.0f);
    m_mapping.setWheelStepsPps(7.0f);
    m_mapping.setDragSpeedPps(900.0f);
    m_mapping.setKeyRateHz(6.0f);
    m_mapping.setRecycleRadius(260);
    if (!m_currentApp.isEmpty()) {
        for (const auto& app : m_apps.all()) {
            if (app.id == m_currentApp) {
                applyAppProfile(app);
                break;
            }
        }
    }
}

// 按应用套用：只换轴映射和输出速度，按键仍用界面上绑好的那两个
void MainWindow::applyAppProfile(const AppProfile& app){
    m_mapping.releaseAll();

    for(int index=0;index<oc::OrbiFrame::kAxisCount;++index)
        m_profile.axis[index]=app.profile.axis[index];
    apply2DAxisPreference(app);

    if (m_activeProfile == bambuProfile && app.id == "bambu-studio") {
        for (int index = 0; index < oc::OrbiFrame::kAxisCount; ++index) {
            auto& axis = m_profile.axis[index];
            if (axis.kind == oc::AxisOutput::Drag)
                axis.holdButton = index < oc::OrbiFrame::Rx ? oc::BtnMiddle : oc::BtnLeft;
        }
        for (const int index : {oc::OrbiFrame::Y, oc::OrbiFrame::Z, oc::OrbiFrame::Ry, oc::OrbiFrame::Rz})
            m_profile.axis[index].gain *= -1.0f;
    }

    auto feel = m_settings[m_activeProfile];
    if (app.ownFeel) {
        feel.deadzone = app.feel.deadzone;
        feel.curve = app.feel.curve;
        feel.smooth = app.feel.smooth;
    }
    m_axis.setSettings(feel);
    m_axis.reset();

    m_mapping.setProfile(&m_profile);
    m_mapping.setDragSpeedPps(app.dragSpeedPps);
    m_mapping.setWheelStepsPps(app.wheelStepsPps);
    m_mapping.setKeyRateHz(app.keyRateHz);
    m_mapping.setRecycleRadius(app.recycleRadius);

    m_currentApp=app.id;
    logAppLine(QStringLiteral("profile -> %1").arg(app.id));
    qInfo()<<"app profile ->"<<app.id;
}

bool MainWindow::useRotationAxesFor2D() const
{
    return QSettings().value("view/useRotationAxesFor2D", true).toBool();
}

void MainWindow::apply2DAxisPreference(const AppProfile& app)
{
    const bool is2D = app.id == "kicad-2d" || app.id == "photoshop" || app.id == "premiere";
    if (!is2D)
        return;
    const auto x = m_profile.axis[0];
    const auto y = m_profile.axis[1];
    if (useRotationAxesFor2D()) {
        m_profile.axis[3] = x;
        m_profile.axis[4] = y;
        m_profile.axis[0] = {};
        m_profile.axis[1] = {};
    } else {
        m_profile.axis[0] = m_profile.axis[3];
        m_profile.axis[1] = m_profile.axis[4];
        m_profile.axis[3] = {};
        m_profile.axis[4] = {};
    }
}

QWidget* MainWindow::buildAxisReset(){
    auto* controls = new QWidget;
    auto* resetRow = new QHBoxLayout(controls);
    resetRow->setContentsMargins(0, 0, 0, 0);
    resetRow->setSpacing(12);
    m_axisResetHint = new QLabel;
    m_axisResetHint->setTextFormat(Qt::PlainText);
    auto* reset = new HoverButton("重置六轴");
    reset->setObjectName("ResetAxisPreset");
    reset->setFixedHeight(orbi::theme::footerControlHeight);
    resetRow->addWidget(m_axisResetHint);
    resetRow->addWidget(reset);

    connect(reset, &QPushButton::clicked, this, [this]{
        const int profile = m_editProfile;
        const auto message = QStringLiteral("将「%1」的六轴设置恢复为默认值？")
            .arg(profileNames().at(profile));
        if (StudioDialog::question(this, "重置摇杆预设", message,
                                   QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        oc::AxisSettings defaults;
        const auto base = oc::profiles::mouseWheel();
        defaults.curve = base.responseCurve;
        defaults.smooth = base.smooth;
        if (!ProfileStore::save(defaults, profile)) {
            StudioDialog::warning(this, "配置", "无法保存轴设置");
            return;
        }
        updateAxisSettings(profile, defaults);
        if (m_page == 1 && profile == m_editProfile)
            refreshFeelControls();
    });
    return controls;
}

QWidget* MainWindow::configPage(bool lighting){
    auto* page=createDeviceConfig(this,[this](const DeviceSnapshot& snapshot){
        ++m_lightGeneration;
        m_snapshot=snapshot;
        updateDeviceTitle();
    },lighting);
    if(!lighting){
        m_rateValue=page->findChild<QLabel*>("HidReportRate");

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
    m_back->setVisible(settings);
    m_name->setProperty("deviceBack", editing);
    m_name->style()->unpolish(m_name);
    m_name->style()->polish(m_name);
    static_cast<DeviceTitle*>(m_name)->setBackEnabled(editing);
    m_name->setVisible(!settings);
    auto* headerLayout = static_cast<QHBoxLayout*>(m_header->layout());
    headerLayout->setAlignment(m_name, editing ? Qt::AlignLeft | Qt::AlignVCenter : Qt::AlignVCenter);
    headerLayout->setStretchFactor(m_name, editing ? 0 : 1);
    m_header->findChild<QWidget*>("HeaderSpace")->setVisible(editing || settings);
    updateDeviceTitle();
    auto* viewControls=m_profiles->parentWidget();
    const bool showViewControls=index<=3;
    if(!same || !isVisible()){
        const bool animate=isVisible() && (previous==4 || index==4) && previous<=4 && index<=4;
        auto* opacity=static_cast<QGraphicsOpacityEffect*>(viewControls->graphicsEffect());
        m_viewControlsFade->stop();
        viewControls->setEnabled(showViewControls);
        const double target=showViewControls?1.:0.;
        if(animate && opacity->opacity()!=target){
            viewControls->show();
            m_viewControlsFade->setStartValue(opacity->opacity());
            m_viewControlsFade->setEndValue(target);
            m_viewControlsFade->start();
        } else {
            opacity->setOpacity(target);
            viewControls->setVisible(showViewControls);
        }
    }
    const bool model=m_use3D;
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
    m_axisReset->setVisible(index == 1);
    m_gear->setVisible(!editing && !settings);
    m_nav[0]->setChecked(index==0);
    m_nav[1]->setChecked(index==5);
    if(index==5 && !m_manage){
        m_manage=new QWidget;
        auto* sheet=makeManagementSheet(m_manage);
        auto* column=new QVBoxLayout(sheet);
        column->setContentsMargins(0,0,0,0);
        column->addWidget(withDisconnectIcon(configPage(false), m_configDisconnect, m_connected), 1);
        static_cast<QGridLayout*>(centralWidget()->layout())->addWidget(m_manage,0,1,3,1);
    }
    if(index==4 && !m_light){
        m_light=configPage(true);
        m_stack->addWidget(m_light);
    }
    if(m_manage){
        m_manage->setVisible(index==5);
        if(index==5)m_manage->raise();
    }
    auto* grid=static_cast<QGridLayout*>(centralWidget()->layout());
    grid->setColumnMinimumWidth(0,settings?sidebarWidth:0);
    m_preferences->setVisible(settings);
    if(settings)m_preferences->raise();
    m_workspace->setVisible(index!=5 && !settings);
    if(index==5 || m_managementLayout){
        grid->removeWidget(m_footer);
        grid->addWidget(m_footer,2,0,1,index==5?1:2);
        m_gear->setVisible(!editing && !settings);
    }
    m_managementLayout=index==5;
    int view=model?1:0;
    const bool buttons=index==2 || index==3;
    if(buttons && !model)view=2;
    if(index==1 && !model)view=3;
    m_gl->setButtonView(buttons && model);
    m_gl->setGuides(m_connected && index<=4 && index!=1);
    m_gl->setTopView(index==1 && model);
    m_modelAxes->setVisible(index==1 && model && m_gl->axisViewReady());
    static_cast<DeviceViews*>(m_views)->switchView(view,!model && m_views->currentIndex()!=1 && previous<=4 && index<=4);
    m_apply->setText("应用");
    m_apply->setVisible(index==2 || index==3);
    if(index==1){
        m_axisResetHint->setText(QStringLiteral("当前预设 · %1").arg(profileNames().at(m_editProfile)));
        if(!same){m_editAxis=-1;m_selector->clearSelection();m_modelAxes->clearSelection();}
        if(m_editAxis>=0)m_selector->selected(m_editAxis);
        else {setProfileTitle("摇杆");m_stack->setCurrentIndex(2);}
    } else if(index==2 || index==3){
        setProfileTitle(index==2?"侧键 R":"侧键 L");
        m_recorder->setKeySequence(m_shortcuts[m_editProfile][index-2]);
        m_recorder->parentWidget()->setVisible(m_assign[m_editProfile][index-2]==7);
        m_search->clear();
        m_stack->setCurrentIndex(1);
        m_actions->button(m_assign[m_editProfile][index-2])->setChecked(true);
    } else if(index==4){
        m_pageTitle->setText("设备灯光");
        m_stack->setCurrentWidget(m_light);
    }
    refreshLabels();
    if(!m_gear->isHidden())m_gear->raise();
    if(m_pageFade && m_pageFade->isVisible())m_pageFade->raise();
}

void MainWindow::setProfileTitle(const QString& title)
{
    m_pageTitle->setText(QStringLiteral("<b>%1</b><span style=\"font-weight:400;\"> · %2</span>")
        .arg(title.toHtmlEscaped(), profileNames().at(m_editProfile).toHtmlEscaped()));
}

void MainWindow::applyTheme(bool dark){
    const int corners=QSettings().value("view/corners",2).toInt();
    qApp->setProperty("controlCorners",corners);
    const QColor accent(QSettings().value("view/accent","#126c69").toString());
    qApp->setProperty("darkTheme",dark);
    qApp->setProperty("popupBackground",dark?"#303836":"#f8faf9");
    auto palette=qApp->palette();
    palette.setColor(QPalette::Highlight,dark?accent.lighter(170):accent);
    qApp->setPalette(palette);
    QString css=orbi::theme::colors(dark,corners);
    if(accent.isValid() && accent.name()!="#126c69"){
        const QStringList tones={"#126c69","#176f6b","#16756c","#267f79","#277e77","#82d3c2","#a4e3d2",
            "#e9eeeb","#394140","#e0f1ec","#324943","#60c5ad","#dcefe9","#d5ded9","#647470","#dae4df","#d5e9df","#d5e9e2","#cce6db","#36544c","#436158","#39534e","#344947","#e7f1ed","#76cdbc"};
        for(const auto& tone:tones){
            QColor tint(tone);
            tint.setHsl(accent.hslHue(),qMin(tint.hslSaturation(),accent.hslSaturation()),tint.lightness());
            css.replace(tone,tone=="#126c69"?accent.name():tint.name(),Qt::CaseInsensitive);
        }
    }
    const QString emphasis=palette.color(QPalette::Highlight).name();
    css+=QString("QLabel#AxisValue {color:%1;font-size:12px;font-weight:500;}"
                 "QLabel#BatteryText {color:%1;font-weight:500;}"
                 "QLabel#LinkStatus {color:%1;font-size:12px;}"
                 "QLabel#LinkStatus:disabled {color:%2;}")
             .arg(emphasis,dark?"#b3c1bc":kTextDim);
    QColor glow=palette.color(QPalette::Highlight);
    glow.setAlpha(88);
    QColor wash=glow;
    wash.setAlpha(0);
    QColor cardHover = palette.color(QPalette::Highlight);
    cardHover.setAlpha(dark ? 48 : 30);
    css += QString("QPushButton#Command[integrationAction=true]:hover {background-color:%1;}")
               .arg(cardHover.name(QColor::HexArgb));
    css+=QString("QLabel#WindowWordmark {font-size:13px;font-weight:500;color:%4;}"
                 "QPushButton#NavBtn {text-align:left;background:transparent;border:0;border-left:3px solid transparent;padding:12px 16px;font-size:16px;font-weight:700;}"
                 "QPushButton#NavBtn:hover,QPushButton#NavBtn:checked {color:%1;background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 %2,stop:0.88 %3,stop:1 %3);}"
                 "QPushButton#NavBtn:checked {border-left:3px solid %1;font-weight:700;}")
             .arg(emphasis,glow.name(QColor::HexArgb),wash.name(QColor::HexArgb),dark?"#ffffff":"#000000");
    css += QString("QAbstractSpinBox[outlinedFormControl=\"true\"],"
                   "QComboBox[outlinedFormControl=\"true\"],"
                   "QPushButton#PartLabel,"
                   "QWidget#NameField[outlinedFormControl=\"true\"] {border:1px solid %1;}")
        .arg(orbi::theme::formControlBorder(dark));
    css += QStringLiteral("QToolTip {background:%1;color:%2;border:1px solid %3;border-radius:8px;"
                          "padding:7px 10px;font-family:\"Microsoft YaHei\";font-size:13px;}")
        .arg(dark ? "#29312f" : "#ffffff", dark ? "#f1f5f3" : "#23312d",
             dark ? "#56615f" : "#d5ded9");
    qApp->setStyleSheet(css);
    const auto makeBackIcon = [](const QColor& color) {
        QPixmap pixmap(72, 72);
        pixmap.setDevicePixelRatio(4);
        pixmap.fill(Qt::transparent);
        {
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(color);
            painter.drawPolygon(QPolygonF{{3, 9}, {12, 3}, {12, 15}});
        }
        return QIcon(pixmap);
    };
    const QIcon backIcon = makeBackIcon(QColor(dark ? "#f1f5f3" : "#23312d"));
    const QIcon hoverIcon = makeBackIcon(QColor(emphasis));
    m_back->setIcon(backIcon);
    static_cast<HoverButton*>(m_back)->setHoverIcon(hoverIcon);
    auto* deviceTitle = static_cast<DeviceTitle*>(m_name);
    deviceTitle->setBackIcon(backIcon);
    deviceTitle->setHoverIcon(hoverIcon);
    deviceTitle->setBackEnabled(m_page >= 1 && m_page <= 4);
    m_photo->setDark(dark);
    m_gl->setDark(dark);
}

void MainWindow::updateDeviceTitle(){
    if(!m_name)return;
    const QByteArray name=m_snapshot.config.mid(10+46,16);
    const QString text=QString::fromUtf8(name.constData()).trimmed();
    static_cast<DeviceTitle*>(m_name)->setDeviceName(text.isEmpty()?QStringLiteral("Orbi SpaceMouse"):text);
}

void MainWindow::refreshLabels(){
    const QStringList labels={"摇杆","侧键 R · "+actionNames()[m_assign[m_editProfile][0]],
        "侧键 L · "+actionNames()[m_assign[m_editProfile][1]],"设备灯光"};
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
