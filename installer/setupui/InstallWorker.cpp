#include "InstallWorker.h"

#include <QDir>
#include <QProcess>
#include <QTimer>

#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

InstallWorker::InstallWorker(const QString& payloadExe, QObject* parent)
    : QObject(parent)
    , m_payloadExe(payloadExe)
{
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(200);
    connect(m_pollTimer, &QTimer::timeout, this, &InstallWorker::poll);
}

void InstallWorker::installElevated(const QString& dir, bool associateVideo)
{
    m_cancelled = false;
#ifdef Q_OS_WIN
    if (m_payloadExe.isEmpty()) {
        emit failed(QStringLiteral("找不到安装程序本体，无法继续安装。"));
        return;
    }

    const QString assoc = associateVideo ? QStringLiteral("/ASSOC=1")
                                         : QStringLiteral("/ASSOC=0");
    const QString parameters =
        QStringLiteral("/S %1 /D=").arg(assoc) + QDir::toNativeSeparators(dir);

    SHELLEXECUTEINFOW info;
    ZeroMemory(&info, sizeof(info));
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = reinterpret_cast<LPCWSTR>(m_payloadExe.utf16());
    info.lpParameters = reinterpret_cast<LPCWSTR>(parameters.utf16());
    info.nShow = SW_HIDE;

    if (!ShellExecuteExW(&info)) {
        const DWORD error = GetLastError();
        if (error == ERROR_CANCELLED)
            emit denied();
        else
            emit failed(QStringLiteral("无法启动安装程序（错误码 %1）。").arg(error));
        return;
    }

    if (!info.hProcess) {
        emit failed(QStringLiteral("安装进程启动失败。"));
        return;
    }

    emit launched();
    beginPolling(reinterpret_cast<quintptr>(info.hProcess));
#else
    Q_UNUSED(dir);
    emit failed(QStringLiteral("当前平台不支持提权安装。"));
#endif
}

void InstallWorker::installLocal(const QString& dir, bool associateVideo)
{
    m_cancelled = false;
    if (m_payloadExe.isEmpty()) {
        emit failed(QStringLiteral("找不到安装程序本体，无法继续安装。"));
        return;
    }

    if (m_local) {
        m_local->deleteLater();
        m_local = nullptr;
    }

    m_local = new QProcess(this);
    m_local->setProgram(m_payloadExe);
    m_local->setArguments({QStringLiteral("/S"),
                           associateVideo ? QStringLiteral("/ASSOC=1")
                                          : QStringLiteral("/ASSOC=0"),
                           QStringLiteral("/USER"),
                           QStringLiteral("/D=") + QDir::toNativeSeparators(dir)});
    m_local->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_local, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            emit failed(QStringLiteral("无法启动安装程序本体。"));
    });
    connect(m_local, &QProcess::started, this, &InstallWorker::launched);
    connect(m_local,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus status) {
                if (m_cancelled)
                    return;
                if (status == QProcess::NormalExit)
                    emit finished(exitCode);
                else
                    emit failed(QStringLiteral("安装进程异常终止。"));
            });

    m_local->start();
}

void InstallWorker::cancel()
{
    if (m_cancelled)
        return;
    m_cancelled = true;

#ifdef Q_OS_WIN
    if (m_process) {
        m_pollTimer->stop();
        TerminateProcess(reinterpret_cast<HANDLE>(m_process), 1);
        CloseHandle(reinterpret_cast<HANDLE>(m_process));
        m_process = nullptr;
    }
#endif

    if (m_local) {
        m_local->kill();
        m_local->deleteLater();
        m_local = nullptr;
    }

    emit cancelled();
}

#ifdef Q_OS_WIN
void InstallWorker::beginPolling(quintptr processHandle)
{
    if (m_process) {
        CloseHandle(reinterpret_cast<HANDLE>(m_process));
        m_process = nullptr;
    }
    m_process = reinterpret_cast<void*>(processHandle);
    m_pollTimer->start();
}

void InstallWorker::poll()
{
    if (!m_process)
        return;

    DWORD exitCode = 0;
    if (!GetExitCodeProcess(reinterpret_cast<HANDLE>(m_process), &exitCode)) {
        m_pollTimer->stop();
        CloseHandle(reinterpret_cast<HANDLE>(m_process));
        m_process = nullptr;
        emit failed(QStringLiteral("无法获取安装进程状态。"));
        return;
    }

    if (exitCode == STILL_ACTIVE)
        return;

    m_pollTimer->stop();
    CloseHandle(reinterpret_cast<HANDLE>(m_process));
    m_process = nullptr;
    emit finished(static_cast<int>(exitCode));
}
#else
void InstallWorker::beginPolling(quintptr processHandle)
{
    Q_UNUSED(processHandle);
}

void InstallWorker::poll() {}
#endif
