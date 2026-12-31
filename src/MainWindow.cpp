#include "MainWindow.h"
#include "BrandBanner.h"
#include "DocumentTab.h"
#include "EditorPicker.h"
#include "ExternalEditor.h"
#include "FilesPanel.h"
#include "MarkdownRenderer.h"
#include "MarkdownView.h"
#include "Updater.h"
#include "WelcomeDialog.h"

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPrintDialog>
#include <QPrinter>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleHints>
#include <QTabBar>
#include <QTabWidget>
#include <QTextDocument>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int kMaxRecentFiles = 15;
constexpr int kMaxTabWidth = 240;
constexpr qreal kDefaultTextSize = 11.0;
const QString kRecentFilesKey = QStringLiteral("recent/files");
const QString kAutoReloadKey = QStringLiteral("documents/autoReload");
// Set while yamr runs, cleared on a clean exit. Still set at startup means
// the last run crashed, quite possibly on one of the restored documents.
const QString kRunningKey = QStringLiteral("session/running");
const QString kTextSizeKey = QStringLiteral("view/textSize");

// Settings key for a file's remembered reading position. Paths are hashed
// because QSettings treats '/' as a group separator.
QString fileStateKey(const QString &filePath)
{
    const QByteArray hash =
        QCryptographicHash::hash(filePath.toUtf8(), QCryptographicHash::Md5).toHex();
    return QStringLiteral("fileState/") + QString::fromLatin1(hash);
}

// Menu shortcuts only fire while their menu is reachable, and our menu
// lives behind the ☰ button — so register every action on the window too.
void addMenuActionsTo(QWidget *target, const QList<QAction *> &actions)
{
    for (QAction *action : actions) {
        if (action->menu())
            addMenuActionsTo(target, action->menu()->actions());
        else if (!action->isSeparator())
            target->addAction(action);
    }
}

bool paletteIsDark()
{
    return QApplication::palette().color(QPalette::Base).lightness() < 128;
}

// Simple line-art icons for the few glyphs the platform theme lacks (and
// fallbacks where a platform has no icon theme at all). Painted on demand
// in the current palette's text color, so they follow light/dark theme
// switches like the theme icons do.
class GlyphIconEngine : public QIconEngine
{
public:
    enum Glyph { Menu, Contrast, ZoomIn, ZoomOut, Search, Plus, Print, Code, Pencil };
    explicit GlyphIconEngine(Glyph glyph) : m_glyph(glyph) {}

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        const QPalette::ColorGroup group =
            (mode == QIcon::Disabled) ? QPalette::Disabled : QPalette::Normal;
        const QColor color = QApplication::palette().color(group, QPalette::WindowText);
        const qreal u = rect.width() / 16.0; // design on a 16x16 grid

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(rect.topLeft());
        painter->scale(u, u);
        QPen pen(color, 1.2);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);

        switch (m_glyph) {
        case Menu:
            painter->drawLine(QPointF(2.5, 4), QPointF(13.5, 4));
            painter->drawLine(QPointF(2.5, 8), QPointF(13.5, 8));
            painter->drawLine(QPointF(2.5, 12), QPointF(13.5, 12));
            break;
        case Contrast: {
            // Half-filled circle: the usual light/dark symbol, neutral to
            // whichever mode is current.
            const QRectF circle(2, 2, 12, 12);
            painter->drawEllipse(circle);
            QPainterPath half;
            half.moveTo(8, 2);
            half.arcTo(circle, 90, -180);
            half.closeSubpath();
            painter->setBrush(color);
            painter->drawPath(half);
            break;
        }
        case ZoomIn:
        case ZoomOut:
        case Search:
            painter->drawEllipse(QRectF(2, 2, 9, 9));
            painter->drawLine(QPointF(10, 10), QPointF(14, 14));
            if (m_glyph != Search)
                painter->drawLine(QPointF(4.5, 6.5), QPointF(8.5, 6.5));
            if (m_glyph == ZoomIn)
                painter->drawLine(QPointF(6.5, 4.5), QPointF(6.5, 8.5));
            break;
        case Plus:
            painter->drawLine(QPointF(8, 3), QPointF(8, 13));
            painter->drawLine(QPointF(3, 8), QPointF(13, 8));
            break;
        case Print:
            painter->drawRect(QRectF(4.5, 1.5, 7, 4));
            painter->drawRoundedRect(QRectF(1.5, 5.5, 13, 6), 1, 1);
            painter->drawRect(QRectF(4.5, 9.5, 7, 5));
            break;
        case Pencil: // edit
            painter->drawPolygon(QPolygonF({{11, 2.5}, {13.5, 5}, {5.5, 13}, {2.5, 13.5}, {3, 10.5}}));
            painter->drawLine(QPointF(9.5, 4), QPointF(12, 6.5));
            break;
        case Code: // "</>": view source
            painter->drawPolyline(QPolygonF({{5, 4}, {1.5, 8}, {5, 12}}));
            painter->drawPolyline(QPolygonF({{11, 4}, {14.5, 8}, {11, 12}}));
            painter->drawLine(QPointF(9.5, 3), QPointF(6.5, 13));
            break;
        }
        painter->restore();
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter painter(&pm);
        paint(&painter, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }

    QIconEngine *clone() const override { return new GlyphIconEngine(m_glyph); }

private:
    Glyph m_glyph;
};

QIcon glyphIcon(GlyphIconEngine::Glyph glyph)
{
    return QIcon(new GlyphIconEngine(glyph));
}

// Platform theme icon (Fluent on Windows, the desktop's icon theme on
// Linux), falling back to Qt's built-in style icons or our glyphs where
// the platform has none — so no toolbar button is ever blank.
QIcon themeIcon(QIcon::ThemeIcon icon)
{
    if (QIcon::hasThemeIcon(icon))
        return QIcon::fromTheme(icon);

    QStyle *style = QApplication::style();
    switch (icon) {
    case QIcon::ThemeIcon::FolderOpen: return style->standardIcon(QStyle::SP_DialogOpenButton);
    case QIcon::ThemeIcon::GoPrevious: return style->standardIcon(QStyle::SP_ArrowBack);
    case QIcon::ThemeIcon::GoNext: return style->standardIcon(QStyle::SP_ArrowForward);
    case QIcon::ThemeIcon::GoUp: return style->standardIcon(QStyle::SP_ArrowUp);
    case QIcon::ThemeIcon::GoDown: return style->standardIcon(QStyle::SP_ArrowDown);
    case QIcon::ThemeIcon::ViewRefresh: return style->standardIcon(QStyle::SP_BrowserReload);
    case QIcon::ThemeIcon::ViewFullscreen: return style->standardIcon(QStyle::SP_TitleBarMaxButton);
    case QIcon::ThemeIcon::ZoomIn: return glyphIcon(GlyphIconEngine::ZoomIn);
    case QIcon::ThemeIcon::ZoomOut: return glyphIcon(GlyphIconEngine::ZoomOut);
    case QIcon::ThemeIcon::EditFind: return glyphIcon(GlyphIconEngine::Search);
    case QIcon::ThemeIcon::ListAdd: return glyphIcon(GlyphIconEngine::Plus);
    case QIcon::ThemeIcon::DocumentPrint: return glyphIcon(GlyphIconEngine::Print);
    default: return QIcon();
    }
}

// Tabs show the file name, capped in width (long names elide) so many
// open documents stay readable.
class TabBar : public QTabBar
{
public:
    using QTabBar::QTabBar;

protected:
    QSize tabSizeHint(int index) const override
    {
        QSize size = QTabBar::tabSizeHint(index);
        size.setWidth(qMin(size.width(), kMaxTabWidth));
        return size;
    }
};

const QString kFloatingLabelStyle = QStringLiteral(
    "QLabel { background-color: palette(window); color: palette(window-text);"
    " border: 1px solid palette(mid); border-radius: 6px; padding: 6px 12px; }");
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("yamr"));
    setAcceptDrops(true);

    m_stack = new QStackedWidget(this);
    // Start page: the logo, faded, with a hint.
    m_emptyPage = new QWidget(m_stack);
    {
        auto *logo = new QLabel(m_emptyPage);
        QPixmap pixmap(QStringLiteral(":/icons/yamr-128.png"));
        pixmap.setDevicePixelRatio(1.0);
        logo->setPixmap(pixmap);
        logo->setAlignment(Qt::AlignCenter);
        auto *opacity = new QGraphicsOpacityEffect(logo);
        opacity->setOpacity(0.55);
        logo->setGraphicsEffect(opacity);
        auto *hint = new QLabel(tr("Open a Markdown file with Ctrl+O, or drop one here."),
                                m_emptyPage);
        hint->setAlignment(Qt::AlignCenter);
        hint->setEnabled(false);
        auto *layout = new QVBoxLayout(m_emptyPage);
        layout->addStretch(1);
        layout->addWidget(logo);
        layout->addSpacing(12);
        layout->addWidget(hint);
        layout->addStretch(1);
    }
    m_stack->addWidget(m_emptyPage);
    setCentralWidget(m_stack);

    m_updater = new Updater(this);

    createSidebar();
    createActions();
    createMenu();
    createTabRow();
    createToolbar();

    // Transient messages (reload, zoom, ...) float over the page instead of
    // occupying a permanent status bar.
    m_toast = new QLabel(this);
    m_toast->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_toast->setStyleSheet(kFloatingLabelStyle);
    m_toast->hide();
    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    connect(m_toastTimer, &QTimer::timeout, m_toast, &QWidget::hide);

    // Hovered link target, bottom-left, like a browser.
    m_linkLabel = new QLabel(this);
    m_linkLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_linkLabel->setStyleSheet(kFloatingLabelStyle);
    m_linkLabel->hide();

    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    restoreState(settings.value(QStringLiteral("window/state")).toByteArray());

    m_renderedDark = paletteIsDark();
    currentTabChanged(-1);

    // Opt-in (Preferences), at most daily, a moment after the window is up.
    // The first run asks first; the check follows that answer.
    connect(m_updater, &Updater::message, this, [this](const QString &text) { showToast(text); });
    if (WelcomeDialog::pending())
        QTimer::singleShot(300, this, &MainWindow::showWelcome);
    else
        QTimer::singleShot(3000, m_updater, &Updater::checkIfDue);
}

// ---------------------------------------------------------------------------
// UI construction

void MainWindow::createSidebar()
{
    m_outlineView = new QTreeWidget(this);
    m_outlineView->setHeaderHidden(true);
    m_outlineView->setRootIsDecorated(true);
    m_outlineView->setUniformRowHeights(true);
    m_outlineView->setExpandsOnDoubleClick(false);
    connect(m_outlineView, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
        if (auto *tab = currentTab()) {
            tab->scrollToHeading(item->data(0, Qt::UserRole).toInt());
            tab->view()->setFocus();
        }
    });
    connect(m_outlineView, &QTreeWidget::itemActivated, m_outlineView, &QTreeWidget::itemClicked);

    m_filesPanel = new FilesPanel(this);
    connect(m_filesPanel, &FilesPanel::fileActivated, this, [this](const QString &path) {
        openFile(path);
    });
    connect(m_filesPanel, &FilesPanel::openFolderRequested, this, &MainWindow::openFolderDialog);
    connect(m_filesPanel, &FilesPanel::openCurrentFileFolderRequested, this, [this] {
        if (auto *tab = currentTab())
            openFolder(QFileInfo(tab->filePath()).absolutePath());
    });
    connect(m_filesPanel, &FilesPanel::closeRequested, this, [this] { openFolder(QString()); });
    connect(m_filesPanel, &FilesPanel::editRequested, this, [this](const QString &path) {
        editFile(path, 1);
    });

    m_sidebarTabs = new QTabWidget(this);
    m_sidebarTabs->setDocumentMode(true);
    m_sidebarTabs->addTab(m_outlineView, tr("Outline"));
    m_sidebarTabs->addTab(m_filesPanel, tr("Files"));
    // Which sidebar tab is showing is layout, like the dock itself: kept.
    m_sidebarTabs->setCurrentIndex(QSettings().value(QStringLiteral("window/sidebarTab"), 0).toInt());
    connect(m_sidebarTabs, &QTabWidget::currentChanged, this, [this](int index) {
        QSettings().setValue(QStringLiteral("window/sidebarTab"), index);
        syncOutlineSelection();
    });

    auto *sidebarDock = new QDockWidget(tr("Sidebar"), this);
    sidebarDock->setObjectName(QStringLiteral("sidebarDock"));
    sidebarDock->setWidget(m_sidebarTabs);
    sidebarDock->setMinimumWidth(200);
    addDockWidget(Qt::LeftDockWidgetArea, sidebarDock);
    sidebarDock->hide();

    m_sidebarAction = sidebarDock->toggleViewAction();
    m_sidebarAction->setText(tr("&Sidebar"));
    m_sidebarAction->setShortcut(QKeySequence(Qt::Key_F9));
    connect(m_sidebarAction, &QAction::toggled, this, [this](bool on) {
        if (on)
            syncOutlineSelection();
    });
}

void MainWindow::createActions()
{
    const auto make = [this](const QString &text, const QKeySequence &shortcut,
                             auto slot, const QIcon &icon = QIcon()) {
        auto *action = new QAction(icon, text, this);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, slot);
        return action;
    };
    const auto withTab = [this](auto fn) {
        return [this, fn] {
            if (auto *tab = currentTab())
                fn(tab);
        };
    };

    m_openAction = make(tr("&Open..."), QKeySequence::Open,
                        [this] { openFileDialog(); }, themeIcon(QIcon::ThemeIcon::FolderOpen));
    m_openFolderAction = make(tr("Open &Folder..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O),
                              [this] { openFolderDialog(); });
    m_editAction = make(tr("&Edit"), QKeySequence(Qt::CTRL | Qt::Key_E), [this] {
        if (auto *tab = currentTab())
            editFile(tab->filePath(), tab->currentSourceLine());
    }, glyphIcon(GlyphIconEngine::Pencil));
    m_printAction = make(tr("&Print..."), QKeySequence::Print,
                         [this] { printDocument(); }, themeIcon(QIcon::ThemeIcon::DocumentPrint));
    m_exportPdfAction = make(tr("&Export as PDF..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E),
                             [this] { exportPdf(); });
    m_closeTabAction = make(tr("&Close Tab"), QKeySequence(Qt::CTRL | Qt::Key_W), [this] {
        if (m_tabBar->currentIndex() >= 0)
            closeTab(m_tabBar->currentIndex());
    });
    m_reopenAction = make(tr("Reopen Closed &Tab"),
                          QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T),
                          [this] { reopenClosedTab(); });
    m_quitAction = make(tr("&Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q),
                        [this] { close(); });

    m_copyAction = make(tr("&Copy"), QKeySequence::Copy,
                        withTab([](DocumentTab *t) { t->view()->copy(); }),
                        themeIcon(QIcon::ThemeIcon::EditCopy));
    m_selectAllAction = make(tr("Select &All"), QKeySequence::SelectAll,
                             withTab([](DocumentTab *t) { t->view()->selectAll(); }));
    m_findAction = make(tr("&Find..."), QKeySequence::Find, [this] { focusFind(); },
                        themeIcon(QIcon::ThemeIcon::EditFind));
    m_findNextAction = make(tr("Find &Next"), QKeySequence(Qt::Key_F3),
                            withTab([](DocumentTab *t) { t->findNext(); }),
                            themeIcon(QIcon::ThemeIcon::GoDown));
    m_findPrevAction = make(tr("Find Pre&vious"), QKeySequence(Qt::SHIFT | Qt::Key_F3),
                            withTab([](DocumentTab *t) { t->findPrevious(); }),
                            themeIcon(QIcon::ThemeIcon::GoUp));

    m_backAction = make(tr("&Back"), QKeySequence(Qt::ALT | Qt::Key_Left),
                        withTab([](DocumentTab *t) { t->goBack(); }),
                        themeIcon(QIcon::ThemeIcon::GoPrevious));
    m_forwardAction = make(tr("&Forward"), QKeySequence(Qt::ALT | Qt::Key_Right),
                           withTab([](DocumentTab *t) { t->goForward(); }),
                           themeIcon(QIcon::ThemeIcon::GoNext));

    const auto zoomed = [this](DocumentTab *t) {
        showToast(tr("Text size %1%").arg(t->zoomPercent()), 1200);
    };
    m_zoomInAction = make(tr("&Larger Text"), QKeySequence::ZoomIn,
                          withTab([zoomed](DocumentTab *t) { t->zoomBy(+1); zoomed(t); }),
                          themeIcon(QIcon::ThemeIcon::ZoomIn));
    // Ctrl+= too: on most layouts "+" needs Shift.
    m_zoomInAction->setShortcuts({QKeySequence::ZoomIn, QKeySequence(Qt::CTRL | Qt::Key_Equal)});
    m_zoomOutAction = make(tr("&Smaller Text"), QKeySequence::ZoomOut,
                           withTab([zoomed](DocumentTab *t) { t->zoomBy(-1); zoomed(t); }),
                           themeIcon(QIcon::ThemeIcon::ZoomOut));
    m_resetZoomAction = make(tr("&Default Text Size"), QKeySequence(Qt::CTRL | Qt::Key_0),
                             withTab([zoomed](DocumentTab *t) { t->resetZoom(); zoomed(t); }));

    m_rawAction = make(tr("View &Source"), QKeySequence(Qt::CTRL | Qt::Key_U),
                       [this](bool raw) {
                           if (auto *tab = currentTab())
                               tab->setRawMode(raw);
                       },
                       glyphIcon(GlyphIconEngine::Code));
    m_rawAction->setCheckable(true);

    m_fullScreenAction = make(tr("&Full Screen"), QKeySequence(Qt::Key_F11),
                              [this](bool on) { setFullScreen(on); },
                              themeIcon(QIcon::ThemeIcon::ViewFullscreen));
    m_fullScreenAction->setCheckable(true);
    m_reloadAction = make(tr("&Reload"), QKeySequence(Qt::Key_F5),
                          [this] { reloadCurrentTab(); },
                          themeIcon(QIcon::ThemeIcon::ViewRefresh));

    m_preferencesAction = make(tr("Pr&eferences..."), QKeySequence(Qt::CTRL | Qt::Key_Comma),
                               [this] { showPreferences(); });
}

void MainWindow::createMenu()
{
    m_mainMenu = new QMenu(this);
    m_mainMenu->addAction(m_openAction);
    m_mainMenu->addAction(m_openFolderAction);
    m_recentMenu = m_mainMenu->addMenu(tr("Open &Recent"));
    m_recentMenu->setToolTipsVisible(true);
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::rebuildRecentMenu);
    m_mainMenu->addAction(m_editAction);
    m_mainMenu->addAction(m_printAction);
    m_mainMenu->addAction(m_exportPdfAction);
    m_mainMenu->addAction(m_closeTabAction);
    m_mainMenu->addAction(m_reopenAction);
    m_mainMenu->addSeparator();
    m_mainMenu->addAction(m_copyAction);
    m_mainMenu->addAction(m_selectAllAction);
    m_mainMenu->addAction(m_findAction);
    m_mainMenu->addSeparator();

    QMenu *viewMenu = m_mainMenu->addMenu(tr("&View"));
    viewMenu->addAction(m_sidebarAction);
    viewMenu->addAction(m_rawAction);
    viewMenu->addAction(m_fullScreenAction);
    viewMenu->addAction(m_reloadAction);
    viewMenu->addSeparator();
    viewMenu->addAction(m_zoomInAction);
    viewMenu->addAction(m_zoomOutAction);
    viewMenu->addAction(m_resetZoomAction);
    viewMenu->addSeparator();

    QMenu *themeMenu = viewMenu->addMenu(tr("&Theme"));
    auto *themeGroup = new QActionGroup(this);
    const auto addThemeAction = [&](const QString &text, Qt::ColorScheme scheme) {
        QAction *action = themeMenu->addAction(text);
        action->setCheckable(true);
        themeGroup->addAction(action);
        connect(action, &QAction::triggered, this, [scheme] {
            QGuiApplication::styleHints()->setColorScheme(scheme);
            QSettings().setValue(QStringLiteral("ui/colorScheme"), int(scheme));
        });
        return action;
    };
    m_systemThemeAction = addThemeAction(tr("&System"), Qt::ColorScheme::Unknown);
    m_lightThemeAction = addThemeAction(tr("&Light"), Qt::ColorScheme::Light);
    m_darkThemeAction = addThemeAction(tr("&Dark"), Qt::ColorScheme::Dark);
    const auto savedScheme = Qt::ColorScheme(
        QSettings().value(QStringLiteral("ui/colorScheme"),
                          int(Qt::ColorScheme::Unknown)).toInt());
    themeAction(savedScheme)->setChecked(true);
    QGuiApplication::styleHints()->setColorScheme(savedScheme);

    // One-click flip between light and dark (from whatever is showing now,
    // including a System theme). Lives on the toolbar and in this menu.
    themeMenu->addSeparator();
    m_themeToggleAction = themeMenu->addAction(
        glyphIcon(GlyphIconEngine::Contrast), tr("&Toggle Light/Dark"));
    m_themeToggleAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D));
    connect(m_themeToggleAction, &QAction::triggered, this, [this] {
        const bool dark =
            QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
        (dark ? m_lightThemeAction : m_darkThemeAction)->trigger();
    });

    QMenu *goMenu = m_mainMenu->addMenu(tr("&Go"));
    goMenu->addAction(m_backAction);
    goMenu->addAction(m_forwardAction);
    goMenu->addSeparator();
    const auto cycleTabs = [this](int delta) {
        if (tabCount() > 1)
            m_tabBar->setCurrentIndex((m_tabBar->currentIndex() + delta + tabCount()) % tabCount());
    };
    QAction *nextTab = goMenu->addAction(tr("Next &Tab"), this, [cycleTabs] { cycleTabs(+1); });
    nextTab->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Tab),
                           QKeySequence(Qt::CTRL | Qt::Key_PageDown)});
    QAction *prevTab = goMenu->addAction(tr("Pre&vious Tab"), this, [cycleTabs] { cycleTabs(-1); });
    prevTab->setShortcuts({QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab),
                           QKeySequence(Qt::CTRL | Qt::Key_PageUp)});
    goMenu->addSeparator();
    goMenu->addAction(m_findNextAction);
    goMenu->addAction(m_findPrevAction);

    m_mainMenu->addSeparator();
    m_mainMenu->addAction(m_preferencesAction);
    m_mainMenu->addAction(tr("Forget Reading P&ositions"), this, [this] {
        QSettings().remove(QStringLiteral("fileState"));
        showToast(tr("Remembered reading positions cleared."));
    });
    m_mainMenu->addAction(tr("Check for &Updates..."), m_updater, &Updater::checkNow);
    m_mainMenu->addAction(tr("A&bout yamr"), this, [this] { showAbout(); });
    m_mainMenu->addSeparator();
    m_mainMenu->addAction(m_quitAction);

    addMenuActionsTo(this, m_mainMenu->actions());
}

void MainWindow::createTabRow()
{
    m_tabRow = new QWidget(this);
    auto *layout = new QHBoxLayout(m_tabRow);
    layout->setContentsMargins(4, 4, 4, 0);
    layout->setSpacing(2);

    // ☰ opens the menu on click (no drop-down arrow, unlike a menu button).
    auto *menuButton = new QToolButton(m_tabRow);
    menuButton->setIcon(glyphIcon(GlyphIconEngine::Menu));
    menuButton->setAutoRaise(true);
    menuButton->setToolTip(tr("Menu"));
    menuButton->setAccessibleName(tr("Menu"));
    connect(menuButton, &QToolButton::clicked, this, [this, menuButton] {
        m_mainMenu->exec(menuButton->mapToGlobal(QPoint(0, menuButton->height())));
    });

    m_tabBar = new TabBar(m_tabRow);
    m_tabBar->setTabsClosable(true);
    m_tabBar->setMovable(true);
    m_tabBar->setDocumentMode(true);
    m_tabBar->setExpanding(false);
    m_tabBar->setElideMode(Qt::ElideRight);
    m_tabBar->setUsesScrollButtons(true);
    m_tabBar->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabBar, &QTabBar::currentChanged, this, &MainWindow::currentTabChanged);
    connect(m_tabBar, &QTabBar::tabCloseRequested, this, &MainWindow::closeTab);
    connect(m_tabBar, &QTabBar::tabMoved, this, [this] { saveSession(); });
    connect(m_tabBar, &QWidget::customContextMenuRequested,
            this, &MainWindow::showTabContextMenu);

    auto *newTabButton = new QToolButton(m_tabRow);
    newTabButton->setIcon(themeIcon(QIcon::ThemeIcon::ListAdd));
    newTabButton->setAutoRaise(true);
    newTabButton->setToolTip(tr("Open a file (Ctrl+O)"));
    newTabButton->setAccessibleName(tr("Open File"));
    connect(newTabButton, &QToolButton::clicked, this, &MainWindow::openFileDialog);

    layout->addWidget(menuButton);
    layout->addWidget(m_tabBar);
    layout->addWidget(newTabButton);
    layout->addStretch(1);

    setMenuWidget(m_tabRow);
}

void MainWindow::createToolbar()
{
    m_toolbar = addToolBar(tr("Main"));
    m_toolbar->setObjectName(QStringLiteral("mainToolbar"));
    m_toolbar->setMovable(false);
    m_toolbar->setFloatable(false);
    m_toolbar->toggleViewAction()->setVisible(false);
    m_toolbar->setIconSize(QSize(18, 18));

    // Tooltips show the shortcut, since there's no menu bar to show it.
    const auto add = [this](QAction *action) {
        m_toolbar->addAction(action);
        if (!action->shortcut().isEmpty()) {
            action->setToolTip(QStringLiteral("%1 (%2)")
                                   .arg(action->text().remove(QLatin1Char('&'))
                                            .remove(QStringLiteral("...")),
                                        action->shortcut().toString(QKeySequence::NativeText)));
        }
    };

    add(m_openAction);
    add(m_editAction);
    add(m_printAction);
    m_toolbar->addSeparator();
    add(m_backAction);
    add(m_forwardAction);
    m_toolbar->addSeparator();
    add(m_zoomOutAction);
    add(m_zoomInAction);
    m_toolbar->addSeparator();

    m_toolbar->addWidget(new QLabel(tr("Find: "), m_toolbar));
    m_findEdit = new QLineEdit(m_toolbar);
    m_findEdit->setClearButtonEnabled(true);
    m_findEdit->setFixedWidth(180);
    connect(m_findEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (auto *tab = currentTab())
            tab->setSearchText(text);
    });
    connect(m_findEdit, &QLineEdit::returnPressed, m_findNextAction, &QAction::trigger);
    auto *findPrevShortcut =
        new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Return), m_findEdit);
    findPrevShortcut->setContext(Qt::WidgetShortcut);
    connect(findPrevShortcut, &QShortcut::activated, m_findPrevAction, &QAction::trigger);
    auto *findEscShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), m_findEdit);
    findEscShortcut->setContext(Qt::WidgetShortcut);
    connect(findEscShortcut, &QShortcut::activated, this, [this] {
        m_findEdit->clear();
        if (auto *tab = currentTab())
            tab->view()->setFocus();
    });
    m_toolbar->addWidget(m_findEdit);
    add(m_findPrevAction);
    add(m_findNextAction);
    m_findStatusLabel = new QLabel(m_toolbar);
    m_findStatusLabel->setContentsMargins(6, 0, 0, 0);
    m_toolbar->addWidget(m_findStatusLabel);

    // Source view and theme toggles sit at the far right.
    auto *spacer = new QWidget(m_toolbar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_toolbar->addWidget(spacer);
    add(m_rawAction);
    add(m_themeToggleAction);
    syncEditAction();
}

// ---------------------------------------------------------------------------
// Tabs

int MainWindow::tabCount() const
{
    return m_tabBar->count();
}

DocumentTab *MainWindow::tabAt(int index) const
{
    if (index < 0 || index >= m_tabBar->count())
        return nullptr;
    return qobject_cast<DocumentTab *>(m_tabBar->tabData(index).value<QObject *>());
}

int MainWindow::indexOfTab(DocumentTab *tab) const
{
    for (int i = 0; i < tabCount(); ++i) {
        if (tabAt(i) == tab)
            return i;
    }
    return -1;
}

DocumentTab *MainWindow::currentTab() const
{
    return tabAt(m_tabBar->currentIndex());
}

void MainWindow::openFile(const QString &filePath, const QString &fragment)
{
    const QString canonical = QFileInfo(filePath).absoluteFilePath();

    // A folder (dropped, or passed on the command line) goes to the sidebar.
    if (QFileInfo(canonical).isDir()) {
        openFolder(canonical);
        return;
    }

    // Already open: switch to it. One file, one tab, always.
    for (int i = 0; i < tabCount(); ++i) {
        if (tabAt(i)->filePath() == canonical) {
            m_tabBar->setCurrentIndex(i);
            if (!fragment.isEmpty())
                tabAt(i)->scrollToAnchor(fragment);
            return;
        }
    }

    auto *tab = new DocumentTab(canonical, this);
    if (!tab->isValid()) {
        delete tab;
        QMessageBox::warning(this, tr("yamr"),
                             tr("Could not open:\n%1").arg(QDir::toNativeSeparators(canonical)));
        return;
    }

    tab->setBaseFontSize(textSize());
    tab->setAutoReload(autoReloadEnabled());
    tab->setWorkspaceRoot(m_filesPanel->folder());

    connect(tab, &DocumentTab::historyChanged, this, [this, tab] {
        if (tab == currentTab())
            syncHistoryActions();
    });
    connect(tab, &DocumentTab::searchStatusChanged, this, [this, tab] {
        if (tab == currentTab())
            syncSearchControls();
    });
    connect(tab, &DocumentTab::headingsChanged, this, [this, tab] {
        if (tab == currentTab())
            rebuildOutline();
    });
    connect(tab, &DocumentTab::currentHeadingChanged, this, [this, tab] {
        if (tab == currentTab())
            syncOutlineSelection();
    });
    connect(tab, &DocumentTab::statusMessage, this, [this](const QString &message) {
        showToast(message, 4000);
    });
    connect(tab, &DocumentTab::openFileRequested, this,
            [this](const QString &path, const QString &frag) { openFile(path, frag); });
    connect(tab, &DocumentTab::reloaded, this, [this, tab] {
        if (tab == currentTab())
            showToast(tr("Reloaded"), 1200);
    });
    connect(tab->view(), QOverload<const QUrl &>::of(&QTextBrowser::highlighted),
            this, &MainWindow::showLinkTarget);

    m_stack->addWidget(tab);
    int index;
    {
        // The first tab becomes current inside addTab(), before its data is
        // set; hold signals and announce the change ourselves.
        const QSignalBlocker blocker(m_tabBar);
        index = m_tabBar->addTab(QFileInfo(canonical).fileName());
        m_tabBar->setTabData(index, QVariant::fromValue(static_cast<QObject *>(tab)));
        m_tabBar->setTabToolTip(index, QDir::toNativeSeparators(canonical));
        m_tabBar->setCurrentIndex(index);
    }
    currentTabChanged(index);

    // Restore the remembered reading position (scroll only — text size and
    // view mode stay at their deterministic defaults), or jump to the
    // requested heading. Deferred so the view has its real size first.
    const double savedFraction = QSettings().value(fileStateKey(canonical), 0.0).toDouble();
    QTimer::singleShot(0, tab, [tab, savedFraction, fragment] {
        if (!fragment.isEmpty() && tab->scrollToAnchor(fragment))
            return;
        if (savedFraction > 0.0)
            tab->restoreScrollFraction(savedFraction);
    });

    m_closedFiles.removeAll(canonical);
    if (!m_restoringSession)
        addRecentFile(canonical);
    saveSession();
}

void MainWindow::openFileDialog()
{
    QSettings settings;
    const QString startDir =
        settings.value(QStringLiteral("session/lastOpenDir")).toString();
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Open Markdown"), startDir,
        tr("Markdown files (*.md *.markdown *.mdown *.mkd *.mkdn *.mdwn *.mdx)"
           ";;Text files (*.txt);;All files (*)"));
    if (files.isEmpty())
        return;
    settings.setValue(QStringLiteral("session/lastOpenDir"),
                      QFileInfo(files.first()).absolutePath());
    for (const QString &file : files)
        openFile(file);
}

void MainWindow::openFolderDialog()
{
    QSettings settings;
    QString startDir = m_filesPanel->folder();
    if (startDir.isEmpty())
        startDir = settings.value(QStringLiteral("session/lastOpenDir")).toString();
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Open Folder"), startDir);
    if (!folder.isEmpty())
        openFolder(folder);
}

void MainWindow::openFolder(const QString &path)
{
    const QString folder = path.isEmpty() ? QString() : QDir(path).absolutePath();
    m_filesPanel->setFolder(folder);
    for (int i = 0; i < tabCount(); ++i)
        tabAt(i)->setWorkspaceRoot(folder);
    if (!folder.isEmpty() && !m_restoringSession) {
        // Opening a folder is asking to see it (a restored session keeps
        // whatever sidebar layout it had).
        if (!m_sidebarAction->isChecked())
            m_sidebarAction->trigger(); // a dock's toggle action acts on trigger
        m_sidebarTabs->setCurrentWidget(m_filesPanel);
    }
    // Like tabs: the session reflects the folder the moment it changes.
    QSettings().setValue(QStringLiteral("session/folder"), folder);
}

void MainWindow::closeTab(int index)
{
    DocumentTab *tab = tabAt(index);
    if (!tab)
        return;
    rememberReadingPosition(tab);
    m_closedFiles.removeAll(tab->filePath());
    m_closedFiles.append(tab->filePath());

    m_tabBar->removeTab(index); // switches the stack to the next tab
    m_stack->removeWidget(tab);
    delete tab;
    m_linkLabel->hide();
    // Closed means closed: persist immediately, not at exit.
    saveSession();
}

void MainWindow::rememberReadingPosition(DocumentTab *tab)
{
    QSettings settings;
    const QString key = fileStateKey(tab->filePath());
    const double fraction = tab->scrollFraction();
    if (fraction > 0.0)
        settings.setValue(key, fraction);
    else
        settings.remove(key);
}

void MainWindow::currentTabChanged(int index)
{
    DocumentTab *tab = tabAt(index);
    const bool hasDoc = (tab != nullptr);

    m_stack->setCurrentWidget(hasDoc ? static_cast<QWidget *>(tab) : m_emptyPage);
    for (QAction *action : {m_editAction, m_printAction, m_exportPdfAction, m_closeTabAction, m_copyAction,
                            m_selectAllAction, m_findAction, m_findNextAction, m_findPrevAction,
                            m_zoomInAction, m_zoomOutAction, m_resetZoomAction, m_rawAction,
                            m_reloadAction}) {
        action->setEnabled(hasDoc);
    }
    m_findEdit->setEnabled(hasDoc);
    m_linkLabel->hide();
    syncHistoryActions();
    syncSearchControls();
    syncRawAction();
    rebuildOutline();
    m_filesPanel->setHasCurrentFile(hasDoc);
    m_filesPanel->setCurrentFile(hasDoc ? tab->filePath() : QString());

    if (!hasDoc) {
        setWindowTitle(QStringLiteral("yamr"));
        return;
    }
    setWindowTitle(QStringLiteral("%1 — yamr").arg(QFileInfo(tab->filePath()).fileName()));
    tab->view()->setFocus();
}

// ---------------------------------------------------------------------------
// Outline, history, search

void MainWindow::rebuildOutline()
{
    m_outlineView->clear();
    auto *tab = currentTab();
    if (!tab)
        return;

    // Nest by level; a jump of more than one level (h1 -> h3) nests one deep.
    QVector<QPair<int, QTreeWidgetItem *>> stack;
    const QVector<Heading> &headings = tab->headings();
    for (int i = 0; i < headings.size(); ++i) {
        const Heading &h = headings[i];
        while (!stack.isEmpty() && stack.last().first >= h.level)
            stack.removeLast();
        auto *item = stack.isEmpty() ? new QTreeWidgetItem(m_outlineView)
                                     : new QTreeWidgetItem(stack.last().second);
        item->setText(0, h.text);
        item->setToolTip(0, h.text);
        item->setData(0, Qt::UserRole, i);
        stack.append({h.level, item});
    }
    m_outlineView->expandAll();
    syncOutlineSelection();
}

void MainWindow::syncOutlineSelection()
{
    auto *tab = currentTab();
    if (!tab || !m_outlineView->isVisible())
        return;
    const int current = tab->currentHeading();
    QTreeWidgetItemIterator it(m_outlineView);
    while (*it) {
        if ((*it)->data(0, Qt::UserRole).toInt() == current) {
            const QSignalBlocker blocker(m_outlineView);
            m_outlineView->setCurrentItem(*it);
            m_outlineView->scrollToItem(*it);
            return;
        }
        ++it;
    }
    m_outlineView->clearSelection();
}

void MainWindow::syncHistoryActions()
{
    auto *tab = currentTab();
    m_backAction->setEnabled(tab && tab->canGoBack());
    m_forwardAction->setEnabled(tab && tab->canGoForward());
}

void MainWindow::syncSearchControls()
{
    auto *tab = currentTab();
    if (m_findEdit->text() != (tab ? tab->searchText() : QString())) {
        const QSignalBlocker blocker(m_findEdit);
        m_findEdit->setText(tab ? tab->searchText() : QString());
    }
    m_findStatusLabel->setText(tab ? tab->searchStatus() : QString());
}

void MainWindow::syncRawAction()
{
    auto *tab = currentTab();
    const QSignalBlocker blocker(m_rawAction);
    m_rawAction->setChecked(tab && tab->isRawMode());
}

void MainWindow::focusFind()
{
    if (!currentTab())
        return;
    if (!m_toolbar->isVisible())
        setFullScreen(false);
    m_findEdit->setFocus();
    m_findEdit->selectAll();
}

// ---------------------------------------------------------------------------
// Session, recent files, reopen

void MainWindow::saveSession()
{
    if (m_restoringSession)
        return;
    QStringList files;
    for (int i = 0; i < tabCount(); ++i)
        files << tabAt(i)->filePath();
    QSettings settings;
    settings.setValue(QStringLiteral("session/openFiles"), files);
}

void MainWindow::restoreSession()
{
    QSettings settings;
    QStringList files;
    for (const QString &file :
         settings.value(QStringLiteral("session/openFiles")).toStringList()) {
        if (QFileInfo::exists(file))
            files << file;
    }
    const bool crashed = settings.value(kRunningKey, false).toBool();
    settings.setValue(kRunningKey, true);
    settings.sync(); // must be on disk before any document can crash us
    connect(qApp, &QCoreApplication::aboutToQuit, this, [] {
        QSettings().setValue(kRunningKey, false);
    });

    // The folder comes back either way: it's only a list of names.
    m_restoringSession = true;
    const QString folder = settings.value(QStringLiteral("session/folder")).toString();
    if (!folder.isEmpty() && QFileInfo(folder).isDir())
        openFolder(folder);
    m_restoringSession = false;

    if (crashed && !files.isEmpty()) {
        // A document that crashes yamr would otherwise crash every launch,
        // since the session is saved the moment it opens. Ask once the
        // window is up instead of restoring blindly (as yapr does).
        QTimer::singleShot(0, this, [this, files] { offerCrashedSession(files); });
        return;
    }
    openSessionFiles(files);
}

void MainWindow::openSessionFiles(const QStringList &files)
{
    m_restoringSession = true;
    for (const QString &file : files)
        openFile(file);
    m_restoringSession = false;
    saveSession();
}

void MainWindow::offerCrashedSession(const QStringList &files)
{
    QStringList names;
    for (const QString &file : files)
        names << QStringLiteral("• ") + QFileInfo(file).fileName();
    QMessageBox box(QMessageBox::Warning, tr("yamr"),
                    tr("yamr did not close properly last time. One of the "
                       "documents that was open may have caused it."),
                    QMessageBox::NoButton, this);
    box.setInformativeText(tr("Reopen these tabs?") + QStringLiteral("\n\n")
                           + names.join(QLatin1Char('\n')));
    QPushButton *reopen = box.addButton(tr("Reopen"), QMessageBox::AcceptRole);
    QPushButton *skip = box.addButton(tr("Don't Reopen"), QMessageBox::RejectRole);
    box.setDefaultButton(skip);
    box.setEscapeButton(skip);
    box.exec();
    if (box.clickedButton() == reopen)
        openSessionFiles(files);
    else
        saveSession(); // drop them from the session; they stay in Recent
}

void MainWindow::addRecentFile(const QString &filePath)
{
    QSettings settings;
    QStringList files = settings.value(kRecentFilesKey).toStringList();
    files.removeAll(filePath);
    files.prepend(filePath);
    while (files.size() > kMaxRecentFiles)
        files.removeLast();
    settings.setValue(kRecentFilesKey, files);
}

void MainWindow::rebuildRecentMenu()
{
    m_recentMenu->clear();
    const QStringList files = QSettings().value(kRecentFilesKey).toStringList();
    int shown = 0;
    for (const QString &file : files) {
        if (!QFileInfo::exists(file))
            continue;
        ++shown;
        // Number the first nine for keyboard access.
        const QString name = QFileInfo(file).fileName();
        const QString label = shown <= 9
            ? QStringLiteral("&%1  %2").arg(shown).arg(name)
            : name;
        QAction *action = m_recentMenu->addAction(label, this, [this, file] {
            openFile(file);
        });
        action->setToolTip(QDir::toNativeSeparators(file));
    }
    if (shown == 0)
        m_recentMenu->addAction(tr("(none)"))->setEnabled(false);
    m_recentMenu->addSeparator();
    m_recentMenu->addAction(tr("&Clear Recent Files"), this, [] {
        QSettings().remove(kRecentFilesKey);
    });
}

void MainWindow::reopenClosedTab()
{
    while (!m_closedFiles.isEmpty()) {
        const QString file = m_closedFiles.takeLast();
        if (QFileInfo::exists(file)) {
            openFile(file);
            return;
        }
    }
    showToast(tr("No closed tabs to reopen."));
}

void MainWindow::reloadCurrentTab()
{
    auto *tab = currentTab();
    if (tab && !tab->reload())
        showToast(tr("Could not reload %1").arg(QFileInfo(tab->filePath()).fileName()), 4000);
}

// ---------------------------------------------------------------------------
// Full screen, context menu, preferences, printing, toast

void MainWindow::setFullScreen(bool on)
{
    m_fullScreenAction->setChecked(on);
    if (on == isFullScreen())
        return;
    m_tabRow->setVisible(!on);
    m_toolbar->setVisible(!on);
    if (on) {
        m_wasMaximized = isMaximized();
        showFullScreen();
    } else if (m_wasMaximized) {
        showMaximized();
    } else {
        showNormal();
    }
}

void MainWindow::showTabContextMenu(const QPoint &pos)
{
    const int index = m_tabBar->tabAt(pos);
    DocumentTab *tab = tabAt(index);
    if (!tab)
        return;
    const QString path = tab->filePath();

    QMenu menu(this);
    menu.addAction(tr("Copy &Path"), this, [path] {
        QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(path));
    });
    menu.addAction(tr("Open Containing &Folder"), this, [path] {
#ifdef Q_OS_WIN
        // Opens Explorer with the file selected.
        QProcess::startDetached(QStringLiteral("explorer.exe"),
                                {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
#else
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
    });
    menu.addAction(m_editAction->icon(), tr("&Edit in %1").arg(ExternalEditor::displayName()),
                   this, [this, tab] { editFile(tab->filePath(), tab->currentSourceLine()); });
    menu.addSeparator();
    menu.addAction(tr("&Close"), this, [this, tab] {
        closeTab(indexOfTab(tab));
    });
    QAction *closeOthers = menu.addAction(tr("Close &Other Tabs"), this, [this, tab] {
        for (int i = tabCount() - 1; i >= 0; --i) {
            if (tabAt(i) != tab)
                closeTab(i);
        }
    });
    closeOthers->setEnabled(tabCount() > 1);
    QAction *closeRight = menu.addAction(tr("Close Tabs to the &Right"), this, [this, tab] {
        const int keep = indexOfTab(tab);
        for (int i = tabCount() - 1; i > keep; --i)
            closeTab(i);
    });
    closeRight->setEnabled(index < tabCount() - 1);
    menu.exec(m_tabBar->mapToGlobal(pos));
}

bool MainWindow::autoReloadEnabled() const
{
    return QSettings().value(kAutoReloadKey, true).toBool();
}

qreal MainWindow::textSize() const
{
    return QSettings().value(kTextSizeKey, kDefaultTextSize).toReal();
}

void MainWindow::showPreferences()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Preferences"));

    auto *autoReload = new QCheckBox(
        tr("Automatically &reload documents when they change on disk"), &dialog);
    autoReload->setChecked(autoReloadEnabled());

    auto *checkUpdates = new QCheckBox(
        tr("Check for &updates when yamr starts (asks GitHub at most once a day)"), &dialog);
    checkUpdates->setChecked(Updater::startupCheckEnabled());

    auto *size = new QDoubleSpinBox(&dialog);
    size->setRange(7.0, 32.0);
    size->setDecimals(1);
    size->setSingleStep(0.5);
    size->setSuffix(tr(" pt"));
    size->setValue(textSize());

    auto *editor = new EditorPicker(&dialog);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    auto *form = new QFormLayout;
    form->addRow(tr("Default &text size:"), size);
    auto *editorLabel = new QLabel(tr("&Editor:"), &dialog);
    editorLabel->setBuddy(editor->buddy());
    form->addRow(editorLabel, editor);
    auto *layout = new QVBoxLayout(&dialog);
    dialog.setMinimumWidth(520);
    layout->addWidget(autoReload);
    layout->addWidget(checkUpdates);
    layout->addLayout(form);
    layout->addStretch();
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted)
        return;

    QSettings settings;
    settings.setValue(kAutoReloadKey, autoReload->isChecked());
    settings.setValue(kTextSizeKey, size->value());
    Updater::setStartupCheckEnabled(checkUpdates->isChecked());
    ExternalEditor::setCommand(editor->command());
    syncEditAction();
    for (int i = 0; i < tabCount(); ++i) {
        tabAt(i)->setAutoReload(autoReload->isChecked());
        tabAt(i)->setBaseFontSize(size->value());
    }
}

QAction *MainWindow::themeAction(Qt::ColorScheme scheme) const
{
    switch (scheme) {
    case Qt::ColorScheme::Light: return m_lightThemeAction;
    case Qt::ColorScheme::Dark: return m_darkThemeAction;
    default: return m_systemThemeAction;
    }
}

void MainWindow::showAbout()
{
#ifdef YAMR_HAVE_KSYNTAXHIGHLIGHTING
    const QString credits = tr("Built with Qt %1, md4c and KSyntaxHighlighting.");
#else
    const QString credits = tr("Built with Qt %1 and md4c.");
#endif
    const QString homepage = QStringLiteral("github.com/cornish/yamr");

    QDialog dialog(this);
    dialog.setWindowTitle(tr("About yamr"));
    QVBoxLayout *layout = BrandBanner::install(&dialog);
    dialog.layout()->setSizeConstraint(QLayout::SetFixedSize);

    auto *motto = new QLabel(tr("<b>Fast, predictable, no bloat.</b>"), &dialog);
    auto *built = new QLabel(credits.arg(QLatin1String(qVersion())), &dialog);
    built->setWordWrap(true);
    auto *license = new QLabel(
        tr("Free software under the GPL-3.0.")
            + QStringLiteral("<br><a href=\"https://%1\">%1</a>").arg(homepage),
        &dialog);
    license->setOpenExternalLinks(true);
    license->setTextInteractionFlags(Qt::TextBrowserInteraction);

    constexpr int kCheckForUpdates = 2;
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QPushButton *check = buttons->addButton(tr("Check for &Updates..."),
                                            QDialogButtonBox::ActionRole);
    connect(check, &QPushButton::clicked, &dialog, [&dialog] { dialog.done(kCheckForUpdates); });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    layout->addWidget(motto);
    layout->addWidget(built);
    layout->addSpacing(6);
    layout->addWidget(license);
    layout->addSpacing(12);
    layout->addWidget(buttons);
    buttons->button(QDialogButtonBox::Close)->setFocus();

    if (dialog.exec() == kCheckForUpdates)
        m_updater->checkNow();
}

void MainWindow::showWelcome()
{
    // Never on top of another question, such as the crashed-session one.
    if (QApplication::activeModalWidget()) {
        QTimer::singleShot(250, this, &MainWindow::showWelcome);
        return;
    }
    WelcomeDialog::setShown(); // once, however it ends

    WelcomeDialog dialog(this);
    const Qt::ColorScheme before = dialog.colorScheme();
    connect(&dialog, &WelcomeDialog::colorSchemeChosen, this,
            [this](Qt::ColorScheme scheme) { themeAction(scheme)->trigger(); });
    if (dialog.exec() != QDialog::Accepted) {
        themeAction(before)->trigger(); // undo the preview
        return;
    }
    themeAction(dialog.colorScheme())->trigger();
    ExternalEditor::setCommand(dialog.editorCommand());
    syncEditAction();
    Updater::setStartupCheckEnabled(dialog.checkForUpdates());
    QTimer::singleShot(1000, m_updater, &Updater::checkIfDue);
}

void MainWindow::editFile(const QString &path, int line)
{
    QString error;
    if (!ExternalEditor::open(path, line, &error))
        showToast(error, 5000);
}

void MainWindow::syncEditAction()
{
    m_editAction->setToolTip(tr("Edit in %1 (%2)")
                                 .arg(ExternalEditor::displayName(),
                                      m_editAction->shortcut().toString(QKeySequence::NativeText)));
}

void MainWindow::printDocument()
{
    auto *tab = currentTab();
    if (!tab)
        return;
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(QFileInfo(tab->filePath()).fileName());
    QPrintDialog dialog(&printer, this);
    dialog.setOptions(QAbstractPrintDialog::PrintPageRange
                      | QAbstractPrintDialog::PrintShowPageSize);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QTextDocument *doc = tab->createPrintDocument();
    doc->print(&printer);
    delete doc;
    showToast(tr("Sent to the printer."));
}

void MainWindow::exportPdf()
{
    auto *tab = currentTab();
    if (!tab)
        return;
    const QFileInfo source(tab->filePath());
    const QString suggested = source.absoluteDir().filePath(source.completeBaseName()
                                                            + QStringLiteral(".pdf"));
    const QString target = QFileDialog::getSaveFileName(
        this, tr("Export as PDF"), suggested, tr("PDF files (*.pdf)"));
    if (target.isEmpty())
        return;

    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(target);
    printer.setDocName(source.fileName());
    printer.setPageMargins(QMarginsF(18, 18, 18, 18), QPageLayout::Millimeter);
    QTextDocument *doc = tab->createPrintDocument();
    doc->print(&printer);
    delete doc;
    showToast(tr("Exported %1").arg(QFileInfo(target).fileName()));
}

void MainWindow::showToast(const QString &message, int msecs)
{
    m_toast->setText(message);
    m_toast->adjustSize();
    positionToast();
    m_toast->show();
    m_toast->raise();
    m_toastTimer->start(msecs);
}

void MainWindow::positionToast()
{
    if (!m_toast)
        return;
    const QRect area = centralWidget()->geometry();
    m_toast->move(area.center().x() - m_toast->width() / 2,
                  area.bottom() - m_toast->height() - 24);
}

void MainWindow::showLinkTarget(const QUrl &url)
{
    if (url.isEmpty()) {
        m_linkLabel->hide();
        return;
    }
    QString text = url.toDisplayString();
    if (url.scheme().isEmpty() && url.path().isEmpty())
        text = QStringLiteral("#") + url.fragment(QUrl::FullyDecoded);
    else if (url.scheme() == QLatin1String("wikilink"))
        text = QStringLiteral("[[%1]]").arg(url.toString(QUrl::RemoveScheme | QUrl::FullyDecoded));
    m_linkLabel->setText(m_linkLabel->fontMetrics().elidedText(
        text, Qt::ElideMiddle, qMax(200, centralWidget()->width() / 2)));
    m_linkLabel->adjustSize();
    positionLinkLabel();
    m_linkLabel->show();
    m_linkLabel->raise();
}

void MainWindow::positionLinkLabel()
{
    if (!m_linkLabel)
        return;
    const QRect area = centralWidget()->geometry();
    m_linkLabel->move(area.left() + 6, area.bottom() - m_linkLabel->height() - 6);
}

// ---------------------------------------------------------------------------
// Events

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    // Light/dark switch (ours or the system's): re-render so code blocks,
    // tables and quotes pick up colors for the new background.
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ThemeChange) {
        QTimer::singleShot(0, this, [this] {
            const bool dark = paletteIsDark();
            if (dark == m_renderedDark)
                return;
            m_renderedDark = dark;
            for (int i = 0; i < tabCount(); ++i)
                tabAt(i)->rerender();
        });
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Never persist full-screen state or its hidden toolbars.
    setFullScreen(false);
    for (int i = 0; i < tabCount(); ++i)
        rememberReadingPosition(tabAt(i));
    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState());
    QMainWindow::closeEvent(event);
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (isFullScreen()) {
            setFullScreen(false);
            return;
        }
        if (auto *tab = currentTab()) {
            QTextCursor cursor = tab->view()->textCursor();
            cursor.clearSelection();
            tab->view()->setTextCursor(cursor);
            return;
        }
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    positionToast();
    positionLinkLabel();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl &url : urls) {
        if (url.isLocalFile())
            openFile(url.toLocalFile());
    }
    event->acceptProposedAction();
}
