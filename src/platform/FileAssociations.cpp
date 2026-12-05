#include "platform/FileAssociations.h"

#include <QCoreApplication>
#include <QDir>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <QSettings>
#endif

namespace FileAssociations {

namespace {

#ifdef Q_OS_WIN

QString classesRoot()
{
    return QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes");
}

QString currentExePath()
{
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
}

QString expectedOpenCommand()
{
    // 与安装器写入的命令保持一致："<exe>" "%1"
    return QStringLiteral("\"%1\" \"%2\"").arg(currentExePath(), QStringLiteral("%1"));
}

void notifyShell()
{
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

bool hasError(const QSettings& settings, QString* error, const QString& action)
{
    if (settings.status() == QSettings::NoError)
        return false;
    if (error)
        *error = QStringLiteral("%1失败，请检查是否有权限写入注册表。").arg(action);
    return true;
}

#endif

} // namespace

QStringList videoExtensions()
{
    static const QStringList extensions = {
        QStringLiteral("mp4"),  QStringLiteral("mkv"),  QStringLiteral("avi"),
        QStringLiteral("flv"),  QStringLiteral("mov"),  QStringLiteral("ts"),
        QStringLiteral("m2ts"), QStringLiteral("mts"),  QStringLiteral("webm"),
        QStringLiteral("rmvb"), QStringLiteral("rm"),   QStringLiteral("wmv"),
        QStringLiteral("m4v"),  QStringLiteral("mpg"),  QStringLiteral("mpeg"),
        QStringLiteral("3gp"),  QStringLiteral("ogv"),  QStringLiteral("vob"),
        QStringLiteral("asf"),  QStringLiteral("f4v"),
    };
    return extensions;
}

QString progId()
{
    return QStringLiteral("MatrixPlayer.Video");
}

bool isSupported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool isAssociated()
{
#ifdef Q_OS_WIN
    // 用 HKCR 合并视图读取，安装器写 HKCU、旧版本可能写 HKLM 都能识别。
    QSettings classes(QStringLiteral("HKEY_CLASSES_ROOT"), QSettings::NativeFormat);
    const QString prog = progId();
    if (classes.value(prog + QStringLiteral("/shell/open/command/Default"))
            .toString()
            .compare(expectedOpenCommand(), Qt::CaseInsensitive) != 0) {
        return false;
    }
    const QStringList extensions = videoExtensions();
    for (const QString& extension : extensions) {
        const QString value =
            classes.value(QLatin1Char('.') + extension + QStringLiteral("/Default"))
                .toString();
        if (value.compare(prog, Qt::CaseInsensitive) != 0)
            return false;
    }
    return true;
#else
    return false;
#endif
}

bool associateAll(QString* error)
{
#ifdef Q_OS_WIN
    const QString prog = progId();
    const QString typeName = QStringLiteral("矩阵播放器 视频文件");
    const QString icon = QStringLiteral("\"%1\",0").arg(currentExePath());

    QSettings classes(classesRoot(), QSettings::NativeFormat);
    classes.setValue(prog + QStringLiteral("/Default"), typeName);
    classes.setValue(prog + QStringLiteral("/FriendlyTypeName"), typeName);
    classes.setValue(prog + QStringLiteral("/DefaultIcon/Default"), icon);
    classes.setValue(prog + QStringLiteral("/shell/open/command/Default"),
                     expectedOpenCommand());
    for (const QString& extension : videoExtensions()) {
        const QString key = QLatin1Char('.') + extension;
        classes.setValue(key + QStringLiteral("/Default"), prog);
        classes.setValue(key + QStringLiteral("/OpenWithProgids/") + prog, QString());
    }
    classes.sync();
    if (hasError(classes, error, QStringLiteral("写入文件关联")))
        return false;

    // 注册到「默认应用」列表，方便用户在系统中手动切换默认播放器。
    QSettings capabilities(QStringLiteral("HKEY_CURRENT_USER\\Software\\MatrixPlayer\\Capabilities"),
                           QSettings::NativeFormat);
    capabilities.setValue(QStringLiteral("ApplicationName"), QStringLiteral("矩阵播放器"));
    capabilities.setValue(QStringLiteral("ApplicationDescription"),
                          QStringLiteral("轻量高性能视频播放器"));
    capabilities.setValue(QStringLiteral("ApplicationIcon"), icon);
    for (const QString& extension : videoExtensions())
        capabilities.setValue(QStringLiteral("FileAssociations/.") + extension, prog);
    capabilities.sync();
    if (hasError(capabilities, error, QStringLiteral("注册默认应用")))
        return false;

    QSettings registered(QStringLiteral("HKEY_CURRENT_USER\\Software\\RegisteredApplications"),
                         QSettings::NativeFormat);
    registered.setValue(QStringLiteral("MatrixPlayer"),
                        QStringLiteral("Software\\MatrixPlayer\\Capabilities"));
    registered.sync();
    if (hasError(registered, error, QStringLiteral("注册默认应用")))
        return false;

    notifyShell();
    return true;
#else
    Q_UNUSED(error);
    return false;
#endif
}

bool disassociateAll(QString* error)
{
#ifdef Q_OS_WIN
    const QString prog = progId();

    QSettings classes(classesRoot(), QSettings::NativeFormat);
    classes.remove(prog);
    for (const QString& extension : videoExtensions()) {
        const QString key = QLatin1Char('.') + extension;
        if (classes.value(key + QStringLiteral("/Default"))
                .toString()
                .compare(prog, Qt::CaseInsensitive) == 0) {
            classes.remove(key + QStringLiteral("/Default"));
        }
        classes.remove(key + QStringLiteral("/OpenWithProgids/") + prog);
    }
    classes.sync();
    if (hasError(classes, error, QStringLiteral("取消文件关联")))
        return false;

    QSettings software(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat);
    software.remove(QStringLiteral("MatrixPlayer/Capabilities"));
    software.sync();

    QSettings registered(QStringLiteral("HKEY_CURRENT_USER\\Software\\RegisteredApplications"),
                         QSettings::NativeFormat);
    registered.remove(QStringLiteral("MatrixPlayer"));
    registered.sync();

    notifyShell();
    return true;
#else
    Q_UNUSED(error);
    return false;
#endif
}

} // namespace FileAssociations
