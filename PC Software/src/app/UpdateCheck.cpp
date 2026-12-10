#include "UpdateCheck.h"

#include <QCoreApplication>
#include <QDesktopServices>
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

namespace {

const QString repository = QStringLiteral("WilliTourt/Orbi-SpaceMouse");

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
            QStringLiteral("发现 Orbi Studio v%1。是否在浏览器中下载 Windows 安装包？").arg(version));
        if (choice == QMessageBox::Yes && !QDesktopServices::openUrl(download))
            StudioDialog::warning(button, "检查更新", "无法打开浏览器。");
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
        request.setTransferTimeout(10000);
        auto* reply = network->get(request);
        QObject::connect(reply, &QNetworkReply::finished, button, [button, reply] {
            reply->deleteLater();
            button->setEnabled(true);
            button->setText("检查更新");
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 404) {
                StudioDialog::information(button, "检查更新", "GitHub 暂无正式发布。");
            } else if (reply->error() != QNetworkReply::NoError) {
                StudioDialog::warning(button, "检查更新",
                    QStringLiteral("无法检查更新。\n%1").arg(reply->errorString()));
            } else {
                showRelease(button, QJsonDocument::fromJson(reply->readAll()).object());
            }
        });
    });
}
