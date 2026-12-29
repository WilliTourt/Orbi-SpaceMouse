#include "ApplicationIntegrations.h"
#include "HoverButton.h"
#include "AnimatedCheckBox.h"
#include "MainWindow.h"
#include "StudioDialog.h"

#include <QCoreApplication>
#include <QApplication>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLinearGradient>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QResizeEvent>
#include <QSettings>
#include <QCheckBox>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>
#include <functional>
#include <memory>

namespace {

enum class Tone { Green, Yellow, Red };

struct ToneColors
{
    QColor from;
    QColor to;
    QColor accent;
};

ToneColors toneColors(Tone tone)
{
    const bool dark = qApp->property("darkTheme").toBool();
    if (dark) {
        if (tone == Tone::Green)
            return {QColor("#1E4D3C"), QColor("#22332D"), QColor("#79DFAD")};
        if (tone == Tone::Yellow)
            return {QColor("#57441F"), QColor("#302B21"), QColor("#F5C451")};
        return {QColor("#5B2B2F"), QColor("#332528"), QColor("#FF8E8E")};
    }
    if (tone == Tone::Green)
        return {QColor("#DDF4E7"), QColor("#F5FBF7"), QColor("#147A4D")};
    if (tone == Tone::Yellow)
        return {QColor("#FFF0C7"), QColor("#FFFAEB"), QColor("#996100")};
    return {QColor("#FFE0DE"), QColor("#FFF6F5"), QColor("#B33636")};
}

QString normalizedHint(QString text)
{
    text.replace('\n', ' ');
    text.replace('\r', ' ');
    return text.trimmed();
}

int displayUnits(const QString& text)
{
    int units = 0;
    for (const QChar ch : text)
        units += ch.unicode() <= 0x7F ? 1 : 2;
    return units;
}

QString clampDisplayUnits(const QString& input, int maxUnits = 76)
{
    const QString text = normalizedHint(input);
    if (displayUnits(text) <= maxUnits)
        return text;
    const int limit = maxUnits - 3;
    QString result;
    int units = 0;
    for (const QChar ch : text) {
        const int width = ch.unicode() <= 0x7F ? 1 : 2;
        if (units + width > limit)
            break;
        result.append(ch);
        units += width;
    }
    return result + QStringLiteral("...");
}

QString assetPathForApplication(const QString& application)
{
    const QString name = application == "SolidWorks" ? "solidworks"
        : application == "KiCad" ? "kicad" : application == "Blender" ? "blender"
        : application == "Bambu Studio" ? "bambu-studio"
        : application == "Photoshop" ? "photoshop"
        : application == "Premiere Pro" ? "premiere"
        : application == "Fusion" ? "fusion" : application == "CATIA" ? "catia"
        : application == "Siemens NX" ? "nx" : "lceda";
    const QString extension = (application == "Fusion" || application == "CATIA") ? ".ico" : ".png";
    return QStringLiteral(":/art/") + name + extension;
}

QString defaultHintFor(const QString& application)
{
    if (application == "SolidWorks") return QStringLiteral("安装后请在 SolidWorks 的插件菜单中启用 Orbi 3D Mouse。");
    if (application == "Fusion") return QStringLiteral("安装后重启 Fusion，Orbi Studio 需保持运行。");
    if (application == "CATIA") return QStringLiteral("首次安装会停止 3DxWare 接管通道，请保持 Studio 运行。");
    if (application == "Siemens NX") return QStringLiteral("使用 NXOpen 原子视图接口；安装前退出 NX，安装后重启。");
    if (application == "KiCad") return QStringLiteral("安装后重启 KiCad；Orbi Studio 需保持运行。");
    if (application == "Blender") return QStringLiteral("安装后在 Blender 偏好设置的插件列表中启用 Orbi。");
    if (application == "Photoshop") return QStringLiteral("安装后重启 Photoshop，并保持上方 WebSocket 桥接开启。");
    if (application == "Premiere Pro") return QStringLiteral("安装后重启 Premiere，并从 UXP 插件菜单打开 Orbi 面板。");
    if (application == "LCEDA Pro") return QStringLiteral("在扩展管理器中启用 Orbi 扩展并允许外部交互。");
    if (application == "Bambu Studio") return QStringLiteral("3D 视图空白处按住左键旋转、中键平移；松开中键后用 Z 缩放。");
    return QString();
}

class ElidedLabel final : public QLabel
{
public:
    explicit ElidedLabel(QWidget* parent = nullptr)
        : QLabel(parent)
    {
        setWordWrap(false);
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }

    void setFullText(const QString& text)
    {
        const QString normalized = normalizedHint(text);
        m_full = clampDisplayUnits(normalized);
        setAccessibleName(m_full);
        refresh();
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QLabel::resizeEvent(event);
        refresh();
    }

    void changeEvent(QEvent* event) override
    {
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
            QLabel::changeEvent(event);
            refresh();
            return;
        }
        QLabel::changeEvent(event);
    }

private:
    void refresh()
    {
        if (width() > 0)
            setText(fontMetrics().elidedText(m_full, Qt::ElideRight, width()));
        else
            setText(QString());
    }

    QString m_full;
};

class GradientPanel : public QWidget
{
public:
    explicit GradientPanel(QWidget* parent = nullptr)
        : QWidget(parent)
    {
    }

    void setTone(Tone tone)
    {
        m_tone = tone;
        toneChanged();
        update();
    }

    Tone tone() const { return m_tone; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto colors = toneColors(m_tone);
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(bounds, 12.0, 12.0);
        QLinearGradient gradient(bounds.topLeft(), bounds.topRight());
        gradient.setColorAt(0.0, colors.from);
        gradient.setColorAt(1.0, colors.to);
        painter.fillPath(path, gradient);
        painter.setClipPath(path);
        QColor edge = m_tone == Tone::Green ? QColor("#21BD79")
                    : m_tone == Tone::Yellow ? QColor("#FFB900") : QColor("#F04448");
        const bool dark = qApp->property("darkTheme").toBool();
        // Feather each edge inward, keeping the centre clear for the text.
        auto shade = [&](QPointF start, QPointF end, int strength) {
            QLinearGradient glow(start, end);
            edge.setAlpha(strength);
            glow.setColorAt(0, edge);
            edge.setAlpha(strength / 3);
            glow.setColorAt(0.4, edge);
            edge.setAlpha(0);
            glow.setColorAt(1, edge);
            painter.fillRect(bounds, glow);
        };
        const qreal depth = bounds.height() * 0.38;
        const qreal leftWidth = qMin(bounds.width() * 0.28, bounds.height() * 1.4);
        const int strength = dark ? 64 : 48;
        shade(bounds.topLeft(), bounds.topLeft() + QPointF(0, depth), strength);
        shade(bounds.bottomLeft(), bounds.bottomLeft() - QPointF(0, depth), strength);
        shade(bounds.topLeft(), bounds.topLeft() + QPointF(leftWidth, 0), strength * 2);
        shade(bounds.topRight(), bounds.topRight() - QPointF(depth, 0), strength);

        painter.translate(width() - 34, 22);
        painter.scale(1.35, 1.35);
        edge.setAlpha(dark ? 40 : 32);
        painter.setPen(QPen(edge, 8, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        if (m_tone == Tone::Yellow) {
            painter.drawPolygon(QPolygonF{{0,-31}, {36,29}, {-36,29}});
            painter.fillRect(QRectF(-4, -9, 8, 16), edge);
            painter.fillRect(QRectF(-4, 12, 8, 8), edge);
        } else {
            painter.drawEllipse(QPointF(), 32, 32);
            if (m_tone == Tone::Green) {
                painter.drawPolyline(QPolygonF{{-15,0}, {-4,11}, {17,-11}});
            } else {
                QPainterPath cross;
                cross.moveTo(-11, -11);
                cross.lineTo(11, 11);
                cross.moveTo(-11, 11);
                cross.lineTo(11, -11);
                QPainterPathStroker stroke(painter.pen());
                painter.fillPath(stroke.createStroke(cross), edge);
            }
        }
    }

    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
            toneChanged();
            update();
        }
    }

    virtual void toneChanged() {}

private:
    Tone m_tone = Tone::Yellow;
};

class BridgePanel final : public GradientPanel
{
public:
    explicit BridgePanel(std::function<void(bool)> onChange, QWidget* parent = nullptr)
        : GradientPanel(parent), m_onChange(std::move(onChange))
    {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 12, 18, 12);
        layout->setSpacing(6);
        auto* header = new QHBoxLayout;
        header->setSpacing(10);
        auto* icon = new QLabel;
        icon->setPixmap(QIcon(":/art/settings.svg").pixmap(26, 26));
        icon->setFixedSize(28, 28);
        auto* title = new QLabel("WebSocket 桥接");
        title->setObjectName("ActionTitle");
        m_status = new QLabel;
        m_status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_status->setTextFormat(Qt::PlainText);
        auto* toggle = new AnimatedCheckBox;
        toggle->setAccessibleName("Orbi 本机 WebSocket 桥接");
        toggle->setChecked(QSettings().value("integrations/websocket/enabled",
            QSettings().value("integrations/lceda/bridgeEnabled", false)).toBool());
        toggle->setToolTip("为 LCEDA Pro、Photoshop 和 Premiere Pro 扩展提供本机六轴数据通道。");
        header->addWidget(icon);
        header->addWidget(title);
        header->addStretch(1);
        header->addWidget(m_status);
        header->addWidget(toggle);
        layout->addLayout(header);
        auto* hint = new ElidedLabel;
        hint->setFullText("为 LCEDA、Photoshop、Premiere 提供本机六轴数据通道。");
        layout->addWidget(hint);
        connect(toggle, &QCheckBox::toggled, this, [this](bool enabled) {
            if (auto* studio = qobject_cast<MainWindow*>(window()))
                studio->setLcedaBridgeEnabled(enabled);
            applyBridge(enabled);
            if (m_onChange)
                m_onChange(enabled);
        });
        applyBridge(toggle->isChecked());
    }

protected:
    void toneChanged() override
    {
        if (!m_status)
            return;
        m_status->setStyleSheet(QString("font-weight:700;color:%1;").arg(toneColors(tone()).accent.name()));
    }

private:
    void applyBridge(bool enabled)
    {
        m_status->setText(enabled ? "桥接已开启" : "桥接已关闭");
        setTone(enabled ? Tone::Green : Tone::Yellow);
    }

    std::function<void(bool)> m_onChange;
    QLabel* m_status = nullptr;
};

class IntegrationCard final : public GradientPanel
{
public:
    explicit IntegrationCard(const QString& application, QWidget* parent = nullptr)
        : GradientPanel(parent), m_application(application)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 13, 18, 12);
        layout->setSpacing(7);
        auto* heading = new QHBoxLayout;
        heading->setSpacing(10);
        m_identity = new QWidget;
        m_identity->setProperty("tooltipPlacement", "cardLeft");
        auto* identityRow = new QHBoxLayout(m_identity);
        identityRow->setContentsMargins(0, 0, 0, 0);
        identityRow->setSpacing(10);
        auto* icon = new QLabel;
        icon->setPixmap(QIcon(assetPathForApplication(application)).pixmap(30, 30));
        icon->setFixedSize(32, 32);
        auto* title = new QLabel(application);
        title->setObjectName("ActionTitle");
        icon->setAttribute(Qt::WA_TransparentForMouseEvents);
        title->setAttribute(Qt::WA_TransparentForMouseEvents);
        identityRow->addWidget(icon);
        identityRow->addWidget(title);
        m_status = new QLabel("正在检测…");
        m_status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_status->setTextFormat(Qt::PlainText);
        m_status->setWordWrap(false);
        heading->addWidget(m_identity, 0, Qt::AlignVCenter);
        heading->addStretch(1);
        heading->addWidget(m_status, 0, Qt::AlignVCenter);
        layout->addLayout(heading);
        m_hint = new ElidedLabel;
        layout->addWidget(m_hint);
        m_actions = new QWidget;
        m_actionRow = new QHBoxLayout(m_actions);
        m_actionRow->setContentsMargins(0, 0, 0, 0);
        m_actionRow->setSpacing(6);
        m_actions->setFixedHeight(38);
        layout->addWidget(m_actions);
        m_defaultHint = defaultHintFor(application);
        setState(Tone::Yellow, "正在检测…", m_defaultHint);

        if (application == "Bambu Studio") {
            m_actionRow->addStretch(1);
            setState(Tone::Yellow, "模拟方案可用", m_defaultHint);
            return;
        }
        if (application == "LCEDA Pro") {
            m_bridgeUser = true;
            auto* refresh = addCommand("刷新状态");
            connect(refresh, &QPushButton::clicked, this, [this] { refreshBridgeStatus(); });
            m_actionRow->addStretch(1);
            refreshBridgeStatus();
            return;
        }

        m_scripted = true;
        m_bridgeUser = application == "Photoshop" || application == "Premiere Pro";
        auto* install = addCommand("安装 / 修复");
        auto* remove = addCommand("移除集成");
        auto* locate = addCommand("选择程序");
        auto* refresh = addCommand("刷新状态");
        m_actionRow->addStretch(1);
        connect(install, &QPushButton::clicked, this, [this] { run("Install"); });
        connect(remove, &QPushButton::clicked, this, [this] {
            if (StudioDialog::question(this, "移除应用集成",
                QStringLiteral("要移除 %1 的 Orbi 集成吗？").arg(m_application),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                run("Remove");
        });
        connect(refresh, &QPushButton::clicked, this, [this] { run("Status"); });
        connect(locate, &QPushButton::clicked, this, [this] {
            const auto path = QFileDialog::getOpenFileName(this,
                QStringLiteral("选择 %1 程序").arg(m_application), target(), "程序文件 (*.exe)");
            if (path.isEmpty())
                return;
            QSettings().setValue(settingsKey(), path);
            run("Status");
        });
        QTimer::singleShot(0, this, [this] { run("Status"); });
    }

    void onBridgeChanged(bool)
    {
        if (!m_bridgeUser)
            return;
        if (m_application == "LCEDA Pro")
            refreshBridgeStatus();
        else if (m_scripted && !m_process)
            run("Status");
    }

private:
    HoverButton* addCommand(const QString& label)
    {
        auto* button = new HoverButton(label);
        button->setObjectName("Command");
        button->setProperty("integrationAction", true);
        m_actionRow->addWidget(button);
        return button;
    }

    void refreshBridgeStatus()
    {
        const bool bridge = QSettings().value("integrations/websocket/enabled",
            QSettings().value("integrations/lceda/bridgeEnabled", false)).toBool();
        if (bridge)
            setState(Tone::Green, "通道已开启", "在扩展管理器中启用 Orbi 扩展并允许外部交互。");
        else
            setState(Tone::Yellow, "等待 WebSocket 通道", "请开启上方 WebSocket 桥接，并在 LCEDA 中启用 Orbi。");
    }

    void setState(Tone tone, const QString& status, const QString& hint)
    {
        m_toneValue = tone;
        m_status->setText(status);
        m_hint->setFullText(hint.trimmed().isEmpty() ? m_defaultHint : hint);
        setTone(tone);
    }

    void toneChanged() override
    {
        if (!m_status)
            return;
        m_status->setStyleSheet(QString("font-weight:700;color:%1;").arg(toneColors(m_toneValue).accent.name()));
    }

    QString settingsKey() const { return "integrations/" + m_application + "/target"; }
    QString target() const { return QSettings().value(settingsKey()).toString(); }
    static QString quoted(QString value)
    {
        return "'" + value.replace("'", "''") + "'";
    }

    void run(const QString& action)
    {
        if (m_process)
            return;
        const auto payload = QCoreApplication::applicationDirPath();
        QString helper = payload + "/integrations.ps1";
        if (!QFileInfo::exists(helper))
            helper = QDir(payload).absoluteFilePath("../installer/integrations.ps1");
        if (!QFileInfo::exists(helper)) {
            setState(Tone::Red, "操作失败", "找不到应用集成组件，请修复 Orbi Studio 安装。");
            return;
        }
        QStringList arguments{"-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
            QDir::toNativeSeparators(helper), "-Application", m_application,
            "-Action", action, "-PayloadDir", QDir::toNativeSeparators(payload)};
        if (!target().isEmpty())
            arguments << "-Target" << QDir::toNativeSeparators(target());
        const bool elevated = action != "Status" && m_application != "Blender"
            && m_application != "LCEDA Pro" && m_application != "Premiere Pro"
            && m_application != "Fusion";
        QString resultFile;
        if (elevated) {
            resultFile = QDir::toNativeSeparators(
                QDir::temp().absoluteFilePath("orbi-integration-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json"));
            QStringList elevatedArguments = arguments;
            elevatedArguments << "-ResultFile" << resultFile;
            QStringList escaped;
            for (const auto& value : elevatedArguments)
                escaped << quoted("\"" + value + "\"");
            const QString script =
                "$ErrorActionPreference = 'Stop'; "
                "$p = $null; "
                "try { "
                "$p = Start-Process powershell.exe -Verb RunAs -WindowStyle Hidden -Wait -PassThru "
                "-ArgumentList @(" + escaped.join(',') + ") "
                "} catch { exit 1 }; "
                "if ($null -eq $p) { exit 1 }; "
                "exit $p.ExitCode";
            const auto encoded = QByteArray(reinterpret_cast<const char*>(script.utf16()),
                                             script.size() * 2).toBase64();
            arguments = {"-NoProfile", "-ExecutionPolicy", "Bypass", "-EncodedCommand",
                         QString::fromLatin1(encoded)};
        }
        setState(Tone::Yellow, action == "Status" ? "正在检测…" : "正在更新集成…", m_defaultHint);
        setEnabled(false);
        m_process = new QProcess(this);
        m_process->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                finish("无法启动应用集成组件。");
        });
        connect(m_process, &QProcess::finished, this,
            [this, action, resultFile](int exitCode, QProcess::ExitStatus exitStatus) {
                QByteArray output;
                if (!resultFile.isEmpty()) {
                    QFile file(resultFile);
                    if (file.open(QIODevice::ReadOnly)) {
                        output = file.readAll();
                        file.close();
                    }
                    QFile::remove(resultFile);
                    if (output.isEmpty())
                        output = m_process->readAll();
                } else {
                    output = m_process->readAll();
                }
                const auto result = QJsonDocument::fromJson(output).object();
                if (exitCode || exitStatus != QProcess::NormalExit) {
                    auto message = result.value("message").toString();
                    if (message.isEmpty())
                        message = "操作未完成。请确认已授权，并关闭目标软件后重试。";
                    finish(translatedMessage(message));
                    return;
                }
                if (action != "Status") {
                    finish({});
                    run("Status");
                    return;
                }
                if (result.isEmpty()) {
                    finish("无法读取集成状态。");
                    return;
                }
                const bool installed = result.value("installed").toBool();
                const bool detected = result.value("detected").toBool();
                const bool compatible = result.value("compatible").toBool(true);
                auto path = result.value("programPath").toString();
                if (path.isEmpty() && detected)
                    path = target();
                const auto message = translatedMessage(result.value("message").toString());
                m_path = path;
                const bool bridgeReady = QSettings().value("integrations/websocket/enabled",
                    QSettings().value("integrations/lceda/bridgeEnabled", false)).toBool();
                const QString pathHint = path.isEmpty() ? "尚未检测到程序位置"
                    : QStringLiteral("程序位置：%1").arg(QDir::toNativeSeparators(path));
                m_identity->setToolTip(pathHint);

                Tone tone = Tone::Green;
                QString status = "已安装集成";
                if (!detected) {
                    tone = Tone::Red;
                    status = "未检测到程序";
                } else if (!compatible) {
                    tone = Tone::Red;
                    status = "需要更新软件";
                } else if (!installed) {
                    tone = Tone::Yellow;
                    status = "尚未安装集成";
                } else if (m_bridgeUser && !bridgeReady) {
                    tone = Tone::Yellow;
                    status = "等待 WebSocket 通道";
                }
                QString hint = message;
                if (!detected && installed && m_application == "SolidWorks")
                    hint = QStringLiteral("检测到 Orbi 的 SolidWorks 注册信息，但找不到 SolidWorks 主程序。");
                setState(tone, status, hint);
                setEnabled(true);
                m_process->deleteLater();
                m_process = nullptr;
            });
        m_process->start("powershell.exe", arguments);
    }

    void finish(const QString& message)
    {
        if (m_process) {
            m_process->deleteLater();
            m_process = nullptr;
        }
        if (message.isEmpty())
            setState(Tone::Yellow, "正在检测…", m_defaultHint);
        else
            setState(Tone::Red, "操作失败", message);
        setEnabled(true);
    }

    QString translatedMessage(const QString& message) const
    {
        if (message.contains("current-user startup") || message.contains("registration, payload DLL"))
            return "Orbi 注册信息、插件文件或当前用户的启动加载设置缺失或与此版本不匹配。";
        if (message.contains("Orbi add-in is registered"))
            return "Orbi 插件已完成 64 位注册，并已为当前用户启用启动加载。";
        if (message.contains("Orbi NavLib is present and the required"))
            return "Orbi NavLib 已安装，KiCad 所需的驱动版本信息也已就绪。";
        if (message.contains("Orbi NavLib is absent"))
            return "未找到 Orbi 导航组件，或无法确认该文件属于 Orbi。";
        if (message.contains("Orbi addon files are present"))
            return "插件已安装。请在 blender 偏好设置的插件列表中启用 Orbi 3D Mouse。";
        if (message.contains("Orbi addon files are absent"))
            return "所选 Blender 用户版本中尚未安装 Orbi 插件文件。";
        if (message.contains("LCEDA Pro extension"))
            return "LCEDA Pro 扩展已随 Orbi 安装包提供，请在扩展管理器中导入并启用。";
        if (message.contains("LCEDA Pro was not detected"))
            return "未检测到 LCEDA Pro，但仍可手动导入 Orbi 扩展。";
        if (message.startsWith("Adobe host version ") || message.startsWith("Adobe host requires version"))
            return m_application == "Premiere Pro"
                ? "Premiere Pro 版本过低，请升级到 25.6 或更新版本。"
                : "Photoshop 版本过低，请升级到 25.0 或更新版本。";
        if (message.startsWith("Invalid Adobe plugin") || message.contains("Adobe plugin payload is missing"))
            return "Adobe 插件包缺失或无效，请修复 Orbi Studio 安装。";
        if (message.contains("Adobe plugin folder ownership could not be verified"))
            return "无法确认已有 Adobe 插件目录的归属，已停止操作。";
        if (message.contains("Orbi NavLib is present but the required"))
            return "Orbi 导航组件已存在，但 KiCad 所需的驱动版本注册项缺失。";
        if (message.contains("The KiCad marker belongs to a different installation"))
            return "该 KiCad 集成属于另一个安装位置，请先移除原集成。";
        if (message.contains("Payload TDxNavLib.dll is missing"))
            return "KiCad 导航组件缺失，请修复 Orbi Studio 安装。";
        if (message.contains("Remove the integration from the previously recorded KiCad"))
            return "请先移除原 KiCad 目录中的集成，再安装到新位置。";
        if (message.contains("Payload Orbi-SolidWorks.dll is missing"))
            return "SolidWorks 插件文件缺失，请修复 Orbi Studio 安装。";
        if (message.startsWith("CATIA integration state is invalid"))
            return "CATIA 集成状态文件损坏，请检查备份后重试。";
        if (message.startsWith("A CATIA environment backup already exists"))
            return "CATIA 环境配置存在未处理的备份，请先处理备份后再安装。";
        if (message.startsWith("NX integration state is invalid"))
            return "NX 集成状态文件损坏，请检查后重试。";
        if (message.startsWith("An NX integration for another installation"))
            return "已为另一个 NX 安装位置部署插件，请先移除原集成。";
        if (message.startsWith("An NX environment backup already exists"))
            return "NX 环境配置存在未处理的备份，请先处理备份后再安装。";
        if (message.startsWith("Adobe plugin files deployed"))
            return "Orbi 插件已部署。请在插件（UXP 增效工具）菜单打开 Orbi Navigation。";
        if (message.startsWith("Orbi Fusion navigation DLL is installed"))
            return "Orbi 原生导航 DLL 已安装。重启 Fusion 后生效。";
        if (message == "Orbi Fusion navigation DLL removed.")
            return "Orbi 导航 DLL 已移除。";
        if (message == "Orbi Fusion navigation DLL is not installed.")
            return "Orbi 原生导航 DLL 尚未安装。";
        if (message.contains("Fusion was not detected"))
            return "未检测到 Autodesk Fusion。请使用「选择程序」指定 Fusion360.exe。";
        if (message.contains("Fusion navigation DLL payload"))
            return "Fusion 导航 DLL 缺失或无效，请修复 Orbi Studio 安装。";
        if (message.startsWith("Close Fusion"))
            return "请完全退出 Fusion，再安装或移除导航 DLL。";
        if (message.startsWith("Close CATIA"))
            return "请完全退出 CATIA，再安装或移除桥接。";
        if (message.startsWith("CATIA was not detected"))
            return "未检测到 CATIA。请在选择程序中指定 CNEXT.exe 或 CATIA 安装目录。";
        if (message.startsWith("CATIA environment file was not found"))
            return "找不到 CATIA 环境配置文件。请确认 CATIA 开始菜单快捷方式带有 -env 和 -direnv 参数。";
        if (message.startsWith("3DxWare is using"))
            return "3DxWare 仍占用 CATIA 控制器通道，自动停止未成功。请退出 3DxWare 后重试。";
        if (message.startsWith("Orbi CATIA bridge installed"))
            return "Orbi CATIA 桥接已安装。请保持 Orbi Studio 运行，然后重启 CATIA。";
        if (message.startsWith("Orbi CATIA bridge removed"))
            return "Orbi CATIA 桥接已移除，CATIA 环境配置已恢复。";
        if (message == "Orbi CATIA bridge is not installed.")
            return "CATIA 桥接尚未安装。";
        if (message.startsWith("CATIA RPC bridge payload"))
            return "CATIA 桥接程序缺失，请修复 Orbi Studio 安装。";
        if (message.startsWith("Close NX")) return "请完全退出 NX，再安装或移除插件。";
        if (message.startsWith("Siemens NX was not detected")) return "未检测到 Siemens NX。请选择 ugraf.exe 或 NX 安装目录。";
        if (message.startsWith("NX UGII")) return "找不到 NX 用户配置文件 UGII\\ugii_env.dat。";
        if (message.startsWith("NX plugin payload")) return "NX 插件文件缺失，请修复 Orbi Studio 安装。";
        if (message.startsWith("Orbi NX plugin installed")) return "Orbi NX 插件已安装。请保持 Orbi Studio 运行并重启 NX。";
        if (message.startsWith("Orbi NX integration removed")) return "Orbi NX 插件已移除，NX 配置已恢复。";
        if (message == "Orbi NX plugin is not installed.") return "NX 插件尚未安装。";
        if (message.startsWith("A CATIA integration for another installation"))
            return "已为另一个 CATIA 版本安装桥接。请先移除原集成，再重新部署。";
        if (message.startsWith("A Blender integration for another user version"))
            return "已为另一个 Blender 用户版本安装插件。请先移除原集成，再重新部署。";
        if (message.startsWith("An Adobe integration for another installation"))
            return "已为另一个 Adobe 安装位置部署插件。请先移除原集成，再重新部署。";
        if (message.startsWith("A Fusion integration for another installation"))
            return "已为另一个 Fusion 安装位置部署集成。请先移除原集成，再重新部署。";
        if (message.startsWith("Adobe integration state is invalid"))
            return "Adobe 集成状态文件损坏，已保留插件文件，请检查安装目录后重试。";
        if (message.startsWith("Blender integration state is invalid"))
            return "Blender 集成状态文件损坏，已保留插件文件，请检查用户插件目录后重试。";
        if (message.startsWith("Fusion integration state is invalid"))
            return "Fusion 集成状态文件损坏，已保留导航 DLL 和备份，请检查安装目录后重试。";
        if (message.contains("Orbi Adobe plugin removed"))
            return "Orbi Adobe 插件文件已移除。";
        if (message.contains("Orbi Adobe plugin files are not installed"))
            return "Orbi Adobe 插件尚未安装。";
        if (message.contains("plugin payload is missing"))
            return "安装包中缺少 Adobe 插件文件，请修复 Orbi Studio 安装。";
        if (message.contains("Blender was not detected"))
            return "未检测到 Blender。请使用「选择程序」指定 blender.exe 或用户版本目录。";
        if (message.contains("KiCad was not detected"))
            return "未检测到 KiCad。请使用「选择程序」指定 kicad.exe 或安装目录。";
        if (message.contains("Cannot determine Blender version"))
            return "无法确定 Blender 版本，请选择 Blender 用户版本目录。";
        if (message.contains("ownership could not be verified"))
            return "无法确认导航文件归属，已保留现有文件及备份。";
        if (message.contains("conflict") || message.contains("differs") || message.contains("unrecognized"))
            return "检测到现有集成文件与备份不一致。为避免覆盖，操作已停止。";
        if (message.contains("Orbi addon removed"))
            return "Orbi 插件文件已移除。请重启 Blender。";
        if (message.contains("registration removed"))
            return "Orbi 集成注册信息已移除。";
        if (message.contains("integration removed"))
            return "Orbi KiCad 集成已移除，原有导航文件已恢复。";
        if (message.contains("Invalid") || message.contains("must be"))
            return "所选程序路径无效，请重新选择对应软件的程序或安装目录。";
        return "集成检测或操作失败。请关闭目标软件、检查程序路径，然后重试。";
    }

    QString m_application;
    QWidget* m_identity = nullptr;
    QLabel* m_status = nullptr;
    ElidedLabel* m_hint = nullptr;
    QWidget* m_actions = nullptr;
    QHBoxLayout* m_actionRow = nullptr;
    QString m_defaultHint;
    QString m_path;
    QProcess* m_process = nullptr;
    Tone m_toneValue = Tone::Yellow;
    bool m_bridgeUser = false;
    bool m_scripted = false;
};

}

QWidget* buildApplicationIntegrations(QWidget* parent)
{
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto bridgeCards = std::make_shared<QVector<IntegrationCard*>>();
    auto* bridge = new BridgePanel([bridgeCards](bool enabled) {
        for (auto* card : *bridgeCards)
            card->onBridgeChanged(enabled);
    }, page);
    layout->addWidget(bridge);

    auto* cards = new QWidget(page);
    auto* cardsLayout = new QVBoxLayout(cards);
    cardsLayout->setContentsMargins(0, 0, 0, 0);
    cardsLayout->setSpacing(8);
    layout->addWidget(cards);
    for (const auto& application : {"SolidWorks", "Fusion", "CATIA", "Siemens NX", "KiCad", "Blender",
                                    "LCEDA Pro", "Photoshop", "Premiere Pro", "Bambu Studio"}) {
        auto* card = new IntegrationCard(application, cards);
        cardsLayout->addWidget(card);
        if (QString::fromLatin1(application) == "LCEDA Pro" ||
            QString::fromLatin1(application) == "Photoshop" ||
            QString::fromLatin1(application) == "Premiere Pro")
            bridgeCards->append(card);
    }
    return page;
}
