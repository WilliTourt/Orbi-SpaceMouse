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
inline constexpr const char* kAccent    = "#5b6cff";  // 主强调
inline constexpr const char* kAccentDim = "#eef0ff";  // 强调色浅底
inline constexpr const char* kOk        = "#2fbf71";
inline constexpr const char* kWarn      = "#f0a020";
inline constexpr const char* kErr       = "#e5484d";

inline const char* styleSheet()
{
    return R"QSS(
* { outline: none; }

QWidget {
    background: transparent;
    color: #1c1c1e;
    font-family: "Microsoft YaHei UI", "Segoe UI Variable Display", "Segoe UI";
    font-size: 13px;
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
    font-size: 20px;
    font-weight: 600;
}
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
    font-weight: 600;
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
    font-size: 13px;
}
QPushButton#NavBtn:hover {
    background: #f0f0f4;
    color: #1c1c1e;
}
QPushButton#NavBtn:checked {
    background: #eef0ff;
    color: #5b6cff;
    font-weight: 600;
}

/* ---------- 内容 ---------- */
#Content { background: #f6f6f8; }

#PageTitle {
    color: #1c1c1e;
    font-size: 15px;
    font-weight: 600;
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
    font-weight: 600;
}
#MetricValue {
    color: #1c1c1e;
    font-size: 22px;
    font-weight: 600;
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
    font-weight: 600;
}
QPushButton#ToggleBtn:hover {
    border-color: #d0d0da;
    color: #1c1c1e;
}
QPushButton#ToggleBtn:checked {
    background: #5b6cff;
    border-color: #5b6cff;
    color: #ffffff;
}

/* ---------- 滚动条 ---------- */
QScrollArea { border: none; background: transparent; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar::handle:vertical {
    background: #dcdce4; border-radius: 5px; min-height: 30px;
}
QScrollBar::handle:vertical:hover { background: #c6c6d2; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
#Root,#TopBar,#Sidebar,#Content { background:#fafafa; border:none; }
#Inspector {background:white; border:1px solid #e5e2e9; border-radius:12px;}
QPushButton#Mode,QPushButton#PartLabel,QPushButton#Action {
 background:white; color:#393446; border:1px solid #e3e0e6; border-radius:7px; padding:8px 12px;
}
QPushButton#Action {text-align:left;padding:12px;}
QPushButton#Mode:hover,QPushButton#Action:hover,QPushButton#PartLabel:hover {background:#f1ecfa;}
QPushButton#Mode:checked,QPushButton#Action:checked,QPushButton#PartLabel:checked,QPushButton#NavBtn:checked {
 background:#7651d6; color:white; border-color:#7651d6;
}
)QSS";
}

inline QString colors(bool dark)
{
    QString css = QString::fromLatin1(styleSheet());
    if (dark) css += QStringLiteral(R"QSS(
        QWidget { color:#e9e9ef; }
        QMainWindow,#Root,#Sidebar,#Content,#TopBar { background:#26282d; }
        #Card,#Inspector { background:#303239; border-color:#45474f; }
        #DeviceName,#PageTitle,#MetricValue { color:#f4f4f7; }
        #CardTitle,#PageSub,#Dim,#Faint,#DeviceSub { color:#c2c3ce; }
        QPushButton#NavBtn { color:#c5c5d1; }
        QPushButton#Mode,QPushButton#PartLabel,QPushButton#Action,QPushButton#ToggleBtn {
            background:#383a43; color:#eeeeF4; border-color:#52545e;
        }
        QPushButton#NavBtn:hover,QPushButton#Mode:hover,QPushButton#Action:hover,
        QPushButton#PartLabel:hover,QPushButton#ToggleBtn:hover {background:#484451;color:white;}
        QPushButton#Mode:checked,QPushButton#Action:checked,QPushButton#PartLabel:checked,
        QPushButton#NavBtn:checked,QPushButton#ToggleBtn:checked {background:#6e4bb3;color:white;}
        QScrollBar::handle:vertical { background:#595b68; }
        QSlider::groove:horizontal { height:5px;background:#50515b;border-radius:2px; }
        QSlider::handle:horizontal { width:15px;margin:-5px 0;background:#b39af5;border-radius:7px; }
    )QSS");
    return css;
}

inline void apply(QApplication& app)
{
    app.setStyleSheet(styleSheet());
    QFont f(QStringLiteral("Microsoft YaHei UI"), 9);
    f.setStyleStrategy(QFont::PreferAntialias);
    app.setFont(f);
}

}  // namespace orbi::theme
