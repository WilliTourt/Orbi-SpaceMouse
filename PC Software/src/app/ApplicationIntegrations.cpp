#include "ApplicationIntegrations.h"
#include "HoverButton.h"
#include "AnimatedCheckBox.h"
#include "MainWindow.h"
#include "StudioDialog.h"

#include <QCoreApplication>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QIcon>
#include <QProcess>
#include <QSettings>
#include <QCheckBox>
#include <QTimer>
#include <QVBoxLayout>

namespace {

class IntegrationCard final : public QWidget
{
public:
    explicit IntegrationCard(const QString& application, QWidget* parent)
        : QWidget(parent), m_application(application)
    {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 8, 0, 12);
        layout->setSpacing(6);
        auto* heading = new QHBoxLayout;
        heading->setSpacing(8);
        m_icon = new QLabel;
        const QString iconName = application == "SolidWorks" ? "solidworks"
            : application == "KiCad" ? "kicad" : application == "Blender" ? "blender"
            : application == "Bambu Studio" ? "bambu-studio"
            : application == "WebSocket 桥接" ? "settings"
            : application == "Photoshop" ? "photoshop"
            : application == "Premiere Pro" ? "premiere"
            : application == "Fusion" ? "fusion" : application == "CATIA" ? "catia"
            : application == "Siemens NX" ? "nx" : "lceda";
        const bool adobe = application == "Photoshop" || application == "Premiere Pro";
        const QString iconExtension = application == "WebSocket 桥接" ? ".svg"
            : (application == "Fusion" || application == "CATIA") ? ".ico" : ".png";
        m_icon->setPixmap(QIcon(":/art/" + iconName + iconExtension).pixmap(22, 22));
        m_icon->setFixedSize(24, 24);
        m_title = new QLabel(application);
        m_title->setObjectName("ActionTitle");
        m_status = new QLabel("正在检测…");
        m_status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_status->setMinimumWidth(150);
        m_status->setTextFormat(Qt::PlainText);
        heading->addWidget(m_icon);
        heading->addWidget(m_title);
        heading->addStretch();
        heading->addWidget(m_status);
        layout->addLayout(heading);
        if (application == "Bambu Studio") {
            m_status->setText("模拟方案（暂无法集成，没有接口）");
            auto* hint = new QLabel(
                "旋转：在3D视图空白处按住左键，倾斜摇杆 Rx、Ry。\n"
                "平移：按住中键，推动摇杆 X、Y。\n"
                "缩放：推拉摇杆 Z。");
            hint->setWordWrap(true);
            layout->addWidget(hint);
            return;
        }
        if (application == "WebSocket 桥接") {
            auto* bridgeToggle = new AnimatedCheckBox;
            bridgeToggle->setAccessibleName("Orbi 本机 WebSocket 桥接");
            bridgeToggle->setChecked(QSettings().value("integrations/websocket/enabled",
                QSettings().value("integrations/lceda/bridgeEnabled", false)).toBool());
            bridgeToggle->setToolTip("为 LCEDA Pro、Photoshop 和 Premiere Pro 扩展提供本机六轴数据通道。");
            heading->addWidget(bridgeToggle);
            const auto updateStatus = [this](bool enabled) {
                m_status->setText(enabled ? "桥接已开启" : "桥接已关闭");
                const bool dark = qApp->property("darkTheme").toBool();
                const auto* color = enabled ? (dark ? "#74c69d" : "#21864a")
                                           : (dark ? "#f0bd60" : "#a66a00");
                m_status->setStyleSheet(QString("font-weight:700;color:%1;").arg(color));
            };
            updateStatus(bridgeToggle->isChecked());
            connect(bridgeToggle, &QCheckBox::toggled, this, [this, updateStatus](bool enabled) {
                if (auto* studio = qobject_cast<MainWindow*>(window()))
                    studio->setLcedaBridgeEnabled(enabled);
                updateStatus(enabled);
            });
            auto* hint = new QLabel("供 LCEDA Pro、Photoshop 和 Premiere Pro 的 Orbi 扩展共用。关闭后这些扩展将无法接收设备输入。");
            hint->setWordWrap(true);
            layout->addWidget(hint);
            return;
        }
        if (adobe) {
            auto* hint = new QLabel("请保持 Studio 的 WebSocket 桥接开启。");
            hint->setWordWrap(true);
            layout->addWidget(hint);
        }
        if (application == "CATIA") {
            auto* hint = new QLabel("CATIA V5 使用本机 Magellan 桥接。请保持 Orbi Studio 运行，并确保 3DxWare 未占用 CATIA 控制器通道。");
            hint->setWordWrap(true);
            layout->addWidget(hint);
        }
        if (application == "Siemens NX") {
            auto* hint = new QLabel("NX 2312 使用 NX Open UF_VIEW 插件。安装前请关闭 NX，安装后重启 NX；Studio 必须保持运行。");
            hint->setWordWrap(true);
            layout->addWidget(hint);
        }
        if (application == "LCEDA Pro") {
            const bool bridge = QSettings().value("integrations/websocket/enabled",
                QSettings().value("integrations/lceda/bridgeEnabled", false)).toBool();
            m_status->setText(bridge ? "通道已开启" : "等待 WebSocket 通道");
            m_status->setStyleSheet(bridge ? "font-weight:700;color:#21864a;" : "font-weight:700;color:#a66a00;");
            auto* hint = new QLabel("在 LCEDA Pro 扩展管理器中导入并启用 Orbi 3D Mouse，允许外部交互。移除时也请在 LCEDA 扩展管理器中删除已导入的扩展。");
            hint->setWordWrap(true);
            layout->addWidget(hint);
            return;
        }
        const QString pathHint = QStringLiteral("程序位置：%1").arg(
            QDir::toNativeSeparators(target()));
        m_icon->setToolTip(pathHint);
        m_title->setToolTip(pathHint);
        m_message = new QLabel;
        m_message->setWordWrap(true);
        m_message->setTextFormat(Qt::PlainText);
        layout->addWidget(m_message);
        auto* row = new QHBoxLayout;
        row->setSpacing(12);
        auto addButton = [this, row](const QString& label) {
            auto* button = new HoverButton(label);
            button->setObjectName("Command");
            row->addWidget(button);
            return button;
        };
        auto* install = addButton("安装 / 修复");
        auto* remove = addButton("移除集成");
        auto* locate = addButton("选择程序");
        auto* refresh = addButton("刷新状态");
        row->addStretch();
        layout->addLayout(row);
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

private:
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
            m_status->setText("找不到应用集成组件，请修复 Orbi Studio 安装。");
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
        m_status->setText(action == "Status" ? "正在检测…" : "正在更新集成…");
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
                const QString state = !detected ? "未检测到程序" : !compatible ? "需要更新软件"
                    : installed ? "已安装集成" : "已检测到程序，尚未安装集成";
                auto path = result.value("programPath").toString();
                if (path.isEmpty() && result.value("detected").toBool())
                    path = target();
                const auto message = translatedMessage(result.value("message").toString());
                m_path = path;
                const bool bridgeReady = QSettings().value("integrations/websocket/enabled",
                    QSettings().value("integrations/lceda/bridgeEnabled", false)).toBool();
                const bool bridgeUser = m_application == "LCEDA Pro" || m_application == "Photoshop" || m_application == "Premiere Pro";
                const QString pathHint = path.isEmpty() ? "尚未检测到程序位置"
                    : QStringLiteral("程序位置：%1").arg(QDir::toNativeSeparators(path));
                m_icon->setToolTip(pathHint);
                m_title->setToolTip(pathHint);
                m_status->setText(bridgeUser && detected && compatible && installed && !bridgeReady
                    ? "等待 WebSocket 通道" : state);
                const bool dark = qApp->property("darkTheme").toBool();
                const bool ready = detected && compatible && installed;
                const QString color = bridgeUser && ready && !bridgeReady ? (dark ? "#f0bd60" : "#a66a00")
                    : ready ? (dark ? "#74c69d" : "#21864a")
                    : detected ? (dark ? "#f0bd60" : "#a66a00")
                    : (dark ? "#f07878" : "#bd3540");
                m_status->setStyleSheet(QString("font-weight:700;color:%1;").arg(color));
                m_message->setText(!detected && installed && m_application == "SolidWorks"
                    ? QStringLiteral("检测到 Orbi 的 SolidWorks 注册信息，但没有找到 SolidWorks 主程序。")
                    : message);
                setEnabled(true);
                m_process->deleteLater();
                m_process = nullptr;
            });
        m_process->start("powershell.exe", arguments);
    }

    void finish(const QString& message)
    {
        m_process->deleteLater();
        m_process = nullptr;
        m_status->setText(message);
        m_status->setStyleSheet("font-weight:700;color:#bd3540;");
        m_message->clear();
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
    QLabel* m_icon = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_message = nullptr;
    QString m_path;
    QProcess* m_process = nullptr;
};

}

QWidget* buildApplicationIntegrations(QWidget* parent)
{
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(12, 0, 12, 0);
    layout->setSpacing(4);
    auto* cards = new QWidget;
    auto* cardsLayout = new QVBoxLayout(cards);
    cardsLayout->setContentsMargins(0, 0, 0, 0);
    cardsLayout->setSpacing(6);
    for (const auto& application : {"WebSocket 桥接", "SolidWorks", "Fusion", "CATIA", "Siemens NX", "KiCad", "Blender", "LCEDA Pro", "Photoshop", "Premiere Pro", "Bambu Studio"})
        cardsLayout->addWidget(new IntegrationCard(application, cards));
    layout->addWidget(cards);
    return page;
}
