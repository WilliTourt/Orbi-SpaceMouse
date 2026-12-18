#include <QApplication>
#include <QFontDatabase>
#include <QIcon>
#include <QTimer>
#include <QString>
#include <QPixmap>
#include <QFile>
#include <QScreen>
#include <QWindow>
#include <QStyleHints>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QThread>
#include <windows.h>
#include <chrono>
#include <memory>

#include <cstring>
#include <cstdlib>

#include "MainWindow.h"
#include "Theme.h"
#include "ToolTipBubble.h"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);

    QApplication::setApplicationName(QStringLiteral("Orbi Studio"));
    QApplication::setOrganizationName(QStringLiteral("Orbi"));
    QApplication::setApplicationVersion(QStringLiteral(ORBI_VERSION));

    const bool shotMode = (argc >= 3 && std::strcmp(argv[1], "--screenshot") == 0);
    const QString endpoint = QStringLiteral("OrbiStudio.Activate.%1")
        .arg([] {
            DWORD session = 0;
            ProcessIdToSessionId(GetCurrentProcessId(), &session);
            return session;
        }());

    const HANDLE instance = CreateMutexW(nullptr, FALSE, L"Local\\OrbiStudio.SingleInstance");
    const DWORD instanceStatus = GetLastError();
    const std::unique_ptr<void, decltype(&CloseHandle)> instanceGuard(instance, &CloseHandle);
    if (!instance && instanceStatus != ERROR_ACCESS_DENIED) {
        QMessageBox::warning(nullptr, "Orbi Studio", "无法检查 Orbi Studio 是否已在运行。");
        return 1;
    }
    if (!instance || instanceStatus == ERROR_ALREADY_EXISTS) {
        // Allow the first instance to finish creating its activation endpoint.
        // Screenshot automation must not open a second device/mapping session.
        if (shotMode)
            return 1;
        for (int attempt = 0; attempt < 20; ++attempt) {
            QLocalSocket activation;
            activation.connectToServer(endpoint);
            if (activation.waitForConnected(100)) {
                ULONG serverPid = 0;
                if (GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(activation.socketDescriptor()), &serverPid))
                    AllowSetForegroundWindow(serverPid);
                activation.write("show", 4);
                if (activation.bytesToWrite() == 0 || activation.waitForBytesWritten(500))
                    return 0;
            }
            QThread::msleep(50);
        }
        return 1;
    }

    QLocalServer activationServer;
    activationServer.setSocketOptions(QLocalServer::UserAccessOption);
    if (!shotMode && !activationServer.listen(endpoint)) {
        QMessageBox::warning(nullptr, "Orbi Studio", "无法启动窗口唤回服务。");
        return 1;
    }

    app.setWindowIcon(QIcon(":/art/orbi.ico"));
    if (QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/UbuntuMono.ttf")) < 0)
        qWarning("Unable to load the bundled Ubuntu Mono font.");
    if (QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/Aroin.otf")) < 0)
        qWarning("Unable to load the bundled Aroin font.");
    orbi::theme::apply(app);
    QApplication::styleHints()->setToolTipWakeUpDelay(std::chrono::milliseconds(40));

    MainWindow w;
    QObject::connect(&activationServer, &QLocalServer::newConnection, &w, [&] {
        while (auto* socket = activationServer.nextPendingConnection()) {
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            const auto showWindow = [&w, socket] {
                if (socket->bytesAvailable() < 4)
                    return;
                if (socket->read(4) == "show")
                    w.restoreWindow();
                socket->disconnectFromServer();
            };
            QObject::connect(socket, &QLocalSocket::readyRead, &w, showWindow);
            showWindow();
            if (socket->state() == QLocalSocket::UnconnectedState)
                socket->deleteLater();
        }
    });
    if (shotMode)
        w.setAttribute(Qt::WA_ShowWithoutActivating, true);   // 别抢用户焦点
    else
        w.enableTray();
    w.show();
    auto* tooltipFilter = new TooltipBubbleFilter(&app);
    tooltipFilter->installOn(&w);
    app.installEventFilter(tooltipFilter);

    // ---------------- 开发用：自渲染截图 ----------------
    // OrbiStudio.exe --screenshot out.png [page]
    // 不依赖屏幕像素，GL 视图单独 grabFramebuffer 后合成。
    if (shotMode) {
        const QString path = QString::fromLocal8Bit(argv[2]);
        const int     page = (argc >= 4) ? std::atoi(argv[3]) : 0;

        QTimer::singleShot(300, &w, [&w, page] {
            QMetaObject::invokeMethod(&w, "switchToPage", Q_ARG(int, page));
        });
        QTimer::singleShot(1500, &w, [&w, path] {
            auto writeLog = [&path](const QString& s) {
                QFile f(path + QStringLiteral(".log"));
                if (f.open(QIODevice::WriteOnly | QIODevice::Append))
                    f.write(s.toUtf8() + "\n");
            };
            writeLog(QStringLiteral("step1: lambda entered"));

            QPixmap base = w.grab();
            writeLog(QStringLiteral("step2: grab %1x%2 null=%3")
                         .arg(base.width()).arg(base.height()).arg(base.isNull()));
            if (!base.isNull())
                base.save(path + QStringLiteral(".ui.png"), "PNG");

            QCoreApplication::quit();
        });
    }

    return app.exec();
}
