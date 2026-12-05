#pragma once

#include <QString>
#include <QWidget>

class QLabel;
class QLineEdit;
class QStackedWidget;

class CheckRow;
class FlatButton;
class InstallWorker;
class ProgressStrip;

// 自绘安装器主窗口：单页布局，只提供安装目录选择与「立即安装」按钮，
// 安装过程在同一页面内显示进度，成功后自动关闭。
class SetupWindow : public QWidget {
    Q_OBJECT

public:
    explicit SetupWindow(const QString& payloadExe, const QString& defaultDir = QString(),
                         QWidget* parent = nullptr);

    void startInstallNow();
    void requestClose();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildUi();
    QWidget* createSuccessPage();
    void browseDirectory();
    void startInstall();
    void beginInstall(bool associateVideo);
    void cancelInstall();
    void onPrimaryAction();
    void setBusy(bool busy);
    void showInstallError(const QString& message);
    void showInstallSuccess();
    void onInstallFinished(int exitCode);
    void launchInstalledApp();

    QString m_payloadExe;
    QString m_targetDir;
    QString m_defaultDir;

    QWidget* m_shell = nullptr;
    QStackedWidget* m_stack = nullptr;
    QWidget* m_carousel = nullptr;
    QWidget* m_selector = nullptr;
    QLineEdit* m_dirEdit = nullptr;
    FlatButton* m_browseButton = nullptr;
    CheckRow* m_assocCheck = nullptr;
    FlatButton* m_installButton = nullptr;
    FlatButton* m_cancelButton = nullptr;
    ProgressStrip* m_progress = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_error = nullptr;

    InstallWorker* m_worker = nullptr;
    bool m_installing = false;
    bool m_completed = false;
};
