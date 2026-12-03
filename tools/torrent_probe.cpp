// 开发用探针：命令行验证 TorrentEngine 能否拿到 peer、完成分块并开播。
// 不参与正式构建（CMake 里由 MATRIXPLAYER_TORRENT_PROBE 控制）。

#include "core/TorrentEngine.h"

#include <QCoreApplication>
#include <QTimer>
#include <QDebug>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 2) {
        qWarning() << "usage: torrent_probe <.torrent 文件或 magnet 链接>";
        return 2;
    }

    TorrentEngine engine;
    QObject::connect(&engine, &TorrentEngine::statusMessage, [](const QString& message) {
        qInfo().noquote() << "[status]" << message;
    });
    QObject::connect(&engine, &TorrentEngine::failed, [&app](const QString& message) {
        qWarning().noquote() << "[failed]" << message;
        app.quit();
    });
    QObject::connect(&engine, &TorrentEngine::ready,
                     [](const QString& url, const QString& title) {
                         qInfo().noquote() << "[ready]" << title << url;
                     });
    QObject::connect(&engine, &TorrentEngine::progress,
                     [](qint64 done, qint64 total) {
                         qInfo().noquote() << "[progress]" << done << "/" << total;
                     });

    QTimer::singleShot(0, [&engine, argv] {
        engine.start(QString::fromLocal8Bit(argv[1]));
    });
    // 30 秒还没 ready 就当作失败退出，方便脚本判断。
    QTimer::singleShot(45000, &app, &QCoreApplication::quit);
    return app.exec();
}
