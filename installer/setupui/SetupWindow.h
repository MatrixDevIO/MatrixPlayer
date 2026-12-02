#pragma once

#include <QString>
#include <QWidget>

class QLabel;
class QStackedWidget;
class QTimer;

class FlatButton;
class InstallWorker;
class ProgressStrip;

// 自绘安装器主窗口：单页布局（Logo + 简介 + 安装按钮），
// 点击安装后在窗口内显示进度，完成后可一键启动或关闭。
class SetupWindow : public QWidget {
    Q_OBJECT

public:
    explicit SetupWindow(const QString& payloadExe, const QString& defaultDir = QString(),
                         QWidget* parent = nullptr);

    void showPreviewPage(const QString& page, const QString& dir = QString());
    void startInstallNow();
    void requestClose();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    enum Page { PageMain = 0, PageProgress = 1, PageFinish = 2 };

    void buildUi();
    QWidget* createMainPage();
    QWidget* createProgressPage();
    QWidget* createFinishPage();
    void goTo(Page page);
    void startInstall();
    void beginInstall(const QString& dir);
    void retryInstall();
    void installToUserDir();
    void showInstallError(const QString& message, bool allowFallback);
    void onInstallFinished(int exitCode);
    void launchInstalledApp();

    QString m_payloadExe;
    QString m_targetDir;
    QString m_defaultDir;

    QWidget* m_shell = nullptr;
    QStackedWidget* m_stack = nullptr;

    ProgressStrip* m_progress = nullptr;
    QLabel* m_installTitle = nullptr;
    QLabel* m_installDetail = nullptr;
    QLabel* m_installPercent = nullptr;
    QLabel* m_installError = nullptr;
    FlatButton* m_retryButton = nullptr;
    FlatButton* m_userDirButton = nullptr;

    QLabel* m_finishPath = nullptr;

    InstallWorker* m_worker = nullptr;
    QTimer* m_fakeTimer = nullptr;
    QTimer* m_detailTimer = nullptr;
    int m_fakeValue = 0;
    int m_detailIndex = 0;
    bool m_installing = false;
};
