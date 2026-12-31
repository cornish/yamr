#pragma once

#include <QMainWindow>

class DocumentTab;
class FilesPanel;
class QLabel;
class QLineEdit;
class QMenu;
class QSplitter;
class QStackedWidget;
class QVariantAnimation;
class SlidePanel;
class QTabBar;
class QTabWidget;
class QTimer;
class QToolBar;
class QTreeWidget;
class Updater;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    // Opens a file in a new tab, or switches to its tab if already open.
    // A non-empty fragment scrolls to that heading.
    void openFile(const QString &filePath, const QString &fragment = QString());
    void restoreSession();

    // Shows a folder's Markdown files in the sidebar (empty path closes it).
    void openFolder(const QString &path);

protected:
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void createActions();
    void createMenu();
    void createTabRow();
    void createToolbar();
    void createSidebar();
    void createSlidingSidebar(QTabWidget *tabs, int minWidth);
    void setSidebarOpen(bool open, bool animate);
    void setSplitterSidebarWidth(int width);

    // Tabs: a QTabBar (in the top row) plus a QStackedWidget, linked through
    // tab data so the bar can be reordered freely.
    int tabCount() const;
    DocumentTab *tabAt(int index) const;
    int indexOfTab(DocumentTab *tab) const;
    DocumentTab *currentTab() const;

    void openFileDialog();
    void openFolderDialog();
    void closeTab(int index);
    void rememberReadingPosition(DocumentTab *tab);
    void currentTabChanged(int index);
    void rebuildOutline();
    void syncOutlineSelection();
    void syncHistoryActions();
    void syncSearchControls();
    void syncRawAction();
    void saveSession();
    void openSessionFiles(const QStringList &files);
    void offerCrashedSession(const QStringList &files);
    void addRecentFile(const QString &filePath);
    void rebuildRecentMenu();
    void reopenClosedTab();
    void reloadCurrentTab();
    void focusFind();
    void setFullScreen(bool on);
    void showTabContextMenu(const QPoint &pos);
    void showPreferences();
    void showWelcome();
    void showAbout();
    QAction *themeAction(Qt::ColorScheme scheme) const;
    void printDocument();
    void editFile(const QString &path, int line);
    void syncEditAction();
    void exportPdf();
    bool autoReloadEnabled() const;
    qreal textSize() const;
    void showToast(const QString &message, int msecs = 2500);
    void positionToast();
    void showLinkTarget(const QUrl &url);
    void positionLinkLabel();

    QTabBar *m_tabBar = nullptr;
    QStackedWidget *m_stack = nullptr;
    QWidget *m_emptyPage = nullptr;
    QWidget *m_tabRow = nullptr;
    QToolBar *m_toolbar = nullptr;
    QMenu *m_mainMenu = nullptr;
    QMenu *m_recentMenu = nullptr;

    QLineEdit *m_findEdit = nullptr;
    QLabel *m_findStatusLabel = nullptr;

    QLabel *m_toast = nullptr;
    QTimer *m_toastTimer = nullptr;
    QLabel *m_linkLabel = nullptr;

    QTreeWidget *m_outlineView = nullptr;
    FilesPanel *m_filesPanel = nullptr;
    Updater *m_updater = nullptr;
    QTabWidget *m_sidebarTabs = nullptr;
    QSplitter *m_splitter = nullptr;
    SlidePanel *m_sidebar = nullptr;
    QVariantAnimation *m_sidebarAnimation = nullptr;
    int m_sidebarWidth = 0; // set from the minimum, then remembered
    int m_sidebarMinWidth = 0;
    QAction *m_sidebarAction = nullptr;

    QAction *m_openAction = nullptr;
    QAction *m_openFolderAction = nullptr;
    QAction *m_editAction = nullptr;
    QAction *m_printAction = nullptr;
    QAction *m_exportPdfAction = nullptr;
    QAction *m_closeTabAction = nullptr;
    QAction *m_reopenAction = nullptr;
    QAction *m_quitAction = nullptr;
    QAction *m_copyAction = nullptr;
    QAction *m_selectAllAction = nullptr;
    QAction *m_findAction = nullptr;
    QAction *m_findNextAction = nullptr;
    QAction *m_findPrevAction = nullptr;
    QAction *m_backAction = nullptr;
    QAction *m_forwardAction = nullptr;
    QAction *m_zoomInAction = nullptr;
    QAction *m_zoomOutAction = nullptr;
    QAction *m_resetZoomAction = nullptr;
    QAction *m_rawAction = nullptr;
    QAction *m_fullScreenAction = nullptr;
    QAction *m_reloadAction = nullptr;
    QAction *m_systemThemeAction = nullptr;
    QAction *m_lightThemeAction = nullptr;
    QAction *m_darkThemeAction = nullptr;
    QAction *m_themeToggleAction = nullptr;
    QAction *m_preferencesAction = nullptr;

    // Tabs closed this run, most recent last. Deliberately in-memory only:
    // reopening is something you ask for, never something that happens.
    QStringList m_closedFiles;
    bool m_wasMaximized = false;
    bool m_restoringSession = false;
    bool m_renderedDark = false;
};
