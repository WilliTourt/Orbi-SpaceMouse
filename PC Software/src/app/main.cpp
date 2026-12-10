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
#include <chrono>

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

    app.setWindowIcon(QIcon(":/art/orbi.ico"));
    if (QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/UbuntuMono.ttf")) < 0)
        qWarning("Unable to load the bundled Ubuntu Mono font.");
    if (QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/Aroin.otf")) < 0)
        qWarning("Unable to load the bundled Aroin font.");
    orbi::theme::apply(app);
    QApplication::styleHints()->setToolTipWakeUpDelay(std::chrono::milliseconds(40));
    const bool shotMode = (argc >= 3 && std::strcmp(argv[1], "--screenshot") == 0);

    MainWindow w;
    if (shotMode)
        w.setAttribute(Qt::WA_ShowWithoutActivating, true);   // 别抢用户焦点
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
