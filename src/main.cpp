#include "core/FFmpegUtils.h"
#include "ui/BrandLogo.h"
#include "ui/I18n.h"
#include "ui/IntroScreen.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QSettings>
#include <QSurfaceFormat>
#include <QTimer>

int main(int argc, char* argv[])
{
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    QSurfaceFormat::setDefaultFormat(format);

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("MatrixPlayer"));
    QApplication::setOrganizationDomain(QStringLiteral("matrixplayer.app"));
    QApplication::setApplicationName(QStringLiteral("MatrixPlayer"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QApplication::setWindowIcon(BrandLogo::icon());

    Theme::apply(app);
    FFmpegUtils::init();

    QString startupPath;
    QString languageCode;
    bool wallpaperRequested = false;
    const QStringList arguments = app.arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        const QString& argument = arguments.at(i);
        if (argument == QStringLiteral("--wallpaper")) {
            wallpaperRequested = true;
        } else if (argument == QStringLiteral("--lang") && i + 1 < arguments.size()) {
            languageCode = arguments.at(++i);
        } else if (argument.startsWith(QStringLiteral("--lang="))) {
            languageCode = argument.section(QLatin1Char('='), 1);
        } else if (!argument.startsWith(QLatin1Char('-')) && startupPath.isEmpty()) {
            startupPath = argument;
        }
    }

    if (languageCode.compare(QStringLiteral("en"), Qt::CaseInsensitive) == 0)
        I18n::setLanguage(I18n::Language::English);
    else if (languageCode.compare(QStringLiteral("zh"), Qt::CaseInsensitive) == 0 ||
             languageCode.compare(QStringLiteral("zh_CN"), Qt::CaseInsensitive) == 0)
        I18n::setLanguage(I18n::Language::SimplifiedChinese);

    MainWindow window;
    const auto enterMain = [&window, startupPath, wallpaperRequested] {
        window.show();
        if (!startupPath.isEmpty())
            window.openPath(startupPath);
        if (wallpaperRequested) {
            QTimer::singleShot(800, &window, [&window] { window.enterWallpaperMode(); });
        }
    };

    // 默认不播放开场动画，用户可在“设置 → 播放设置”中开启并持久化。
    if (QSettings().value(QStringLiteral("ui/showIntro"), false).toBool()) {
        auto* intro = new IntroScreen;
        QObject::connect(intro, &IntroScreen::finished, &window,
                         [enterMain, intro] {
                             enterMain();
                             intro->deleteLater();
                         });
        intro->show();
    } else {
        enterMain();
    }

    return app.exec();
}
