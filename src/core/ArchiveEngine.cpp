#include "core/ArchiveEngine.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

namespace {

constexpr int kListTimeoutMs = 30000;

// 压缩包内认为可播放的扩展名：视频与音频都交给播放器。
const QSet<QString>& playableExtensions()
{
    static const QSet<QString> extensions = {
        QStringLiteral("mp4"),  QStringLiteral("mkv"),  QStringLiteral("avi"),
        QStringLiteral("mov"),  QStringLiteral("wmv"),  QStringLiteral("flv"),
        QStringLiteral("webm"), QStringLiteral("ts"),   QStringLiteral("m2ts"),
        QStringLiteral("m4v"),  QStringLiteral("mpg"),  QStringLiteral("mpeg"),
        QStringLiteral("3gp"),  QStringLiteral("ogv"),  QStringLiteral("rmvb"),
        QStringLiteral("vob"),  QStringLiteral("mts"),  QStringLiteral("m2t"),
        QStringLiteral("f4v"),  QStringLiteral("asf"),  QStringLiteral("rm"),
        QStringLiteral("mp3"),  QStringLiteral("aac"),  QStringLiteral("flac"),
        QStringLiteral("wav"),  QStringLiteral("m4a"),  QStringLiteral("ogg"),
        QStringLiteral("opus"), QStringLiteral("wma"),  QStringLiteral("ape"),
        QStringLiteral("ac3"),  QStringLiteral("dts"),  QStringLiteral("mka"),
        QStringLiteral("amr"),
    };
    return extensions;
}

bool isPlayableName(const QString& path)
{
    return playableExtensions().contains(QFileInfo(path).suffix().toLower());
}

// 优先用随包的 7z.exe，其次找系统安装的 7-Zip，最后看 PATH。
QString find7zTool()
{
    static const QString cached = [] {
        const QString appDir = QCoreApplication::applicationDirPath();
        const QStringList bundled = {
            appDir + QStringLiteral("/7z.exe"),
            appDir + QStringLiteral("/7za.exe"),
        };
        for (const QString& candidate : bundled) {
            if (QFileInfo::exists(candidate))
                return candidate;
        }

#ifdef Q_OS_WIN
        const QStringList installed = {
            QStringLiteral("C:/Program Files/7-Zip/7z.exe"),
            QStringLiteral("C:/Program Files (x86)/7-Zip/7z.exe"),
        };
        for (const QString& candidate : installed) {
            if (QFileInfo::exists(candidate))
                return candidate;
        }
        // 7-Zip 安装时会把目录写进注册表，装在非默认盘也能找到。
        QSettings registry(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\7-Zip"),
                           QSettings::NativeFormat);
        for (const QString& key : { QStringLiteral("Path64"), QStringLiteral("Path") }) {
            const QString dir = registry.value(key).toString();
            if (dir.isEmpty())
                continue;
            const QString candidate = QDir(dir).filePath(QStringLiteral("7z.exe"));
            if (QFileInfo::exists(candidate))
                return candidate;
        }
#endif

        for (const QString& name : { QStringLiteral("7z"), QStringLiteral("7za") }) {
            const QString candidate = QStandardPaths::findExecutable(name);
            if (!candidate.isEmpty())
                return candidate;
        }
        return QString();
    }();
    return cached;
}

QString cacheDirectory()
{
    QString root = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (root.isEmpty())
        root = QDir::tempPath() + QStringLiteral("/MatrixPlayer");
    return root + QStringLiteral("/archives");
}

// 解压结果按「压缩包路径 + 条目 + 大小 + 修改时间」缓存，压缩包换掉后自动失效。
QString cachePathForEntry(const QString& archivePath, const ArchiveEngine::File& file)
{
    const QFileInfo archiveInfo(archivePath);
    QByteArray key = archivePath.toUtf8();
    key += '|';
    key += file.path.toUtf8();
    key += '|';
    key += QByteArray::number(file.length);
    key += '|';
    key += QByteArray::number(archiveInfo.lastModified().toMSecsSinceEpoch());

    QString suffix = QFileInfo(file.path).suffix().toLower();
    if (suffix.isEmpty())
        suffix = QStringLiteral("bin");
    const QString hash =
        QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex());
    return QDir(cacheDirectory()).filePath(hash + QLatin1Char('.') + suffix);
}

QString friendlyError(const QByteArray& output)
{
    const QString text = QString::fromUtf8(output).trimmed();
    if (text.contains(QStringLiteral("Wrong password"), Qt::CaseInsensitive))
        return QStringLiteral("压缩包已加密，暂不支持需要密码的压缩包");
    if (text.contains(QStringLiteral("Data Error"), Qt::CaseInsensitive) ||
        text.contains(QStringLiteral("CRC"), Qt::CaseInsensitive))
        return QStringLiteral("压缩包数据损坏，无法解压");
    if (text.contains(QStringLiteral("Can not open the file as"), Qt::CaseInsensitive) ||
        text.contains(QStringLiteral("is not archive"), Qt::CaseInsensitive))
        return QStringLiteral("无法识别的压缩包格式");
    return QStringLiteral("解压失败，请确认文件完整");
}

} // namespace

ArchiveEngine::ArchiveEngine(QObject* parent)
    : QObject(parent)
{
    m_timeout = new QTimer(this);
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this] {
        if (!m_process)
            return;
        cancelProcess();
        m_active = false;
        emit failed(QStringLiteral("读取压缩包超时"));
    });
}

ArchiveEngine::~ArchiveEngine()
{
    stop();
}

bool ArchiveEngine::looksLikeArchive(const QString& path)
{
    static const QSet<QString> extensions = {
        QStringLiteral("zip"),
        QStringLiteral("rar"),
        QStringLiteral("7z"),
    };
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty())
        return false;
    return extensions.contains(QFileInfo(trimmed).suffix().toLower());
}

QString ArchiveEngine::displayName(const QString& path)
{
    const QFileInfo info(path.trimmed());
    const QString name = info.completeBaseName().trimmed();
    return name.isEmpty() ? info.fileName() : name;
}

void ArchiveEngine::open(const QString& archivePath)
{
    stop();
    m_archivePath = QFileInfo(archivePath.trimmed()).absoluteFilePath();
    m_title = displayName(m_archivePath);

    if (!QFileInfo::exists(m_archivePath)) {
        fail(QStringLiteral("压缩包不存在：%1").arg(m_archivePath));
        return;
    }
    if (find7zTool().isEmpty()) {
        fail(QStringLiteral("未找到解压组件 7z.exe，请确认安装包完整"));
        return;
    }

    m_active = true;
    emit statusMessage(QStringLiteral("正在读取压缩包…"));
    startList();
}

void ArchiveEngine::startList()
{
    m_listing = true;
    m_files.clear();
    m_selectedFileIndex = -1;
    m_errorOutput.clear();

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    m_process->setProgram(find7zTool());
    // -slt 输出逐项键值，-ba 去掉表头；-sccUTF-8 保证文件名按 UTF-8 返回。
    m_process->setArguments({
        QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("-ba"),
        QStringLiteral("-sccUTF-8"), QStringLiteral("-bd"),
        // -p 空密码：避免加密压缩包弹出控制台密码提示而卡住进程。
        QStringLiteral("-p"), m_archivePath,
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_process)
            return;
        cancelProcess();
        m_active = false;
        emit failed(QStringLiteral("无法启动 7z.exe，请检查安装包或系统权限"));
    });
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int, QProcess::ExitStatus) { handleListFinished(); });
    m_process->start();
    m_process->closeWriteChannel();
    m_timeout->start(kListTimeoutMs);
}

void ArchiveEngine::handleListFinished()
{
    m_timeout->stop();
    if (!m_process || !m_listing)
        return;

    const QByteArray output = m_process->readAllStandardOutput();
    const QByteArray errors = m_process->readAllStandardError();
    const int exitCode = m_process->exitCode();
    const bool normal = m_process->exitStatus() == QProcess::NormalExit;
    cancelProcess();
    m_listing = false;

    if (!normal || exitCode != 0) {
        m_active = false;
        emit failed(friendlyError(errors.isEmpty() ? output : errors));
        return;
    }

    // 条目之间用空行分隔，逐块读取 Path / Size / Folder 三个字段。
    QList<File> files;
    QString path;
    qint64 length = 0;
    bool folder = false;
    bool encrypted = false;
    const auto commit = [&] {
        if (!path.isEmpty() && !folder && isPlayableName(path)) {
            File file;
            file.path = path;
            file.length = length;
            files.append(file);
        } else if (!path.isEmpty() && encrypted && isPlayableName(path)) {
            // 加密条目仍然列出，真正解压时再给出明确提示。
            File file;
            file.path = path;
            file.length = length;
            files.append(file);
        }
        path.clear();
        length = 0;
        folder = false;
        encrypted = false;
    };

    const QList<QByteArray> lines = output.split('\n');
    for (QByteArray line : lines) {
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.trimmed().isEmpty()) {
            commit();
            continue;
        }
        const int split = line.indexOf(" = ");
        if (split < 0)
            continue;
        const QString key = QString::fromUtf8(line.left(split));
        const QString value = QString::fromUtf8(line.mid(split + 3));
        if (key == QStringLiteral("Path"))
            path = value;
        else if (key == QStringLiteral("Size"))
            length = value.toLongLong();
        else if (key == QStringLiteral("Folder"))
            folder = value == QStringLiteral("+");
        else if (key == QStringLiteral("Encrypted"))
            encrypted = value == QStringLiteral("+");
    }
    commit();

    if (files.isEmpty()) {
        m_active = false;
        emit failed(QStringLiteral("压缩包内没有找到可播放的音视频文件"));
        return;
    }

    m_files = files;
    emit metadataReady(m_title, m_files);
}

void ArchiveEngine::play(int index)
{
    if (index < 0 || index >= m_files.size())
        return;
    cancelProcess();
    m_errorOutput.clear();
    m_selectedFileIndex = index;

    const File file = m_files.at(index);
    m_outputPath = cachePathForEntry(m_archivePath, file);
    const QFileInfo cached(m_outputPath);
    if (cached.exists() && cached.size() > 0 &&
        (file.length <= 0 || cached.size() == file.length)) {
        emit progress(100);
        // 信号走直连时形参是对 m_outputPath 的引用，槽里 stop() 会把成员清空，
        // 必须在发射时拷贝一份，否则槽随后拿到的是空路径。
        emit ready(QString(m_outputPath), QFileInfo(file.path).fileName());
        return;
    }

    if (find7zTool().isEmpty()) {
        emit failed(QStringLiteral("未找到解压组件 7z.exe，请确认安装包完整"));
        return;
    }
    if (!QDir().mkpath(QFileInfo(m_outputPath).absolutePath())) {
        emit failed(QStringLiteral("无法创建解压缓存目录"));
        return;
    }

    m_output = new QFile(m_outputPath);
    if (!m_output->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete m_output;
        m_output = nullptr;
        emit failed(QStringLiteral("无法写入解压缓存文件"));
        return;
    }
    m_written = 0;
    m_expected = file.length;
    m_lastPercent = -1;
    emit progress(-1);
    emit statusMessage(QStringLiteral("正在解压 %1…").arg(QFileInfo(file.path).fileName()));

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    m_process->setProgram(find7zTool());
    // x -so：把条目内容写到标准输出，由播放器自己保存，避免处理压缩包内的路径。
    m_process->setArguments({
        QStringLiteral("x"), QStringLiteral("-so"), QStringLiteral("-y"),
        QStringLiteral("-bd"), QStringLiteral("-bb0"), QStringLiteral("-sccUTF-8"),
        QStringLiteral("-spd"), QStringLiteral("-p"), QStringLiteral("--"),
        m_archivePath, file.path,
    });
    connect(m_process, &QProcess::readyReadStandardOutput, this,
            &ArchiveEngine::handleExtractData);
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        if (!m_process)
            return;
        m_errorOutput += m_process->readAllStandardError();
        if (m_errorOutput.size() > 8192)
            m_errorOutput = m_errorOutput.right(8192);
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_process)
            return;
        cancelProcess();
        if (m_output) {
            m_output->close();
            m_output->remove();
            delete m_output;
            m_output = nullptr;
        }
        emit failed(QStringLiteral("无法启动 7z.exe，请检查安装包或系统权限"));
    });
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int, QProcess::ExitStatus) { handleExtractFinished(); });
    m_process->start();
    m_process->closeWriteChannel();
}

void ArchiveEngine::handleExtractData()
{
    if (!m_process || !m_output)
        return;
    const QByteArray chunk = m_process->readAllStandardOutput();
    if (chunk.isEmpty())
        return;
    const qint64 written = m_output->write(chunk);
    if (written > 0)
        m_written += written;
    if (m_expected > 0) {
        const int percent =
            static_cast<int>(qMin<qint64>(100, m_written * 100 / m_expected));
        if (percent != m_lastPercent) {
            m_lastPercent = percent;
            emit progress(percent);
        }
    }
}

void ArchiveEngine::handleExtractFinished()
{
    if (!m_process || !m_output)
        return;

    // 先把进程缓冲里剩下的数据全部落盘。
    handleExtractData();
    m_errorOutput += m_process->readAllStandardError();
    const QByteArray errors = m_errorOutput;
    const int exitCode = m_process->exitCode();
    const bool normal = m_process->exitStatus() == QProcess::NormalExit;
    cancelProcess();

    m_output->flush();
    m_output->close();
    const qint64 size = m_output->size();
    const bool sizeOk = size > 0 && (m_expected <= 0 || size == m_expected);
    if (!normal || exitCode != 0 || !sizeOk) {
        const QString path = m_outputPath;
        delete m_output;
        m_output = nullptr;
        QFile::remove(path);
        emit failed(friendlyError(errors));
        return;
    }
    delete m_output;
    m_output = nullptr;

    emit progress(100);
    // 同 play() 的缓存命中分支：拷贝后再发射，避免直连槽里 stop() 清空成员。
    emit ready(QString(m_outputPath),
               m_selectedFileIndex >= 0 && m_selectedFileIndex < m_files.size()
                   ? QFileInfo(m_files.at(m_selectedFileIndex).path).fileName()
                   : m_title);
}

void ArchiveEngine::fail(const QString& message)
{
    resetState();
    emit failed(message);
}

void ArchiveEngine::stop()
{
    cancelProcess();
    // 中断解压时缓存文件不完整，直接丢掉，下次重新解压。
    if (m_output) {
        const QString path = m_outputPath;
        m_output->close();
        delete m_output;
        m_output = nullptr;
        if (!path.isEmpty())
            QFile::remove(path);
    }
    resetState();
}

void ArchiveEngine::resetState()
{
    m_active = false;
    m_listing = false;
    m_files.clear();
    m_selectedFileIndex = -1;
    m_written = 0;
    m_expected = 0;
    m_lastPercent = -1;
    m_errorOutput.clear();
    m_archivePath.clear();
    m_title.clear();
    m_outputPath.clear();
}

void ArchiveEngine::cancelProcess()
{
    m_timeout->stop();
    if (!m_process)
        return;
    QProcess* process = m_process;
    m_process = nullptr;
    process->disconnect(this);
    if (process->state() != QProcess::NotRunning) {
        process->kill();
        process->waitForFinished(1000);
    }
    process->deleteLater();
}
