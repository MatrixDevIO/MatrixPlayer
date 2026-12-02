#include <QApplication>
#include <QFont>
#include <QTimer>

#include "SetupWindow.h"
#include "ui/BrandLogo.h"

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("MatrixPlayer"));
    QApplication::setApplicationName(QStringLiteral("MatrixPlayerSetup"));

    QFont appFont(QStringLiteral("Microsoft YaHei UI"));
    appFont.setPixelSize(13);
    QApplication::setFont(appFont);
    QApplication::setWindowIcon(BrandLogo::icon());

    QString payload;
    QString preview;
    QString dir;
    bool autoInstall = false;
    const QStringList args = QApplication::arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString& arg = args.at(i);
        if (arg == QStringLiteral("--payload") && i + 1 < args.size())
            payload = args.at(++i);
        else if (arg == QStringLiteral("--page") && i + 1 < args.size())
            preview = args.at(++i);
        else if (arg == QStringLiteral("--dir") && i + 1 < args.size())
            dir = args.at(++i);
        else if (arg == QStringLiteral("--auto"))
            autoInstall = true;
    }

    SetupWindow window(payload, dir);
    window.show();
    if (!preview.isEmpty())
        window.showPreviewPage(preview, dir);
    if (autoInstall)
        QTimer::singleShot(900, &window, [&window] { window.startInstallNow(); });

    return app.exec();
}
