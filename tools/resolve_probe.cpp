// 开发用探针：命令行跑一遍站点解析，确认“能拿到可播放地址”。
// 构建：cmake -DMATRIXPLAYER_RESOLVE_PROBE=ON ...，然后
//   resolve_probe "https://www.youtube.com/watch?v=xxxx"
#include "core/UrlResolver.h"

#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QTimer>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 2) {
        qInfo() << "usage: resolve_probe <url> [maxHeight]";
        qInfo() << "       resolve_probe --episodes <url>";
        return 2;
    }
    const bool episodesMode = QByteArray(argv[1]) == "--episodes";
    const QString url =
        QString::fromLocal8Bit(argv[episodesMode && argc > 2 ? 2 : 1]);
    const int maxHeight = (!episodesMode && argc > 2) ? QByteArray(argv[2]).toInt() : 0;

    QElapsedTimer clock;
    clock.start();

    UrlResolver resolver;
    resolver.setMaxHeight(maxHeight);

    QObject::connect(&resolver, &UrlResolver::statusMessage, [](const QString& message) {
        qInfo().noquote() << "[status]" << message;
    });
    QObject::connect(&resolver, &UrlResolver::failed, [&app](const QString& message) {
        qInfo().noquote() << "[FAILED]" << message;
        QTimer::singleShot(0, &app, [&app] { app.exit(1); });
    });
    QObject::connect(&resolver, &UrlResolver::episodesReady,
                     [&app, &clock](const QString& pageUrl, const QString& title,
                                    const QList<UrlResolver::Episode>& episodes) {
                         qInfo().noquote() << "[episodes] elapsed=" << clock.elapsed() << "ms"
                                           << "count=" << episodes.size() << title;
                         for (const UrlResolver::Episode& episode : episodes)
                             qInfo().noquote() << "   " << episode.number << episode.title
                                               << episode.url;
                         QTimer::singleShot(0, &app, [&app] { app.exit(0); });
                     });
    QObject::connect(&resolver, &UrlResolver::streamBuffered, [](qint64 bytes, int percent) {
        qInfo().noquote() << "[buffered]" << bytes / 1024 << "KB" << percent;
    });
    QObject::connect(&resolver, &UrlResolver::pageReady,
                     [&app, &clock](const UrlResolver::PagePreview& preview) {
                         qInfo().noquote() << "[ready]"
                                           << "elapsed=" << clock.elapsed() << "ms";
                         qInfo().noquote() << "  title    :" << preview.title;
                         qInfo().noquote() << "  isMedia  :" << preview.isMedia;
                         qInfo().noquote() << "  streaming:" << preview.streaming;
                         qInfo().noquote() << "  duration :" << preview.durationMs;
                         qInfo().noquote() << "  requested:" << preview.requestedUrl;
                         qInfo().noquote() << "  final    :" << preview.finalUrl.left(160);
                         QTimer::singleShot(0, &app, [&app] { app.exit(0); });
                     });

    // 探针只关心“解析得出来”，两分钟内没结果按失败退出。
    QTimer::singleShot(120000, &app, [&app] {
        qInfo() << "[TIMEOUT] no pageReady in 120s";
        app.exit(3);
    });

    if (episodesMode)
        resolver.fetchEpisodes(url);
    else
        resolver.fetchPage(url);
    return app.exec();
}
