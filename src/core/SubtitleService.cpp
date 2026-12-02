#include "core/SubtitleService.h"

#include "core/FFmpegUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMetaObject>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
}

namespace {

struct AssStyle {
    QString name;
    QString font;
    double fontSize = 0.0;
    QColor color = QColor(255, 255, 255);
    bool bold = false;
    bool italic = false;
    double outline = 0.0;
    int alignment = 2;
    double marginV = 0.0;
};

QString decodeSubtitleBytes(const QByteArray& raw)
{
    if (raw.startsWith("\xEF\xBB\xBF"))
        return QString::fromUtf8(raw.constData() + 3, raw.size() - 3);
    if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFF &&
        static_cast<unsigned char>(raw[1]) == 0xFE) {
        return QString::fromUtf16(reinterpret_cast<const char16_t*>(raw.constData() + 2),
                                  (raw.size() - 2) / 2);
    }
    if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFE &&
        static_cast<unsigned char>(raw[1]) == 0xFF) {
        QByteArray swapped = raw.mid(2);
        for (int i = 0; i + 1 < swapped.size(); i += 2)
            std::swap(swapped[i], swapped[i + 1]);
        return QString::fromUtf16(reinterpret_cast<const char16_t*>(swapped.constData()),
                                  swapped.size() / 2);
    }

    QString text = QString::fromUtf8(raw);
    if (text.contains(QChar::ReplacementCharacter))
        text = QString::fromLocal8Bit(raw);
    return text;
}

QColor parseAssColor(const QString& value)
{
    QString s = value.trimmed();
    if (s.startsWith(QStringLiteral("&H"), Qt::CaseInsensitive))
        s = s.mid(2);
    if (s.endsWith(QLatin1Char('&')))
        s.chop(1);
    s = s.trimmed();
    bool ok = false;
    const uint v = s.toUInt(&ok, 16);
    if (!ok)
        return QColor(255, 255, 255);
    const int a = 255 - static_cast<int>((v >> 24) & 0xFF);
    const int b = static_cast<int>((v >> 16) & 0xFF);
    const int g = static_cast<int>((v >> 8) & 0xFF);
    const int r = static_cast<int>(v & 0xFF);
    return QColor(r, g, b, a);
}

QStringList splitFields(const QString& line, int count)
{
    QStringList result;
    if (count <= 0)
        count = 10;
    int start = 0;
    for (int i = 0; i < line.size() && result.size() < count - 1; ++i) {
        if (line.at(i) == QLatin1Char(',')) {
            result << line.mid(start, i - start);
            start = i + 1;
        }
    }
    result << line.mid(start);
    return result;
}

int fieldIndex(const QStringList& format, const QString& name)
{
    for (int i = 0; i < format.size(); ++i) {
        if (format.at(i).trimmed().compare(name, Qt::CaseInsensitive) == 0)
            return i;
    }
    return -1;
}

double parseAssTime(const QString& value)
{
    QString s = value.trimmed();
    if (s.isEmpty())
        return 0.0;
    const QStringList parts = s.split(QLatin1Char(':'));
    if (parts.size() != 3)
        return 0.0;
    const double h = parts.at(0).toDouble();
    const double m = parts.at(1).toDouble();
    const double sec = parts.at(2).toDouble();
    return h * 3600.0 + m * 60.0 + sec;
}

double parseSrtTime(const QString& value)
{
    QString s = value.trimmed();
    const int space = s.indexOf(QLatin1Char(' '));
    if (space > 0)
        s = s.left(space);
    s.replace(QLatin1Char(','), QLatin1Char('.'));
    const QStringList parts = s.split(QLatin1Char(':'));
    if (parts.size() != 3)
        return 0.0;
    return parts.at(0).toDouble() * 3600.0 + parts.at(1).toDouble() * 60.0 +
           parts.at(2).toDouble();
}

void applyTag(const QString& tag, SubtitleEvent& event, double resX, double resY)
{
    if (tag.isEmpty())
        return;

    if (tag.startsWith(QStringLiteral("pos("), Qt::CaseInsensitive)) {
        const int close = tag.indexOf(QLatin1Char(')'));
        QString inside = tag.mid(4, close > 0 ? close - 4 : -1);
        const QStringList xy = inside.split(QLatin1Char(','));
        if (xy.size() == 2 && resX > 0.0 && resY > 0.0) {
            event.hasPos = true;
            event.posX = xy.at(0).toDouble() / resX;
            event.posY = xy.at(1).toDouble() / resY;
        }
        return;
    }

    if (tag.startsWith(QStringLiteral("an"), Qt::CaseInsensitive) && tag.size() > 2) {
        bool ok = false;
        const int align = tag.mid(2).toInt(&ok);
        if (ok && align >= 1 && align <= 9)
            event.align = align;
        return;
    }

    if (tag.startsWith(QStringLiteral("fs"), Qt::CaseInsensitive) && tag.size() > 2) {
        bool ok = false;
        const double size = tag.mid(2).toDouble(&ok);
        if (ok && resY > 0.0)
            event.fontSize = size * 1080.0 / resY;
        return;
    }

    if (tag.startsWith(QStringLiteral("bord"), Qt::CaseInsensitive) && tag.size() > 4) {
        bool ok = false;
        const double outline = tag.mid(4).toDouble(&ok);
        if (ok && resY > 0.0) {
            event.outline = outline * 1080.0 / resY;
            event.hasOutline = true;
        }
        return;
    }

    if (tag == QStringLiteral("b") || tag == QStringLiteral("b1")) {
        event.bold = true;
        return;
    }
    if (tag == QStringLiteral("b0")) {
        event.bold = false;
        return;
    }
    if (tag == QStringLiteral("i") || tag == QStringLiteral("i1")) {
        event.italic = true;
        return;
    }
    if (tag == QStringLiteral("i0")) {
        event.italic = false;
        return;
    }

    if (tag.startsWith(QStringLiteral("1c&H"), Qt::CaseInsensitive) ||
        tag.startsWith(QStringLiteral("c&H"), Qt::CaseInsensitive)) {
        const int amp = tag.indexOf(QStringLiteral("&H"));
        if (amp >= 0) {
            event.color = parseAssColor(tag.mid(amp));
            event.hasColor = true;
        }
        return;
    }

    if (tag.startsWith(QStringLiteral("alpha&H"), Qt::CaseInsensitive) ||
        tag.startsWith(QStringLiteral("1a&H"), Qt::CaseInsensitive)) {
        return;
    }
}

QString applyInlineTags(const QString& raw, SubtitleEvent& event, double resX, double resY)
{
    QString plain;
    plain.reserve(raw.size());

    int last = 0;
    int index = raw.indexOf(QLatin1Char('{'));
    while (index >= 0) {
        plain += raw.mid(last, index - last);
        const int close = raw.indexOf(QLatin1Char('}'), index + 1);
        if (close < 0)
            break;
        const QString block = raw.mid(index + 1, close - index - 1);

        int i = 0;
        while (i < block.size()) {
            if (block.at(i) != QLatin1Char('\\')) {
                ++i;
                continue;
            }
            int j = i + 1;
            while (j < block.size() && block.at(j) != QLatin1Char('\\'))
                ++j;
            applyTag(block.mid(i + 1, j - i - 1), event, resX, resY);
            i = j;
        }

        last = close + 1;
        index = raw.indexOf(QLatin1Char('{'), last);
    }
    plain += raw.mid(last);

    plain.replace(QStringLiteral("\\N"), QStringLiteral("\n"));
    plain.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
    plain.replace(QStringLiteral("\\h"), QStringLiteral(" "));

    if (plain.contains(QStringLiteral("<i>"), Qt::CaseInsensitive))
        event.italic = true;
    if (plain.contains(QStringLiteral("<b>"), Qt::CaseInsensitive))
        event.bold = true;

    static const QRegularExpression htmlTag(QStringLiteral("<[^>]*>"));
    plain.remove(htmlTag);
    plain.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    plain.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    plain.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    plain.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    plain.replace(QStringLiteral("\r"), QString());

    return plain.trimmed();
}

SubtitleEvent makeEvent(double start, double end, const QString& rawText,
                        const AssStyle* style, double resX, double resY, bool styleValid)
{
    SubtitleEvent event;
    event.start = start;
    event.end = end;

    if (styleValid && style) {
        event.fontFamily = style->font;
        if (resY > 0.0)
            event.fontSize = style->fontSize * 1080.0 / resY;
        event.color = style->color;
        event.hasColor = true;
        event.bold = style->bold;
        event.italic = style->italic;
        if (resY > 0.0) {
            event.outline = style->outline * 1080.0 / resY;
            event.hasOutline = event.outline > 0.0;
            event.marginV = style->marginV / resY;
        }
        event.align = style->alignment;
    }

    event.text = applyInlineTags(rawText, event, resX, resY);
    return event;
}

SubtitleEvent parseAssDialogue(const QString& line, double resX, double resY,
                               const QHash<QString, AssStyle>& styles)
{
    QString content = line.trimmed();
    if (content.startsWith(QStringLiteral("Dialogue:"), Qt::CaseInsensitive))
        content = content.mid(9).trimmed();

    const QStringList fields = splitFields(content, 10);
    if (fields.size() < 10)
        return SubtitleEvent{};

    const double start = parseAssTime(fields.at(1));
    const double end = parseAssTime(fields.at(2));
    const QString styleName = fields.at(3).trimmed();

    AssStyle style;
    bool styleValid = false;
    auto it = styles.constFind(styleName);
    if (it != styles.constEnd()) {
        style = it.value();
        styleValid = true;
    }

    SubtitleEvent event = makeEvent(start, end, fields.at(9), &style, resX, resY, styleValid);
    if (event.text.isEmpty())
        return SubtitleEvent{};
    if (event.end <= event.start)
        event.end = event.start + 2.0;
    return event;
}

QVector<SubtitleEvent> parseSrt(const QString& content)
{
    QVector<SubtitleEvent> events;
    QString text = content;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    static const QRegularExpression blockSeparator(QStringLiteral("\\n\\s*\\n"));
    const QStringList blocks = text.split(blockSeparator, Qt::SkipEmptyParts);
    for (const QString& block : blocks) {
        const QStringList lines = block.split(QLatin1Char('\n'));
        int timeLine = -1;
        for (int i = 0; i < lines.size(); ++i) {
            if (lines.at(i).contains(QStringLiteral("-->"))) {
                timeLine = i;
                break;
            }
        }
        if (timeLine < 0)
            continue;

        const QStringList times = lines.at(timeLine).split(QStringLiteral("-->"));
        if (times.size() != 2)
            continue;

        const double start = parseSrtTime(times.at(0));
        const double end = parseSrtTime(times.at(1));
        if (end <= start)
            continue;

        QStringList textLines;
        for (int i = timeLine + 1; i < lines.size(); ++i)
            textLines << lines.at(i);
        const QString rawText = textLines.join(QLatin1Char('\n'));
        if (rawText.trimmed().isEmpty())
            continue;

        SubtitleEvent event = makeEvent(start, end, rawText, nullptr, 384.0, 288.0, false);
        if (!event.text.isEmpty())
            events.push_back(event);
    }

    std::sort(events.begin(), events.end(),
              [](const SubtitleEvent& a, const SubtitleEvent& b) { return a.start < b.start; });
    return events;
}

QVector<SubtitleEvent> parseAss(const QString& content)
{
    QVector<SubtitleEvent> events;
    QHash<QString, AssStyle> styles;

    double resX = 384.0;
    double resY = 288.0;

    QString section;
    QStringList styleFormat;
    QStringList eventFormat;

    QString text = content;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;

        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            section = line.toLower();
            continue;
        }

        if (section.contains(QStringLiteral("script info"))) {
            if (line.startsWith(QStringLiteral("PlayResX:"), Qt::CaseInsensitive))
                resX = line.mid(9).trimmed().toDouble();
            else if (line.startsWith(QStringLiteral("PlayResY:"), Qt::CaseInsensitive))
                resY = line.mid(9).trimmed().toDouble();
            continue;
        }

        if (section.startsWith(QStringLiteral("[v4"))) {
            if (line.startsWith(QStringLiteral("Format:"), Qt::CaseInsensitive)) {
                styleFormat = line.mid(7).split(QLatin1Char(','));
                for (QString& field : styleFormat)
                    field = field.trimmed();
            } else if (line.startsWith(QStringLiteral("Style:"), Qt::CaseInsensitive)) {
                const int styleFieldCount =
                    styleFormat.isEmpty() ? 10 : static_cast<int>(styleFormat.size());
                const QStringList values = splitFields(line.mid(6).trimmed(), styleFieldCount);
                auto valueOf = [&](const QString& name) -> QString {
                    const int index = fieldIndex(styleFormat, name);
                    return index >= 0 && index < values.size() ? values.at(index).trimmed()
                                                               : QString();
                };

                AssStyle style;
                style.name = valueOf(QStringLiteral("Name"));
                style.font = valueOf(QStringLiteral("Fontname"));
                style.fontSize = valueOf(QStringLiteral("Fontsize")).toDouble();
                style.color = parseAssColor(valueOf(QStringLiteral("PrimaryColour")));
                style.bold = valueOf(QStringLiteral("Bold")).toInt() != 0;
                style.italic = valueOf(QStringLiteral("Italic")).toInt() != 0;
                style.outline = valueOf(QStringLiteral("Outline")).toDouble();
                style.alignment = valueOf(QStringLiteral("Alignment")).toInt();
                if (style.alignment <= 0)
                    style.alignment = 2;
                style.marginV = valueOf(QStringLiteral("MarginV")).toDouble();
                if (!style.name.isEmpty())
                    styles.insert(style.name, style);
            }
            continue;
        }

        if (section == QStringLiteral("[events]")) {
            if (line.startsWith(QStringLiteral("Format:"), Qt::CaseInsensitive)) {
                eventFormat = line.mid(7).split(QLatin1Char(','));
                for (QString& field : eventFormat)
                    field = field.trimmed();
            } else if (line.startsWith(QStringLiteral("Dialogue:"), Qt::CaseInsensitive)) {
                QString content = line.mid(9).trimmed();
                const int fieldCount = eventFormat.isEmpty() ? 10 : eventFormat.size();
                const QStringList values = splitFields(content, fieldCount);

                QString startValue;
                QString endValue;
                QString styleName;
                QString textValue;
                if (eventFormat.isEmpty()) {
                    if (values.size() < 10)
                        continue;
                    startValue = values.at(1);
                    endValue = values.at(2);
                    styleName = values.at(3);
                    textValue = values.at(9);
                } else {
                    auto valueOf = [&](const QString& name) -> QString {
                        const int index = fieldIndex(eventFormat, name);
                        return index >= 0 && index < values.size() ? values.at(index)
                                                                   : QString();
                    };
                    startValue = valueOf(QStringLiteral("Start"));
                    endValue = valueOf(QStringLiteral("End"));
                    styleName = valueOf(QStringLiteral("Style")).trimmed();
                    textValue = valueOf(QStringLiteral("Text"));
                }

                AssStyle style;
                bool styleValid = false;
                auto it = styles.constFind(styleName);
                if (it != styles.constEnd()) {
                    style = it.value();
                    styleValid = true;
                }

                const double start = parseAssTime(startValue);
                const double end = parseAssTime(endValue);
                if (end <= start)
                    continue;

                SubtitleEvent event =
                    makeEvent(start, end, textValue, &style, resX, resY, styleValid);
                if (!event.text.isEmpty())
                    events.push_back(event);
            }
        }
    }

    std::sort(events.begin(), events.end(),
              [](const SubtitleEvent& a, const SubtitleEvent& b) { return a.start < b.start; });
    return events;
}

QVector<SubtitleEvent> parseSubtitleFile(const QString& path, bool* ok)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (ok)
            *ok = false;
        return {};
    }
    const QByteArray data = file.readAll();
    file.close();

    const QString content = decodeSubtitleBytes(data);
    const QString suffix = QFileInfo(path).suffix().toLower();

    QVector<SubtitleEvent> events;
    if (suffix == QStringLiteral("ass") || suffix == QStringLiteral("ssa"))
        events = parseAss(content);
    else
        events = parseSrt(content);

    if (ok)
        *ok = true;
    return events;
}

QStringList findSidecarFiles(const QString& videoPath)
{
    QStringList result;
    const QFileInfo info(videoPath);
    QDir dir(info.absolutePath());
    const QString base = info.completeBaseName().toLower();
    if (base.isEmpty())
        return result;

    const QFileInfoList entries =
        dir.entryInfoList(QStringList{QStringLiteral("*.srt"), QStringLiteral("*.ass"),
                                      QStringLiteral("*.ssa")},
                          QDir::Files | QDir::Readable, QDir::Name);
    for (const QFileInfo& entry : entries) {
        const QString name = entry.completeBaseName().toLower();
        if (name == base || name.startsWith(base + QLatin1Char('.')) ||
            name.startsWith(base + QLatin1Char('-')) ||
            name.startsWith(base + QLatin1Char('_'))) {
            result << entry.absoluteFilePath();
        }
    }
    return result;
}

struct InterruptContext {
    std::atomic<bool>* cancel = nullptr;
};

int interruptCallback(void* opaque)
{
    auto* context = static_cast<InterruptContext*>(opaque);
    return (context && context->cancel && context->cancel->load()) ? 1 : 0;
}

} // namespace

SubtitleService::SubtitleService(QObject* parent)
    : QObject(parent)
{
}

SubtitleService::~SubtitleService()
{
    cancelScans();
}

void SubtitleService::cancelScans()
{
    std::vector<std::unique_ptr<ScanJob>> jobs;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ++m_generation;
        jobs.swap(m_jobs);
    }

    for (auto& job : jobs) {
        if (job->cancel)
            job->cancel->store(true);
        if (job->thread.joinable())
            job->thread.join();
    }
}

void SubtitleService::reset()
{
    cancelScans();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_tracks.clear();
        m_videoPath.clear();
        m_activeTrack = -1;
    }

    emit tracksChanged();
    emit activeTrackChanged(-1);
}

void SubtitleService::loadForMedia(const QString& videoPath,
                                   const QVector<EmbeddedSubtitleInfo>& embeddedStreams)
{
    // Parse sidecar files before touching shared state.
    QVector<SubtitleTrack> tracks;
    const QStringList sidecars = findSidecarFiles(videoPath);
    for (const QString& sidecar : sidecars) {
        bool ok = false;
        QVector<SubtitleEvent> events = parseSubtitleFile(sidecar, &ok);
        if (!ok || events.isEmpty())
            continue;
        SubtitleTrack track;
        track.name = QFileInfo(sidecar).fileName();
        track.sourcePath = sidecar;
        track.loaded = true;
        track.events = std::move(events);
        tracks.push_back(track);
    }

    for (const EmbeddedSubtitleInfo& info : embeddedStreams) {
        SubtitleTrack track;
        track.name = info.name;
        track.language = info.language;
        track.embedded = true;
        track.streamIndex = info.streamIndex;
        tracks.push_back(track);
    }

    cancelScans();
    bool needScan = false;
    int active = -1;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_tracks = std::move(tracks);
        m_videoPath = videoPath;
        m_activeTrack = m_tracks.isEmpty() ? -1 : 0;
        active = m_activeTrack;
        if (active >= 0) {
            const SubtitleTrack& track = m_tracks.at(active);
            needScan = track.embedded && !track.loaded && !track.loading;
        }
    }

    emit tracksChanged();
    emit activeTrackChanged(active);
    if (needScan)
        startEmbeddedScan(active);
}

int SubtitleService::loadExternalFile(const QString& path)
{
    bool ok = false;
    QVector<SubtitleEvent> events = parseSubtitleFile(path, &ok);
    if (!ok || events.isEmpty()) {
        emit subtitleError(tr("无法解析字幕文件：%1").arg(QFileInfo(path).fileName()));
        return 0;
    }

    int index = -1;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        SubtitleTrack track;
        track.name = QFileInfo(path).fileName();
        track.sourcePath = path;
        track.loaded = true;
        track.events = std::move(events);
        m_tracks.push_back(track);
        index = m_tracks.size() - 1;
        if (m_activeTrack < 0)
            m_activeTrack = index;
    }

    emit tracksChanged();
    if (activeTrack() == index)
        emit activeTrackChanged(index);
    return 1;
}

int SubtitleService::trackCount() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_tracks.size();
}

QString SubtitleService::trackName(int index) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (index < 0 || index >= m_tracks.size())
        return QString();
    return m_tracks.at(index).name;
}

bool SubtitleService::trackIsLoading(int index) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (index < 0 || index >= m_tracks.size())
        return false;
    return m_tracks.at(index).loading;
}

bool SubtitleService::trackIsLoaded(int index) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (index < 0 || index >= m_tracks.size())
        return false;
    return m_tracks.at(index).loaded;
}

int SubtitleService::activeTrack() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeTrack;
}

void SubtitleService::setActiveTrack(int index)
{
    bool startScan = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (index < -1 || index >= m_tracks.size())
            return;
        if (m_activeTrack == index)
            return;
        m_activeTrack = index;
        if (index >= 0) {
            const SubtitleTrack& track = m_tracks.at(index);
            if (track.embedded && !track.loaded && !track.loading)
                startScan = true;
        }
    }

    emit activeTrackChanged(index);
    if (startScan)
        startEmbeddedScan(index);
}

QVector<SubtitleEvent> SubtitleService::eventsAt(double timeSeconds) const
{
    QVector<SubtitleEvent> result;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_activeTrack < 0 || m_activeTrack >= m_tracks.size())
        return result;

    const SubtitleTrack& track = m_tracks.at(m_activeTrack);
    for (const SubtitleEvent& event : track.events) {
        if (event.start > timeSeconds + 0.001)
            break;
        if (timeSeconds + 0.001 >= event.start && timeSeconds <= event.end + 0.001) {
            if (!event.text.isEmpty())
                result.push_back(event);
        }
    }
    return result;
}

bool SubtitleService::hasSubtitles() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeTrack >= 0 && m_activeTrack < m_tracks.size();
}

void SubtitleService::startEmbeddedScan(int trackIndex)
{
    QString path;
    int streamIndex = -1;
    int generation = 0;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (trackIndex < 0 || trackIndex >= m_tracks.size())
            return;
        SubtitleTrack& track = m_tracks[trackIndex];
        if (!track.embedded || track.loaded || track.loading)
            return;
        track.loading = true;
        path = m_videoPath;
        streamIndex = track.streamIndex;
        generation = m_generation;
    }

    if (path.isEmpty() || streamIndex < 0) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (trackIndex >= 0 && trackIndex < m_tracks.size())
            m_tracks[trackIndex].loading = false;
        return;
    }

    emit tracksChanged();

    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto job = std::make_unique<ScanJob>();
    job->cancel = cancel;
    job->thread = std::thread(&SubtitleService::scanEmbedded, this, trackIndex, generation,
                              cancel);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_jobs.push_back(std::move(job));
    }
}

void SubtitleService::scanEmbedded(int trackIndex, int generation,
                                   std::shared_ptr<std::atomic<bool>> cancel)
{
    QVector<SubtitleEvent> events;

    QString path;
    int streamIndex = -1;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (trackIndex < 0 || trackIndex >= m_tracks.size())
            return;
        path = m_videoPath;
        streamIndex = m_tracks.at(trackIndex).streamIndex;
    }

    if (!path.isEmpty() && streamIndex >= 0 && !cancel->load()) {
        AVFormatContext* fmt = nullptr;
        const QByteArray utf8Path = path.toUtf8();
        if (avformat_open_input(&fmt, utf8Path.constData(), nullptr, nullptr) >= 0) {
            InterruptContext interruptContext{cancel.get()};
            fmt->interrupt_callback.callback = interruptCallback;
            fmt->interrupt_callback.opaque = &interruptContext;

            if (avformat_find_stream_info(fmt, nullptr) >= 0 &&
                streamIndex < static_cast<int>(fmt->nb_streams)) {
                AVStream* stream = fmt->streams[streamIndex];
                const AVCodecDescriptor* descriptor =
                    avcodec_descriptor_get(stream->codecpar->codec_id);

                if (descriptor && (descriptor->props & AV_CODEC_PROP_TEXT_SUB)) {
                    const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
                    if (codec) {
                        AVCodecContext* ctx = avcodec_alloc_context3(codec);
                        if (ctx) {
                            avcodec_parameters_to_context(ctx, stream->codecpar);
                            ctx->pkt_timebase = stream->time_base;
                            if (avcodec_open2(ctx, codec, nullptr) >= 0) {
                                AVPacket* packet = av_packet_alloc();
                                while (packet && !cancel->load() &&
                                       av_read_frame(fmt, packet) >= 0) {
                                    if (packet->stream_index == streamIndex) {
                                        AVSubtitle subtitle{};
                                        int got = 0;
                                        const int ret = avcodec_decode_subtitle2(
                                            ctx, &subtitle, &got, packet);
                                        if (ret >= 0 && got) {
                                            double packetTime = 0.0;
                                            if (packet->pts != AV_NOPTS_VALUE)
                                                packetTime = packet->pts *
                                                             av_q2d(stream->time_base);
                                            for (unsigned int i = 0;
                                                 i < subtitle.num_rects; ++i) {
                                                AVSubtitleRect* rect = subtitle.rects[i];
                                                if (!rect)
                                                    continue;
                                                if (rect->ass &&
                                                    std::strstr(rect->ass, "Dialogue:")) {
                                                    SubtitleEvent event = parseAssDialogue(
                                                        QString::fromUtf8(rect->ass), 384.0,
                                                        288.0, QHash<QString, AssStyle>{});
                                                    if (!event.text.isEmpty())
                                                        events.push_back(event);
                                                } else if (rect->text) {
                                                    SubtitleEvent event;
                                                    event.start =
                                                        packetTime +
                                                        subtitle.start_display_time / 1000.0;
                                                    event.end =
                                                        packetTime +
                                                        subtitle.end_display_time / 1000.0;
                                                    if (event.end <= event.start)
                                                        event.end = event.start + 2.0;
                                                    event.text = applyInlineTags(
                                                        QString::fromUtf8(rect->text), event,
                                                        384.0, 288.0);
                                                    if (!event.text.isEmpty())
                                                        events.push_back(event);
                                                }
                                            }
                                            avsubtitle_free(&subtitle);
                                        }
                                    }
                                    av_packet_unref(packet);
                                }
                                av_packet_free(&packet);
                            }
                            avcodec_free_context(&ctx);
                        }
                    }
                }
            }
            avformat_close_input(&fmt);
        }
    }

    if (cancel->load())
        return;

    std::sort(events.begin(), events.end(),
              [](const SubtitleEvent& a, const SubtitleEvent& b) { return a.start < b.start; });

    QMetaObject::invokeMethod(
        this,
        [this, generation, trackIndex, events = std::move(events)]() mutable {
            applyScanResult(generation, trackIndex, std::move(events));
        },
        Qt::QueuedConnection);
}

void SubtitleService::applyScanResult(int generation, int trackIndex,
                                      QVector<SubtitleEvent> events)
{
    bool accepted = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (generation != m_generation)
            return;
        if (trackIndex < 0 || trackIndex >= m_tracks.size())
            return;
        SubtitleTrack& track = m_tracks[trackIndex];
        track.events = std::move(events);
        track.loaded = true;
        track.loading = false;
        accepted = true;
    }

    if (!accepted)
        return;

    emit tracksChanged();
    if (activeTrack() == trackIndex)
        emit activeTrackChanged(trackIndex);
}
