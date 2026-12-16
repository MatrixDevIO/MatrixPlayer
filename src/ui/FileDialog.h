#pragma once

#include <QDialog>
#include <QStringList>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

// 完全自绘的暗色文件选择对话框（不依赖 QFileDialog / 系统原生窗口）。
// 左侧位置栏、面包屑路径、自绘文件列表、类型过滤、文件名输入、
// 多选、双击进入目录、退格返回上级、Ctrl+A 全选、文件夹模式。
class FileDialog : public QDialog {
    Q_OBJECT

public:
    enum class Mode { OpenFiles, PickDirectory };

    explicit FileDialog(Mode mode, QWidget* parent = nullptr);

    static QStringList pickFiles(QWidget* parent, const QString& startDir = QString(),
                                 int filterIndex = 0);
    // 图片浏览入口：默认切到「图片文件」过滤器。
    static QStringList pickImageFiles(QWidget* parent, const QString& startDir = QString());
    static QString pickDirectory(QWidget* parent, const QString& startDir = QString());

protected:
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildUi();
    void navigateTo(const QString& path);
    void populate();
    void acceptSelection();
    void rebuildBreadcrumb();
    void updateEmptyState();
    QWidget* createTitleBar();
    QWidget* createSidebar();
    QWidget* createToolbar();
    QWidget* createBottomBar();

    Mode m_mode;
    QString m_currentDir;
    QWidget* m_breadcrumb = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QComboBox* m_filterCombo = nullptr;
    QListWidget* m_places = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QPushButton* m_okButton = nullptr;
    QWidget* m_titleBar = nullptr;
    QPoint m_dragOffset;
    bool m_dragging = false;
};
