#include "core/PlaylistManager.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSet>
#include <QUrl>

#include <algorithm>

namespace {

int naturalCompare(const QString& left, const QString& right)
{
    int i = 0;
    int j = 0;
    while (i < left.size() && j < right.size()) {
        const QChar lc = left.at(i);
        const QChar rc = right.at(j);
        if (lc.isDigit() && rc.isDigit()) {
            int li = i;
            int rj = j;
            while (li < left.size() && left.at(li).isDigit())
                ++li;
            while (rj < right.size() && right.at(rj).isDigit())
                ++rj;
            const QString ln = left.mid(i, li - i);
            const QString rn = right.mid(j, rj - j);
            const qlonglong lv = ln.toLongLong();
            const qlonglong rv = rn.toLongLong();
            if (lv != rv)
                return lv < rv ? -1 : 1;
            if (ln.size() != rn.size())
                return ln.size() < rn.size() ? -1 : 1;
            i = li;
            j = rj;
            continue;
        }
        const QChar l = lc.toLower();
        const QChar r = rc.toLower();
        if (l != r)
            return l < r ? -1 : 1;
        ++i;
        ++j;
    }
    return (left.size() - i) - (right.size() - j);
}

} // namespace

PlaylistManager::PlaylistManager(QObject* parent)
    : QObject(parent)
{
}

QStringList PlaylistManager::videoFilters()
{
    return {
        QStringLiteral("*.mp4"),  QStringLiteral("*.mkv"),  QStringLiteral("*.avi"),
        QStringLiteral("*.mov"),  QStringLiteral("*.wmv"),  QStringLiteral("*.flv"),
        QStringLiteral("*.webm"), QStringLiteral("*.ts"),   QStringLiteral("*.m2ts"),
        QStringLiteral("*.m4v"),  QStringLiteral("*.mpg"),  QStringLiteral("*.mpeg"),
        QStringLiteral("*.3gp"),  QStringLiteral("*.ogv"),  QStringLiteral("*.rmvb"),
        QStringLiteral("*.m3u8"), QStringLiteral("*.m3u"),
    };
}

QStringList PlaylistManager::audioFilters()
{
    return {
        QStringLiteral("*.mp3"),  QStringLiteral("*.flac"), QStringLiteral("*.wav"),
        QStringLiteral("*.aac"),  QStringLiteral("*.m4a"),  QStringLiteral("*.ape"),
        QStringLiteral("*.ogg"),  QStringLiteral("*.oga"),  QStringLiteral("*.opus"),
        QStringLiteral("*.wma"),  QStringLiteral("*.aiff"), QStringLiteral("*.aif"),
        QStringLiteral("*.mka"),
    };
}

QStringList PlaylistManager::mediaFilters()
{
    return videoFilters() + audioFilters();
}

QStringList PlaylistManager::imageFilters()
{
    return {
        QStringLiteral("*.png"),  QStringLiteral("*.jpg"),  QStringLiteral("*.jpeg"),
        QStringLiteral("*.jfif"), QStringLiteral("*.bmp"),  QStringLiteral("*.gif"),
        QStringLiteral("*.webp"), QStringLiteral("*.tif"),  QStringLiteral("*.tiff"),
        QStringLiteral("*.ico"),  QStringLiteral("*.ppm"),  QStringLiteral("*.pgm"),
        QStringLiteral("*.pbm"),  QStringLiteral("*.xbm"),  QStringLiteral("*.xpm"),
    };
}

QStringList PlaylistManager::archiveFilters()
{
    return {
        QStringLiteral("*.zip"),
        QStringLiteral("*.rar"),
        QStringLiteral("*.7z"),
    };
}

bool PlaylistManager::isArchiveFile(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    for (const QString& filter : archiveFilters()) {
        if (suffix == filter.mid(2))
            return true;
    }
    return false;
}

bool PlaylistManager::isNetworkUrl(const QString& path)
{
    const QUrl url(path);
    const QString scheme = url.scheme().toLower();
    // magnet: 没有 host（信息都在查询参数里），不能走下面的 host 判定。
    if (scheme == QStringLiteral("magnet"))
        return url.isValid() && path.startsWith(QStringLiteral("magnet:"), Qt::CaseInsensitive);
    if (!url.isValid() || url.host().isEmpty())
        return false;
    return scheme == QStringLiteral("http") || scheme == QStringLiteral("https") ||
           scheme == QStringLiteral("rtsp") || scheme == QStringLiteral("rtmp") ||
           scheme == QStringLiteral("rtsps") || scheme == QStringLiteral("mms");
}

bool PlaylistManager::isVideoFile(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    static const QSet<QString> extensions = [] {
        QSet<QString> set;
        for (const QString& filter : videoFilters())
            set.insert(filter.mid(2));
        return set;
    }();
    return extensions.contains(suffix);
}

bool PlaylistManager::isAudioFile(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    static const QSet<QString> extensions = [] {
        QSet<QString> set;
        for (const QString& filter : audioFilters())
            set.insert(filter.mid(2));
        return set;
    }();
    return extensions.contains(suffix);
}

bool PlaylistManager::isMediaFile(const QString& path)
{
    return isVideoFile(path) || isAudioFile(path);
}

bool PlaylistManager::isImageFile(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix.isEmpty())
        return false;
    static const QSet<QString> extensions = [] {
        QSet<QString> set;
        for (const QString& filter : imageFilters())
            set.insert(filter.mid(2));
        return set;
    }();
    return extensions.contains(suffix);
}

void PlaylistManager::setFiles(const QStringList& files)
{
    QStringList unique;
    QSet<QString> seen;
    for (const QString& file : files) {
        const bool network = isNetworkUrl(file);
        const QString absolute = network ? file.trimmed() : QFileInfo(file).absoluteFilePath();
        if (!seen.contains(absolute) && (network || QFileInfo::exists(absolute))) {
            seen.insert(absolute);
            unique << absolute;
        }
    }

    m_files = unique;
    m_current = -1;
    emit playlistChanged();
    emit currentChanged(-1);
}

int PlaylistManager::addFile(const QString& file)
{
    const bool network = isNetworkUrl(file);
    const QString absolute = network ? file.trimmed() : QFileInfo(file).absoluteFilePath();
    const bool torrent = absolute.endsWith(QStringLiteral(".torrent"), Qt::CaseInsensitive);
    const bool playable =
        isMediaFile(absolute) || torrent || isArchiveFile(absolute);
    if (!network && (!QFileInfo::exists(absolute) || !playable))
        return -1;

    const int existing = m_files.indexOf(absolute);
    if (existing >= 0)
        return existing;

    m_files << absolute;
    emit playlistChanged();
    return m_files.size() - 1;
}

int PlaylistManager::addFiles(const QStringList& files)
{
    int lastAdded = -1;
    bool changed = false;
    QSet<QString> seen(m_files.begin(), m_files.end());

    for (const QString& file : files) {
        const bool network = isNetworkUrl(file);
        const QString absolute = network ? file.trimmed() : QFileInfo(file).absoluteFilePath();
        const bool torrent = absolute.endsWith(QStringLiteral(".torrent"), Qt::CaseInsensitive);
        const bool playable =
            isMediaFile(absolute) || torrent || isArchiveFile(absolute);
        if (!network && (!QFileInfo::exists(absolute) || !playable))
            continue;
        if (seen.contains(absolute))
            continue;
        seen.insert(absolute);
        m_files << absolute;
        lastAdded = m_files.size() - 1;
        changed = true;
    }

    if (changed)
        emit playlistChanged();
    return lastAdded;
}

int PlaylistManager::scanDirectory(const QString& directory, bool recursive)
{
    QStringList found;
    QDirIterator::IteratorFlags flags =
        recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags;
    QDirIterator it(directory, mediaFilters(), QDir::Files | QDir::Readable, flags);
    while (it.hasNext())
        found << it.next();

    found.sort(Qt::CaseInsensitive);
    if (found.isEmpty())
        return 0;

    // 追加到已有列表，保留原有条目并去重；返回本次新增数量。
    const int before = m_files.size();
    addFiles(found);
    return m_files.size() - before;
}

void PlaylistManager::clear()
{
    if (m_files.isEmpty() && m_current < 0)
        return;
    m_files.clear();
    m_current = -1;
    emit playlistChanged();
    emit currentChanged(-1);
}

QString PlaylistManager::fileAt(int index) const
{
    if (index < 0 || index >= m_files.size())
        return QString();
    return m_files.at(index);
}

void PlaylistManager::setCurrentIndex(int index)
{
    if (index < -1 || index >= m_files.size())
        return;
    if (m_current == index)
        return;
    m_current = index;
    emit currentChanged(index);
}

void PlaylistManager::setCurrentPath(const QString& path)
{
    const QString absolute = QFileInfo(path).absoluteFilePath();
    setCurrentIndex(m_files.indexOf(absolute));
}

QString PlaylistManager::currentFile() const
{
    return fileAt(m_current);
}

int PlaylistManager::nextIndex(bool autoAdvance) const
{
    if (m_files.isEmpty())
        return -1;

    const int count = m_files.size();
    if (!autoAdvance)
        return (m_current + 1) % count;

    switch (m_loop) {
    case LoopMode::SingleLoop:
        return m_current >= 0 ? m_current : 0;
    case LoopMode::SinglePlay:
        return -1;
    case LoopMode::Random: {
        if (count <= 1)
            return m_current >= 0 ? m_current : 0;
        int index = m_current;
        while (index == m_current)
            index = QRandomGenerator::global()->bounded(count);
        return index;
    }
    case LoopMode::Sequential:
    case LoopMode::ListLoop:
    default: {
        const int next = m_current + 1;
        if (next >= count)
            return m_loop == LoopMode::ListLoop ? 0 : -1;
        return next;
    }
    }
}

int PlaylistManager::previousIndex() const
{
    if (m_files.isEmpty())
        return -1;
    const int previous = m_current - 1;
    if (previous < 0)
        return m_files.size() - 1;
    return previous;
}

void PlaylistManager::setLoopMode(LoopMode mode)
{
    m_loop = mode;
}

void PlaylistManager::removeAt(int index)
{
    if (index < 0 || index >= m_files.size())
        return;

    m_files.removeAt(index);
    if (m_current == index)
        m_current = -1;
    else if (m_current > index)
        --m_current;

    emit playlistChanged();
    emit currentChanged(m_current);
}

void PlaylistManager::sortFiles(bool ascending)
{
    if (m_files.size() < 2)
        return;

    const QString currentPath = currentFile();
    std::stable_sort(m_files.begin(), m_files.end(), [](const QString& a, const QString& b) {
        const QFileInfo infoA(a);
        const QFileInfo infoB(b);
        const QString nameA = infoA.isFile() ? infoA.fileName() : QUrl(a).fileName();
        const QString nameB = infoB.isFile() ? infoB.fileName() : QUrl(b).fileName();
        return naturalCompare(nameA, nameB) < 0;
    });
    if (!ascending)
        std::reverse(m_files.begin(), m_files.end());

    if (!currentPath.isEmpty())
        m_current = m_files.indexOf(currentPath);

    emit playlistChanged();
}
