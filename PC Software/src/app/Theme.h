#pragma once

#include <QApplication>
#include <QWidget>
#include <QFont>

// 全局配色与样式表。想调整整体观感，只改这个文件。
namespace orbi::theme
{

// ---- 浅色调色板（参考产品渲染图的呈现方式）----
inline constexpr const char* kBg        = "#f6f6f8";  // 窗口底
inline constexpr const char* kPanel     = "#ffffff";  // 侧栏 / 卡片
inline constexpr const char* kPanelAlt  = "#f0f0f4";  // 次级块
inline constexpr const char* kBorder    = "#e6e6ec";
inline constexpr const char* kText      = "#1c1c1e";
inline constexpr const char* kTextDim   = "#8a8a92";
inline constexpr const char* kTextFaint = "#b4b4bd";
inline constexpr const char* kAccent    = "#126c69";  // 主强调
inline constexpr const char* kAccentDim = "#dcefe9";  // 强调色浅底
inline constexpr const char* kOk        = "#2fbf71";
inline constexpr const char* kWarn      = "#f0a020";
inline constexpr const char* kErr       = "#e5484d";

inline constexpr int formControlHeight = 38;
inline constexpr int footerControlHeight = 40;
inline constexpr int footerBottomMargin = 16;

inline const char* formControlBorder(bool dark)
{
    return dark ? "#56615f" : "#d5ded9";
}

inline int controlRadius(int corners)
{
    return corners == 0 ? 0 : corners == 1 ? 8 : corners == 2 ? 12 : 17;
}

inline const char* styleSheet()
{
    return R"QSS(
* { outline: none; }

QWidget {
    background: transparent;
    color: #1c1c1e;
    font-family: "Ubuntu Mono", "Microsoft YaHei";
    font-weight: 500;
    font-size: 14px;
}

QMainWindow, #Root {
    background: #f6f6f8;
}

/* ---------- 顶栏 ---------- */
#TopBar {
    background: #f6f6f8;
    border-bottom: 1px solid #e6e6ec;
}
#DeviceName {
    color: #1c1c1e;
    font-family: "Aroin", "Microsoft YaHei";
    font-weight: 400;
}
#InspectorTitle { font-size:22px;font-weight:500; }
#DeviceSub {
    color: #8a8a92;
    font-size: 12px;
}

/* ---------- 侧栏 ---------- */
#Sidebar {
    background: #ffffff;
    border-right: 1px solid #e6e6ec;
}
#Brand {
    color: #1c1c1e;
    font-size: 15px;
    font-weight: 500;
}
#BrandSub {
    color: #b4b4bd;
    font-size: 11px;
}

QPushButton#NavBtn {
    text-align: left;
    padding: 9px 14px;
    border: none;
    border-radius: 8px;
    background: transparent;
    color: #8a8a92;
    font-size: 15px;
    font-weight: 700;
}
QPushButton#NavBtn:hover {
    background: #f0f0f4;
    color: #1c1c1e;
}
QPushButton#NavBtn:checked {
    background: #dcefe9;
    color: #126c69;
    font-weight: 500;
}

/* ---------- 内容 ---------- */
#Content { background: #f6f6f8; }

#PageTitle {
    color: #1c1c1e;
    font-size: 15px;
    font-weight: 500;
}
#PageSub {
    color: #8a8a92;
    font-size: 12px;
}

/* ---------- 卡片 ---------- */
#Card {
    background: #ffffff;
    border: 1px solid #e6e6ec;
    border-radius: 14px;
}
#CardTitle {
    color: #8a8a92;
    font-size: 12px;
    font-weight: 500;
}
#MetricValue {
    color: #1c1c1e;
    font-size: 22px;
    font-weight: 500;
}
#MetricUnit {
    color: #8a8a92;
    font-size: 12px;
}
#Dim {
    color: #8a8a92;
    font-size: 12px;
}
#Faint {
    color: #b4b4bd;
    font-size: 12px;
}

/* ---------- 状态点 ---------- */
#StatusDot {
    background: #2fbf71;
    border-radius: 4px;
    min-width: 8px; max-width: 8px;
    min-height: 8px; max-height: 8px;
}

/* ---------- 视图容器 ---------- */
#Stage {
    background: #ffffff;
    border: 1px solid #e6e6ec;
    border-radius: 16px;
}

/* ---------- 开关按钮 ---------- */
QPushButton#ToggleBtn {
    border: 1px solid #e6e6ec;
    border-radius: 9px;
    padding: 7px 16px;
    background: #ffffff;
    color: #8a8a92;
    font-size: 12px;
    font-weight: 500;
}
QPushButton#ToggleBtn:hover {
    border-color: #d0d0da;
    color: #1c1c1e;
}
QPushButton#ToggleBtn:checked {
    background: #126c69;
    border-color: #126c69;
    color: #ffffff;
}

/* ---------- 滚动条 ---------- */
QScrollArea { border: none; background: transparent; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar::handle:vertical {
    background: #dcdce4; min-height: 30px;
}
QScrollBar::handle:vertical:hover { background: #c6c6d2; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
#Root,#TopBar,#Sidebar,#Content { background:#fafafa; border:none; }
#Gear {font-family:"Segoe UI Symbol";font-size:27px;border:none;background:transparent;padding:0 6px;}
#StatusBadge {background:white;border:1px solid #dce1df;border-radius:6px;}
#Inspector {background:white; border:0;border-left:1px solid #dae4df;border-radius:0;}
QPushButton#Mode,QPushButton#PartLabel,QPushButton#Action {
 background:white; color:#393446; border:1px solid #e3e0e6; border-radius:7px; padding:8px 12px;
}
QPushButton#Action {text-align:left;padding:12px;}
QPushButton#Mode:hover,QPushButton#Action:hover,QPushButton#PartLabel:hover {background:#e0f1ec;}
QPushButton#Mode:checked,QPushButton#Action:checked,QPushButton#PartLabel:checked,QPushButton#NavBtn:checked {
 background:#126c69; color:white; border-color:#126c69;
}
)QSS";
}

inline QString colors(bool dark,int corners=2)
{
    QString css = QString::fromLatin1(styleSheet());
    if (dark) css += QStringLiteral(R"QSS(
        QWidget { color:#e9e9ef; }
        QMainWindow,#Root,#Sidebar,#Content,#TopBar { background:#26282d; }
        QWidget#WindowDragArea { background:#1e2024; }
        #Card,#Inspector,#StatusBadge { background:#303239; border-color:#45474f; }
        #DeviceName,#InspectorTitle,#PageTitle,#MetricValue { color:#f4f4f7; }
        #CardTitle,#PageSub,#Dim,#Faint,#DeviceSub { color:#c2c3ce; }
        QPushButton#NavBtn { color:#c5c5d1; }
        QPushButton#Mode,QPushButton#PartLabel,QPushButton#Action,QPushButton#ToggleBtn {
            background:#383a43; color:#eeeeF4; border-color:#52545e;
        }
        QPushButton#NavBtn:hover,QPushButton#Mode:hover,QPushButton#Action:hover,
        QPushButton#PartLabel:hover,QPushButton#ToggleBtn:hover {background:#324943;color:white;}
        QPushButton#Mode:checked,QPushButton#Action:checked,QPushButton#PartLabel:checked,
        QPushButton#NavBtn:checked,QPushButton#ToggleBtn:checked {background:#176f6b;color:white;}
        QScrollBar::handle:vertical { background:#595b68; }
        QSlider::groove:horizontal { height:5px;background:#50515b;border-radius:2px; }
        QSlider::handle:horizontal { width:15px;margin:-5px 0;background:#60c5ad;border-radius:7px; }
    )QSS");
    css += QStringLiteral(R"QSS(
        QPushButton {padding:9px 16px;}
        #Gear,#ViewToggle,QPushButton#ProfileTab,QPushButton#Mode,QPushButton#Command {background:transparent;border:none;border-radius:0;padding:5px;}
        QPushButton#Mode,QPushButton#ProfileTab {padding:8px 14px;}
        QPushButton#ProfileTab {border-bottom:2px solid transparent;}
        QPushButton#ProfileTab:checked {border-bottom-color:%1;color:%1;}
        QPushButton#NavBtn {border-radius:2px;padding:12px 18px;}
        QPushButton#PartLabel {font-size:14px;font-weight:500;background:%2;color:%3;border:0;border-radius:2px;padding:10px 16px;}
        QPushButton#PartLabel:checked {background:#126c69;color:white;}
        QPushButton#Action {text-align:left;background:transparent;color:%3;border:none;border-radius:0;padding:12px 16px;}
        QPushButton#Action:checked {background:%4;color:%1;border-left:3px solid %1;}
        QPushButton#Command {text-align:left;color:%1;padding:10px 14px;}
        QPushButton#Command:hover,QPushButton#Action:hover,#ViewToggle:hover,QPushButton#ProfileTab:hover {background:%4;}
        QPushButton#Command[commandHoverBackground="true"]:hover {background:%4;}
        #Apply,#StatusBadge {border-radius:2px;}
        #StatusCaption {font-weight:500;color:%5;padding:0;}
        QCheckBox {spacing:10px;padding:7px 5px;}
        QComboBox,QSpinBox,QDoubleSpinBox {padding:7px 26px 7px 12px;min-height:24px;max-height:24px;}
        
        QLineEdit#ActionSearch {padding:8px 12px;}
        QCheckBox::indicator {width:15px;height:15px;border:1px solid %5;border-radius:1px;background:transparent;}
        QCheckBox::indicator:checked {border:1px solid #126c69;background:#126c69;image:url(:/art/check.svg);}
        QCheckBox::indicator:disabled {border-color:#9ba3a0;}
    )QSS").arg(dark?"#82d3c2":"#126c69",dark?"#373d3d":"#ffffff",dark?"#eeeeef":"#252929",dark?"#344947":"#e7f1ed",dark?"#b3c1bc":"#647470");
    const int radius=controlRadius(corners);
    css += QStringLiteral(R"QSS(
        QScrollBar::handle:vertical { border-radius:%1px; }
        QScrollBar#SoftwareScroll:horizontal {
            height:8px; margin:4px 0 0 0; border:none; border-radius:%2px;
            background:rgba(128,133,140,32);
        }
        QScrollBar#SoftwareScroll::handle:horizontal {
            min-width:24px; border-radius:%2px; background:rgba(128,133,140,126);
        }
        QScrollBar#SoftwareScroll::handle:horizontal:hover { background:palette(highlight); }
        QScrollBar#SoftwareScroll::add-line:horizontal,
        QScrollBar#SoftwareScroll::sub-line:horizontal { width:0; }
    )QSS").arg(corners == 0 ? 0 : 5).arg(corners == 0 ? 0 : 2);
    css+=QStringLiteral(R"QSS(
        QPushButton,QComboBox,QSpinBox,QDoubleSpinBox,QLineEdit,#StatusBadge {background:%2;color:%3;border:none;border-radius:%1px;}
        QSpinBox QLineEdit,QDoubleSpinBox QLineEdit,QKeySequenceEdit QLineEdit {background:transparent;}
        QWidget#NameField {background:%2;border:none;border-radius:%1px;}
        QLineEdit#DeviceNameInput {background:transparent;color:%3;border:none;padding:0;}
        QComboBox {combobox-popup:0;}
        QComboBox::drop-down {subcontrol-origin:border;subcontrol-position:center right;width:28px;border:none;background:transparent;margin-right:4px;}
        QSpinBox::up-button,QDoubleSpinBox::up-button,QSpinBox::down-button,QDoubleSpinBox::down-button {
            subcontrol-origin:border;width:26px;height:14px;margin-right:4px;border:0;background:transparent;
        }
        QSpinBox::up-button,QDoubleSpinBox::up-button {subcontrol-position:top right;margin-top:3px;}
        QSpinBox::down-button,QDoubleSpinBox::down-button {subcontrol-position:bottom right;margin-bottom:3px;}
        QSpinBox::up-arrow,QDoubleSpinBox::up-arrow {image:url(:/art/step-up.svg);width:11px;height:7px;}
        QSpinBox::down-arrow,QDoubleSpinBox::down-arrow,QComboBox::down-arrow {image:url(:/art/step-down.svg);width:11px;height:7px;}
        QDoubleSpinBox#ChannelValue {padding:6px 3px;}
        QDoubleSpinBox#ChannelValue::up-button,QDoubleSpinBox#ChannelValue::down-button {width:0;height:0;margin:0;}

        QComboBox QAbstractItemView,QComboBoxPrivateContainer {background-color:%4;color:%3;border:none;outline:0;selection-background-color:%5;selection-color:%3;}
        QComboBox QAbstractItemView::item {padding:7px 12px;background:%4;color:%3;}
        QComboBox QAbstractItemView::item:selected {background:%5;color:%3;}
        QPushButton#NavBtn,QPushButton#PartLabel,QPushButton#Action,#Apply,QPushButton#Mode,#ViewToggle,#Gear {border:none;border-radius:%1px;}
        QPushButton#PartLabel {background:%2;color:%3;}
        QPushButton#PartLabel:checked {background:#126c69;color:white;}
        QPushButton:focus,QComboBox:focus,QSpinBox:focus,QDoubleSpinBox:focus {background-color:%5;}
    )QSS").arg(radius).arg(dark?"#394140":"#e9eeeb",dark?"#f1f5f3":"#23312d",dark?"#303836":"#f8faf9",dark?"#436158":"#d5e9df");
    css+=QStringLiteral("QPushButton:hover:!checked {background-color:%1;} QPushButton:checked:hover {background-color:%2;}")
        .arg(dark?"#39534e":"#d5e9e2",dark?"#277e77":"#267f79");
    css+=QStringLiteral(R"QSS(
        QDialog,QMessageBox,QMenu {background-color:%1;color:%2;}
        QMessageBox QLabel {background:transparent;color:%2;}
        QMenu {padding:4px;border:1px solid %3;}
        QMenu::item {padding:6px 24px;color:%2;}
        QMenu::item:selected {background:%4;color:%2;}
        QMenu::item:disabled {color:%5;}
    )QSS").arg(dark?"#303536":"#fafbfa",dark?"#f1f5f3":"#23312d",
               dark?"#53605b":"#d5ded9",dark?"#39534e":"#d5e9e2",dark?"#9ba69f":"#75827a");
    css+=QStringLiteral(R"QSS(
        QSlider:horizontal {min-height:24px;}
        QSlider::groove:horizontal {height:4px;background:%1;border-radius:2px;}
        QSlider::sub-page:horizontal {background:%2;border-radius:2px;}
        QSlider::handle:horizontal {width:16px;margin:-6px 0;background:%2;border-radius:8px;}
        QSlider::handle:horizontal:pressed {background:%3;border:2px solid %2;}
    )QSS").arg(dark?"#535c59":"#d5ded9",dark?"#76cdbc":"#16756c",dark?"#daf9ef":"#f4fffc");
    css+=QStringLiteral(R"QSS(
        #BackButton {font-size:22px;font-weight:500;background:transparent;padding:6px 10px;border:none;border-radius:%1px;}
        QPushButton#DeviceName {text-align:left;background:transparent;border:none;padding:6px 10px;border-radius:%1px;}
        QPushButton#BackButton:hover, QPushButton#DeviceName[deviceBack="true"]:hover {
            background:transparent;color:%3;
        }
        QPushButton#BackButton:focus, QPushButton#DeviceName[deviceBack="true"]:focus {
            background:transparent;
        }
        QPushButton#ProfileTab,QPushButton#Command {border:none;border-radius:%1px;}
        QPushButton#ProfileTab:checked {background:%4;color:%3;}
        #ColorPreview {border-radius:%2px;}
        QCheckBox::indicator {border-radius:%5px;}
        QWidget#StatusBadge:hover {background:%4;}
        QPushButton#Gear:hover, QPushButton#Gear:focus {background:%4;}
    )QSS").arg(radius).arg(qMin(radius,13)).arg(dark?"#a4e3d2":"#126c69",dark?"#36544c":"#cce6db").arg(corners==0?0:corners==1?4:corners==2?6:8);
    // Use the actual control geometry while keeping Qt's antialiased edge coverage.
    for(int r=0;r<=64;++r){
        const QString property=QStringLiteral("[orbiRadius=\"%1\"]").arg(r);
        QStringList selectors={"QWidget"+property};
        for(const auto* name:{"NavBtn","PartLabel","StatusBadge","Mode","ProfileTab","Action","Apply","ReadDeviceConfig","ResetAxisPreset","ViewToggle","Gear","BackButton","Command","NameField","ColorPreview","ShortcutField"})
            selectors.append("#"+QString::fromLatin1(name)+property);
        css+=selectors.join(",")+QStringLiteral(" {border-radius:%1px;}").arg(r);
    }
    css += QString(R"QSS(
        QLabel#SectionHeading {font-family:"Microsoft YaHei";font-size:16px;font-weight:700;}
        QLabel#SettingLabel {font-family:"Microsoft YaHei";font-size:14px;font-weight:400;}
        QLabel#InfoHint {font-family:"Segoe UI";font-size:11px;font-weight:800;color:%1;
            background-color:rgba(0,0,0,76);border:2px solid %1;border-radius:9px;
            min-width:16px;max-width:16px;min-height:16px;max-height:16px;
            padding:0;qproperty-alignment:AlignCenter;}
        QRadioButton#SegmentedOption {background:transparent;padding:3px 12px;border:1px solid transparent;border-radius:%1px;}
        QRadioButton#SegmentedOption::indicator {width:0;height:0;border:none;background:transparent;image:none;}
        QRadioButton#SegmentedOption {spacing:0;}
        QRadioButton#SegmentedOption:focus {color:%2;}
    )QSS").arg(radius).arg("#126c69");
    css += QStringLiteral(R"QSS(
        QLabel#DeviceStatusIcon {border-radius:10px;background:#677472;}
        QLabel#DeviceStatusIcon[deviceStatus="unknown"] {background:#7b8583;}
        QLabel#DeviceStatusIcon[deviceStatus="pending"] {background:#4c6782;}
        QLabel#DeviceStatusIcon[deviceStatus="active"] {background:#126c69;}
        QLabel#DeviceStatusIcon[deviceStatus="warning"] {background:#8b561f;}
        QLabel#DeviceStatusIcon[deviceStatus="error"] {background:#a2404c;}
    )QSS");
    css += QStringLiteral(R"QSS(
        QPushButton#Apply, QPushButton#ReadDeviceConfig, QPushButton#ResetAxisPreset {
            padding: 6px 15px;
            border: 1px solid transparent;
        }
        QPushButton#Apply {background: %1; color: %2;}
        QPushButton#Apply:hover {background: %3;}
        QPushButton#Apply:pressed {background: %4;}
        QPushButton#ReadDeviceConfig, QPushButton#ResetAxisPreset {background: transparent; color: %5; border-color: %6;}
        QPushButton#ReadDeviceConfig:hover, QPushButton#ResetAxisPreset:hover {background: %7;}
        QPushButton#ReadDeviceConfig:pressed, QPushButton#ResetAxisPreset:pressed {background: %8;}
        QPushButton#Apply:focus, QPushButton#ReadDeviceConfig:focus, QPushButton#ResetAxisPreset:focus {border-color: %5;}
        QPushButton#Apply:disabled, QPushButton#ReadDeviceConfig:disabled {
            background: %9; color: %10; border-color: transparent;
        }
    )QSS").arg(dark ? "#a4e3d2" : "#126c69", dark ? "#153b35" : "#ffffff",
               dark ? "#b7ecdf" : "#176f6b", dark ? "#82d3c2" : "#105653",
               dark ? "#a4e3d2" : "#126c69", dark ? "#56615f" : "#b6c8c1",
               dark ? "#344947" : "#e7f1ed", dark ? "#436158" : "#d5e9df",
               dark ? "#353b3a" : "#e9eeeb", dark ? "#a3adaa" : "#66736e");
    css += QStringLiteral(R"QSS(
        QLabel#DeviceConfigFeedback {
            background: %1;
            color: %2;
            border-left: 3px solid %3;
            border-radius: %4px;
            padding: 5px 12px;
            font-weight: 700;
        }
        QLabel#ActionTitle {font-weight: 700;}
    )QSS").arg(dark ? "#324943" : "#e7f1ed", dark ? "#a4e3d2" : "#126c69",
               dark ? "#82d3c2" : "#126c69").arg(corners == 3 ? footerControlHeight / 2 : radius);
    css += QStringLiteral(R"QSS(
        QSpinBox#OutputLimit:disabled { background-color:%1; color:%2; }
        QSpinBox#OutputLimit:disabled QLineEdit { color:%2; }
    )QSS").arg(dark ? "#34363b" : "#e4e5e7", dark ? "#92959d" : "#74777d");
    return css;
}

inline void apply(QApplication& app)
{
    app.setStyleSheet(styleSheet());
    QFont f(QStringList{QStringLiteral("Ubuntu Mono"), QStringLiteral("Microsoft YaHei")}, 9);
    f.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setWeight(QFont::Medium);
    f.setWeight(QFont::Medium);
    app.setFont(f);
}

}  // namespace orbi::theme
