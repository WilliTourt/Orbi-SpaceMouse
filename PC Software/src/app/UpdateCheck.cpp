#include "UpdateCheck.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "StudioDialog.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QRegularExpression>
#include <QVersionNumber>
#include <windows.h>

namespace {

const QString repository = QStringLiteral("WilliTourt/Orbi-SpaceMouse");

void downloadAndInstall(QPushButton* button, const QUrl& url, const QString& version)
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QDir().mkpath(directory);
    QTemporaryFile staging(QDir(directory).filePath("OrbiStudio-update-XXXXXX.exe"));
    staging.setAutoRemove(false);
    if (!staging.open()) {
        StudioDialog::warning(button, "检查更新", "无法创建安装包下载文件。");
        return;
    }
    const auto installerPath = staging.fileName();
    staging.close();

    button->setEnabled(false);
    button->setText("正在下载…");
    auto* network = new QNetworkAccessManager(button);
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "OrbiStudio");
    request.setTransferTimeout(120000);
    auto* reply = network->get(request);
    QObject::connect(reply, &QNetworkReply::downloadProgress, button,
        [button](qint64 received, qint64 total) {
            if (total > 0)
                button->setText(QString("正在下载 %1%").arg(received * 100 / total));
        });
    QObject::connect(reply, &QNetworkReply::finished, button,
        [button, reply, network, installerPath, version] {
            const auto data = reply->readAll();
            const auto error = reply->error();
            reply->deleteLater();
            network->deleteLater();
            button->setEnabled(true);
            button->setText("检查更新");

            QFile installer(installerPath);
            if (error != QNetworkReply::NoError || data.size() < 1024 * 1024 ||
                !installer.open(QIODevice::WriteOnly) || installer.write(data) != data.size()) {
                installer.remove();
                StudioDialog::warning(button, "检查更新",
                    "安装包下载失败，当前版本保持不变。请检查网络后重试。");
                return;
            }
            installer.close();

            if (StudioDialog::question(button, "安装更新",
                    QStringLiteral("Orbi Studio v%1 已下载完成。现在关闭程序并安装更新吗？")
                        .arg(version),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes) {
                QFile::remove(installerPath);
                return;
            }

            const QStringList arguments{
                "/SILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CLOSEAPPLICATIONS"
            };
            if (!QProcess::startDetached(installerPath, arguments)) {
                QFile::remove(installerPath);
                StudioDialog::warning(button, "检查更新", "无法启动更新安装程序。");
                return;
            }
            const auto escapedPath = QString(installerPath).replace("'", "''");
            const auto cleanupCommand = QStringLiteral(
                "$p='%1'; while (Test-Path -LiteralPath $p) { "
                "try { Remove-Item -LiteralPath $p -Force -ErrorAction Stop; break } "
                "catch { Start-Sleep -Seconds 2 } }").arg(escapedPath);
            if (!QProcess::startDetached(QStandardPaths::findExecutable("powershell.exe"),
                    {"-NoProfile", "-WindowStyle", "Hidden", "-Command", cleanupCommand})) {
                MoveFileExW(reinterpret_cast<LPCWSTR>(installerPath.utf16()), nullptr,
                            MOVEFILE_DELAY_UNTIL_REBOOT);
            }
            QTimer::singleShot(0, qApp, &QCoreApplication::quit);
        });
}

void showRelease(QPushButton* button, const QJsonObject& release)
{
    const QString tag = release.value("tag_name").toString();
    static const QRegularExpression stableTag(QStringLiteral(R"(^v?(\d+\.\d+\.\d+)$)"));
    const auto match = stableTag.match(tag);
    if (!match.hasMatch() || release.value("draft").toBool() || release.value("prerelease").toBool()) {
        StudioDialog::warning(button, "检查更新", "GitHub 返回的发布版本无法识别。");
        return;
    }

    const QString version = match.captured(1);
    if (QVersionNumber::fromString(version) <=
        QVersionNumber::fromString(QCoreApplication::applicationVersion())) {
        StudioDialog::information(button, "检查更新", "当前已是最新版本。");
        return;
    }

    const QString setupName = QStringLiteral("OrbiStudio-%1-windows-x64-setup.exe").arg(version);
    const QUrl download(QStringLiteral("https://github.com/%1/releases/download/%2/%3")
                            .arg(repository, tag, setupName));
    for (const auto& entry : release.value("assets").toArray()) {
        const auto asset = entry.toObject();
        if (asset.value("name").toString() != setupName ||
            asset.value("state").toString() != QStringLiteral("uploaded") ||
            QUrl(asset.value("browser_download_url").toString()) != download)
            continue;

        const auto choice = StudioDialog::question(button, "检查更新",
            QStringLiteral("发现 Orbi Studio v%1。现在下载并安装更新吗？").arg(version),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (choice == QMessageBox::Yes)
            downloadAndInstall(button, download, version);
        return;
    }
    StudioDialog::information(button, "检查更新",
        QStringLiteral("已发布 v%1，Windows 安装包尚不可用。").arg(version));
}

}

void connectUpdateCheck(QPushButton* button)
{
    auto* network = new QNetworkAccessManager(button);
    QObject::connect(button, &QPushButton::clicked, button, [button, network] {
        button->setEnabled(false);
        button->setText("正在检查…");
        QNetworkRequest request(QUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest")
                                        .arg(repository)));
        request.setRawHeader("Accept", "application/vnd.github+json");
        request.setRawHeader("User-Agent", "OrbiStudio");
        request.setTransferTimeout(15000);
        auto* reply = network->get(request);
        QObject::connect(reply, &QNetworkReply::finished, button, [button, reply] {
            reply->deleteLater();
            button->setEnabled(true);
            button->setText("检查更新");
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 404) {
                StudioDialog::information(button, "检查更新", "GitHub 暂无正式发布。");
            } else if (reply->error() != QNetworkReply::NoError) {
                const auto error = reply->error();
                const bool timedOut = error == QNetworkReply::TimeoutError ||
                                      error == QNetworkReply::OperationCanceledError ||
                                      error == QNetworkReply::ProxyTimeoutError;
                const QString message = timedOut
                    ? QStringLiteral("连接 GitHub 更新服务超时。是否在浏览器中打开发布页？")
                    : QStringLiteral("无法连接 GitHub 更新服务。是否在浏览器中打开发布页？");
                const auto choice = StudioDialog::question(button, "检查更新", message);
                if (choice == QMessageBox::Yes &&
                    !QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/%1/releases")
                                                       .arg(repository)))) {
                    StudioDialog::warning(button, "检查更新", "无法打开浏览器。");
                }
            } else {
                showRelease(button, QJsonDocument::fromJson(reply->readAll()).object());
            }
        });
    });
}
