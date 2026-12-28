#pragma once

#include <QHash>
#include <QStringList>
#include <QWidget>

class QFileSystemWatcher;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

// The "Files" sidebar tab: the Markdown files under one folder the reader
// chose, as a tree. Scanning happens off the UI thread; the folder is
// watched so the tree follows files being added, renamed or removed.
// Nothing here changes files — yamr is a reader.
class FilesPanel : public QWidget
{
    Q_OBJECT

public:
    explicit FilesPanel(QWidget *parent = nullptr);
    ~FilesPanel() override;

    QString folder() const { return m_folder; }
    // Shows a folder's Markdown tree; an empty path closes the folder.
    void setFolder(const QString &path);

    // Highlights a file (the current tab's) and expands the tree to it.
    void setCurrentFile(const QString &path);

    // Whether "Open This File's Folder" is offered (a tab is open).
    void setHasCurrentFile(bool has);

    void focusFilter();

signals:
    void fileActivated(const QString &path);
    void openFolderRequested();            // "Open Folder..."
    void openCurrentFileFolderRequested(); // "Open This File's Folder"
    void closeRequested();
    void editRequested(const QString &path); // in the reader's editor

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct ScanResult {
        QStringList files; // relative paths, '/'-separated
        QStringList dirs;  // relative dirs visited (for watching)
        bool truncated = false;
    };
    static ScanResult scan(const QString &root);

    void startScan();
    void scanFinished(quint64 generation, const ScanResult &result);
    void rebuildTree(const QStringList &files);
    void applyFilter();
    void revealCurrent();
    void showContextMenu(const QPoint &pos);
    QStringList expandedFolders() const;

    QString m_folder;
    QString m_currentFile;
    quint64 m_generation = 0;
    bool m_scanning = false;
    bool m_rescanPending = false;

    QStackedWidget *m_stack = nullptr;
    QPushButton *m_openCurrentButton = nullptr;
    QLabel *m_folderLabel = nullptr;
    QLineEdit *m_filter = nullptr;
    QTreeWidget *m_tree = nullptr;
    QLabel *m_statusLabel = nullptr;

    QHash<QString, QTreeWidgetItem *> m_fileItems;   // absolute path -> item
    QHash<QString, QTreeWidgetItem *> m_folderItems; // relative path -> item
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_rescanTimer = nullptr;
};
