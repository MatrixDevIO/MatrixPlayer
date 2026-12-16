#include "core/FFmpegUtils.h"
#include "core/PlayerEngine.h"
#include "ui/BrandLogo.h"
#include "ui/I18n.h"
#include "ui/ImageView.h"
#include "ui/ImageToolBar.h"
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
#include <QWheelEvent>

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

// 隐藏诊断：--bench-image <file>。配合 QT_QPA_PLATFORM=offscreen 使用，
// 不弹窗，直接驱动 ImageView 载入 / 抓帧 / 缩放 / 旋转，结果写入
// %TEMP%/matrixplayer_image_bench.log，用于确认图片浏览链路可用。
int runImageBench(QApplication& app, const QString& path)
{
    QFile log(QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                  .filePath(QStringLiteral("matrixplayer_image_bench.log")));
    log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text);
    const auto write = [&log](const QString& line) {
        log.write((QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz "))
                   + line + QLatin1Char('\n')).toUtf8());
        log.flush();
    };

    ImageView view;
    view.resize(1280, 720);
    QString error;
    if (!view.loadFile(path, &error)) {
        write(QStringLiteral("LOAD FAILED %1").arg(error));
        return 1;
    }
    const QSize size = view.sourceSize();
    write(QStringLiteral("LOAD ok size=%1x%2 scale=%3 fit=%4")
              .arg(size.width())
              .arg(size.height())
              .arg(view.scale(), 0, 'f', 3)
              .arg(view.fitMode()));
    view.setInfoText(QStringLiteral("bench"));
    view.show();
    app.processEvents();
    const QImage shot = view.grab().toImage();
    write(QStringLiteral("GRAB %1x%2 null=%3")
              .arg(shot.width())
              .arg(shot.height())
              .arg(shot.isNull() ? 1 : 0));

    view.zoomStep(1);
    write(QStringLiteral("ZOOM scale=%1 fit=%2").arg(view.scale(), 0, 'f', 3).arg(view.fitMode()));
    view.rotateClockwise();
    write(QStringLiteral("ROTATE scale=%1").arg(view.scale(), 0, 'f', 3));
    view.setActualScale();
    write(QStringLiteral("ACTUAL scale=%1").arg(view.scale(), 0, 'f', 3));
    view.setFitMode();
    write(QStringLiteral("FIT scale=%1").arg(view.scale(), 0, 'f', 3));

    // 滚轮直接以光标为锚缩放：1:1 起向上滚一格应放大到 125%，非适应模式。
    view.setActualScale();
    const double beforeWheel = view.scale();
    QWheelEvent wheelUp(QPointF(320, 180), view.mapToGlobal(QPoint(320, 180)), QPoint(),
                        QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
                        false);
    QApplication::sendEvent(&view, &wheelUp);
    write(QStringLiteral("WHEEL_UP before=%1 after=%2 fit=%3")
              .arg(beforeWheel, 0, 'f', 3)
              .arg(view.scale(), 0, 'f', 3)
              .arg(view.fitMode()));
    QWheelEvent wheelDown(QPointF(320, 180), view.mapToGlobal(QPoint(320, 180)), QPoint(),
                          QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
                          false);
    QApplication::sendEvent(&view, &wheelDown);
    write(QStringLiteral("WHEEL_DOWN after=%1").arg(view.scale(), 0, 'f', 3));

    // 浮动工具栏：构造、状态切换与绘制。
    ImageToolBar bar;
    bar.setHasMultiple(true);
    bar.setZoom(1.25, false);
    bar.setSlideshowActive(true);
    bar.show();
    app.processEvents();
    const QImage barShot = bar.grab().toImage();
    write(QStringLiteral("BAR size=%1x%2 grabNull=%3")
              .arg(bar.width())
              .arg(bar.height())
              .arg(barShot.isNull() ? 1 : 0));
    bar.hide();

    view.clear();
    write(QStringLiteral("CLEAR hasImage=%1").arg(view.hasImage() ? 1 : 0));

    QTimer::singleShot(100, &app, &QApplication::quit);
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
    QString benchImagePath;
    bool wallpaperRequested = false;
    const QStringList arguments = app.arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        const QString& argument = arguments.at(i);
        if (argument == QStringLiteral("--wallpaper")) {
            wallpaperRequested = true;
        } else if (argument == QStringLiteral("--bench-seek") && i + 1 < arguments.size()) {
            benchSeekPath = arguments.at(++i);
        } else if (argument == QStringLiteral("--bench-image") && i + 1 < arguments.size()) {
            benchImagePath = arguments.at(++i);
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
    if (!benchImagePath.isEmpty())
        return runImageBench(app, benchImagePath);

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
