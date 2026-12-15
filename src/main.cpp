#include "core/FFmpegUtils.h"
#include "core/PlayerEngine.h"
#include "ui/BrandLogo.h"
#include "ui/I18n.h"
#include "ui/IntroScreen.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTimer>

namespace {

// 隐藏诊断：--bench-seek <file>。不开窗口、不模拟键鼠，直接驱动播放引擎
// 依次跳到若干目标点，把 positionChanged 序列写入 %TEMP%/matrixplayer_seek_bench.log，
// 用来客观测量 seek 后进度值是否回跳 / 落点偏差多少。
int runSeekBench(QApplication& app, const QString& path)
{
    QFile log(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                  .filePath(QStringLiteral("matrixplayer_seek_bench.log")));
    log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text);
    const auto write = [&log](const QString& line) {
        log.write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz "))
                   + line + QLatin1Char('\n')).toUtf8());
        log.flush();
    };

    PlayerEngine engine;
    engine.setMuted(true);
    QObject::connect(&engine, &PlayerEngine::positionChanged, &engine,
                     [&write](qint64 position) {
                         write(QStringLiteral("POS %1").arg(position));
                     });
    QObject::connect(&engine, &PlayerEngine::mediaOpened, &engine,
                     [&write](const MediaInfo& info) {
                         write(QStringLiteral("OPEN duration=%1 seekable=%2")
                                   .arg(info.durationMs)
                                   .arg(info.path));
                     });
    QObject::connect(&engine, &PlayerEngine::errorOccurred, &engine,
                     [&write](const QString& message) {
                         write(QStringLiteral("ERROR %1").arg(message));
                     });

    if (!engine.open(path)) {
        write(QStringLiteral("OPEN FAILED %1").arg(path));
        return 1;
    }

    // 目标点按总时长的比例取，覆盖开头、中段、接近结尾。
    const QVector<double> ratios = {0.10, 0.30, 0.55, 0.80, 0.95};
    int stepDelay = 2000;
    for (double ratio : ratios) {
        QTimer::singleShot(stepDelay, &engine, [&engine, &write, ratio] {
            const qint64 target = static_cast<qint64>(engine.durationMs() * ratio);
            write(QStringLiteral("SEEK target=%1 ratio=%2 state=%3")
                      .arg(target).arg(ratio).arg(static_cast<int>(engine.state())));
            engine.seek(target);
            write(QStringLiteral("SEEK returned pos=%1").arg(engine.positionMs()));
        });
        stepDelay += 2500;
    }
    QTimer::singleShot(stepDelay + 1000, &app, &QApplication::quit);
    return app.exec();
}

} // namespace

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
    QApplication::setApplicationVersion(QStringLiteral("1.0.9"));
    QApplication::setWindowIcon(BrandLogo::icon());

    Theme::apply(app);
    FFmpegUtils::init();

    QString startupPath;
    QString languageCode;
    QString benchSeekPath;
    bool wallpaperRequested = false;
    const QStringList arguments = app.arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        const QString& argument = arguments.at(i);
        if (argument == QStringLiteral("--wallpaper")) {
            wallpaperRequested = true;
        } else if (argument == QStringLiteral("--bench-seek") && i + 1 < arguments.size()) {
            benchSeekPath = arguments.at(++i);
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

    if (!benchSeekPath.isEmpty())
        return runSeekBench(app, benchSeekPath);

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
