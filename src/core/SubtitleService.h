#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QVector>

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

struct SubtitleEvent {
    double start = 0.0;
    double end = 0.0;
    QString text;

    // ASS positioning / styling, normalized for a 1080p canvas where relevant.
    int align = 2;                 // numpad alignment (1..9)
    bool hasPos = false;
    double posX = 0.0;             // 0..1 of video width
    double posY = 0.0;             // 0..1 of video height
    double fontSize = 0.0;         // pixels at 1080p, 0 = automatic
    bool hasColor = false;
    QColor color;
    QString fontFamily;
    bool bold = false;
    bool italic = false;
    double outline = 0.0;          // pixels at 1080p
    bool hasOutline = false;
    double marginV = 0.0;          // 0..1 of video height
};

struct EmbeddedSubtitleInfo {
    int streamIndex = -1;
    QString name;
    QString language;
};

struct SubtitleTrack {
    QString name;
    QString language;
    QString sourcePath;
    int streamIndex = -1;
    bool embedded = false;
    bool loaded = false;
    bool loading = false;
    QVector<SubtitleEvent> events;
};

class SubtitleService : public QObject {
    Q_OBJECT

public:
    explicit SubtitleService(QObject* parent = nullptr);
    ~SubtitleService() override;

    // Clears tracks and cancels any background scans.
    void reset();

    // Loads external .srt/.ass/.ssa files. Returns the number of tracks added.
    int loadExternalFile(const QString& path);

    // Registers sidecar subtitle files for a video and embedded text streams.
    void loadForMedia(const QString& videoPath,
                      const QVector<EmbeddedSubtitleInfo>& embeddedStreams);

    int trackCount() const;
    QString trackName(int index) const;
    bool trackIsLoading(int index) const;
    bool trackIsLoaded(int index) const;

    int activeTrack() const;
    void setActiveTrack(int index);

    QVector<SubtitleEvent> eventsAt(double timeSeconds) const;
    bool hasSubtitles() const;

signals:
    void tracksChanged();
    void activeTrackChanged(int index);
    void subtitleError(const QString& message);

private:
    struct ScanJob {
        std::shared_ptr<std::atomic<bool>> cancel;
        std::thread thread;
    };

    void startEmbeddedScan(int trackIndex);
    void applyScanResult(int generation, int trackIndex, QVector<SubtitleEvent> events);
    void cancelScans();
    void scanEmbedded(int trackIndex, int generation,
                      std::shared_ptr<std::atomic<bool>> cancel);

    mutable std::mutex m_mutex;
    QVector<SubtitleTrack> m_tracks;
    QString m_videoPath;
    int m_activeTrack = -1;
    int m_generation = 0;
    std::vector<std::unique_ptr<ScanJob>> m_jobs;
};
