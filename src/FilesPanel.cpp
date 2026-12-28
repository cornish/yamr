#include "FilesPanel.h"
#include "MarkdownFiles.h"

#include <QApplication>
#include <QClipboard>
#include <QCollator>
#include <QDesktopServices>
#include <QDir>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyle>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace {
// Big enough for real docs trees and vaults; small enough that pointing
// yamr at a drive root stays quick and bounded.
constexpr int kMaxEntries = 20000;
// Windows spends a thread per few dozen watched folders; past this, the
// tree still works but only refreshes on its own for the top folders.
constexpr int kMaxWatchedDirs = 300;
constexpr int kRescanDelayMs = 600;
constexpr int kPartialEvery = 2000; // files between progressive updates

constexpr int kPathRole = Qt::UserRole;        // file: absolute path
constexpr int kFolderRole = Qt::UserRole + 1;  // folder: relative path

QThreadPool &scanPool()
{
    // One scan at a time, in order; destroyed (and so waited for) at exit.
    static QThreadPool pool;
    pool.setMaxThreadCount(1);
    return pool;
}

bool skipDirectory(const QString &name)
{
    return name.startsWith(QLatin1Char('.')) || name == QLatin1String("node_modules");
}

// Folders first, then names in natural order ("2.md" before "10.md").
class TreeItem : public QTreeWidgetItem
{
public:
    TreeItem(bool folder) : m_folder(folder) {}

    bool isFolder() const { return m_folder; }

    bool operator<(const QTreeWidgetItem &other) const override
    {
        const auto &o = static_cast<const TreeItem &>(other);
        if (m_folder != o.m_folder)
            return m_folder;
        static const QCollator collator = [] {
            QCollator c;
            c.setNumericMode(true);
            c.setCaseSensitivity(Qt::CaseInsensitive);
            return c;
        }();
        return collator.compare(text(0), other.text(0)) < 0;
    }

private:
    bool m_folder;
};

bool isFolderItem(const QTreeWidgetItem *item)
{
    return static_cast<const TreeItem *>(item)->isFolder();
}
} // namespace

FilesPanel::FilesPanel(QWidget *parent)
    : QWidget(parent)
{
    m_stack = new QStackedWidget(this);

    // --- empty state: nothing is shown until the reader picks a folder ---
    auto *empty = new QWidget(m_stack);
    {
        auto *hint = new QLabel(tr("No folder open."), empty);
        hint->setAlignment(Qt::AlignCenter);
        hint->setEnabled(false);
        auto *openFolder = new QPushButton(tr("Open Folder..."), empty);
        connect(openFolder, &QPushButton::clicked, this, &FilesPanel::openFolderRequested);
        m_openCurrentButton = new QPushButton(tr("Open This File's Folder"), empty);
        m_openCurrentButton->setEnabled(false);
        connect(m_openCurrentButton, &QPushButton::clicked,
                this, &FilesPanel::openCurrentFileFolderRequested);
        auto *layout = new QVBoxLayout(empty);
        layout->addStretch(1);
        layout->addWidget(hint);
        layout->addSpacing(8);
        layout->addWidget(openFolder);
        layout->addWidget(m_openCurrentButton);
        layout->addStretch(2);
    }

    // --- folder view ---
    auto *view = new QWidget(m_stack);
    {
        m_folderLabel = new QLabel(view);
        QFont bold = m_folderLabel->font();
        bold.setBold(true);
        m_folderLabel->setFont(bold);
        m_folderLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        auto *close = new QToolButton(view);
        close->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
        close->setAutoRaise(true);
        close->setToolTip(tr("Close folder"));
        connect(close, &QToolButton::clicked, this, &FilesPanel::closeRequested);
        auto *header = new QHBoxLayout;
        header->setContentsMargins(6, 4, 2, 0);
        header->addWidget(m_folderLabel, 1);
        header->addWidget(close);

        m_filter = new QLineEdit(view);
        m_filter->setPlaceholderText(tr("Filter files"));
        m_filter->setClearButtonEnabled(true);
        m_filter->installEventFilter(this);
        connect(m_filter, &QLineEdit::textChanged, this, &FilesPanel::applyFilter);

        m_tree = new QTreeWidget(view);
        m_tree->setHeaderHidden(true);
        m_tree->setUniformRowHeights(true);
        m_tree->setExpandsOnDoubleClick(true);
        m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_tree->header()->setStretchLastSection(true);
        const auto activate = [this](QTreeWidgetItem *item) {
            if (item && !isFolderItem(item))
                emit fileActivated(item->data(0, kPathRole).toString());
        };
        connect(m_tree, &QTreeWidget::itemClicked, this, activate);
        connect(m_tree, &QTreeWidget::itemActivated, this, activate);
        connect(m_tree, &QWidget::customContextMenuRequested, this, &FilesPanel::showContextMenu);

        m_statusLabel = new QLabel(view);
        m_statusLabel->setEnabled(false);
        m_statusLabel->setContentsMargins(6, 2, 6, 4);
        m_statusLabel->setWordWrap(true);

        auto *layout = new QVBoxLayout(view);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(4);
        layout->addLayout(header);
        layout->addWidget(m_filter);
        layout->addWidget(m_tree, 1);
        layout->addWidget(m_statusLabel);
    }

    m_stack->addWidget(empty);
    m_stack->addWidget(view);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_stack);

    m_rescanTimer = new QTimer(this);
    m_rescanTimer->setSingleShot(true);
    m_rescanTimer->setInterval(kRescanDelayMs);
    connect(m_rescanTimer, &QTimer::timeout, this, &FilesPanel::startScan);
}

FilesPanel::~FilesPanel()
{
    ++m_generation; // results still in flight are dropped
    scanPool().waitForDone();
}

void FilesPanel::setFolder(const QString &path)
{
    const QString folder = path.isEmpty() ? QString() : QDir(path).absolutePath();
    if (folder == m_folder)
        return;
    m_folder = folder;
    ++m_generation;
    delete m_watcher;
    m_watcher = nullptr;
    m_rescanTimer->stop();
    m_tree->clear();
    m_fileItems.clear();
    m_folderItems.clear();
    {
        const QSignalBlocker blocker(m_filter);
        m_filter->clear();
    }

    if (m_folder.isEmpty()) {
        m_stack->setCurrentIndex(0);
        return;
    }
    const QString name = QDir(m_folder).dirName();
    m_folderLabel->setText(name.isEmpty() ? QDir::toNativeSeparators(m_folder) : name);
    m_folderLabel->setToolTip(QDir::toNativeSeparators(m_folder));
    m_stack->setCurrentIndex(1);
    startScan();
}

void FilesPanel::setCurrentFile(const QString &path)
{
    m_currentFile = path;
    revealCurrent();
}

void FilesPanel::setHasCurrentFile(bool has)
{
    m_openCurrentButton->setEnabled(has);
}

void FilesPanel::focusFilter()
{
    if (m_folder.isEmpty())
        return;
    m_filter->setFocus();
    m_filter->selectAll();
}

// ---------------------------------------------------------------------------
// Scanning

FilesPanel::ScanResult FilesPanel::scan(const QString &root)
{
    // Breadth-first by hand rather than QDirIterator, so skipped folders
    // (.git, node_modules, ...) are never descended into at all.
    ScanResult result;
    QStringList pending = {QString()};
    int entries = 0;
    const QDir base(root);
    while (!pending.isEmpty()) {
        const QString rel = pending.takeFirst();
        result.dirs << rel;
        const QDir dir(rel.isEmpty() ? root : base.filePath(rel));
        const QFileInfoList children =
            dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &child : children) {
            if (++entries > kMaxEntries) {
                result.truncated = true;
                return result;
            }
            const QString childRel =
                rel.isEmpty() ? child.fileName() : rel + QLatin1Char('/') + child.fileName();
            if (child.isDir()) {
                if (!child.isSymLink() && !skipDirectory(child.fileName()))
                    pending << childRel;
            } else if (isMarkdownFile(child.fileName())) {
                result.files << childRel;
            }
        }
    }
    return result;
}

void FilesPanel::startScan()
{
    if (m_folder.isEmpty())
        return;
    if (m_scanning) {
        m_rescanPending = true;
        return;
    }
    m_scanning = true;
    if (m_fileItems.isEmpty())
        m_statusLabel->setText(tr("Scanning..."));

    const QString root = m_folder;
    const quint64 generation = m_generation;
    const QPointer<FilesPanel> self(this);
    scanPool().start([self, root, generation] {
        const ScanResult result = scan(root);
        QMetaObject::invokeMethod(qApp, [self, generation, result] {
            if (self)
                self->scanFinished(generation, result);
        }, Qt::QueuedConnection);
    });
}

void FilesPanel::scanFinished(quint64 generation, const ScanResult &result)
{
    m_scanning = false;
    if (generation != m_generation) { // folder changed meanwhile
        if (!m_folder.isEmpty())
            startScan();
        return;
    }

    rebuildTree(result.files);

    if (result.truncated) {
        m_statusLabel->setText(tr("Showing what was found in the first %L1 entries; "
                                  "this folder is too large to list fully.").arg(kMaxEntries));
    } else if (result.files.isEmpty()) {
        m_statusLabel->setText(tr("No Markdown files in this folder."));
    } else {
        const int count = int(result.files.size());
        m_statusLabel->setText(count == 1 ? tr("1 Markdown file")
                                          : tr("%L1 Markdown files").arg(count));
    }

    // Watch the folders we saw, so the tree follows changes on disk.
    if (!m_watcher) {
        m_watcher = new QFileSystemWatcher(this);
        connect(m_watcher, &QFileSystemWatcher::directoryChanged,
                m_rescanTimer, qOverload<>(&QTimer::start));
    }
    const QStringList watched = m_watcher->directories();
    if (!watched.isEmpty())
        m_watcher->removePaths(watched);
    QStringList dirs;
    const QDir base(m_folder);
    for (const QString &rel : result.dirs) {
        if (dirs.size() >= kMaxWatchedDirs)
            break;
        dirs << (rel.isEmpty() ? m_folder : base.filePath(rel));
    }
    m_watcher->addPaths(dirs);

    if (m_rescanPending) {
        m_rescanPending = false;
        startScan();
    }
}

// ---------------------------------------------------------------------------
// Tree

QStringList FilesPanel::expandedFolders() const
{
    QStringList expanded;
    for (auto it = m_folderItems.constBegin(); it != m_folderItems.constEnd(); ++it) {
        if (it.value()->isExpanded())
            expanded << it.key();
    }
    return expanded;
}

void FilesPanel::rebuildTree(const QStringList &files)
{
    // A rescan keeps what the reader had open and where they were.
    const QStringList expanded = expandedFolders();
    const int scroll = m_tree->verticalScrollBar() ? m_tree->verticalScrollBar()->value() : 0;

    m_tree->setUpdatesEnabled(false);
    m_tree->clear();
    m_fileItems.clear();
    m_folderItems.clear();

    const QIcon folderIcon = style()->standardIcon(QStyle::SP_DirIcon);
    const QIcon fileIcon = style()->standardIcon(QStyle::SP_FileIcon);
    const QDir base(m_folder);

    for (const QString &rel : files) {
        const QStringList parts = rel.split(QLatin1Char('/'));
        QTreeWidgetItem *parent = nullptr;
        QString folderPath;
        for (int i = 0; i < parts.size() - 1; ++i) {
            folderPath = folderPath.isEmpty() ? parts[i] : folderPath + QLatin1Char('/') + parts[i];
            QTreeWidgetItem *&folder = m_folderItems[folderPath];
            if (!folder) {
                folder = new TreeItem(true);
                folder->setText(0, parts[i]);
                folder->setIcon(0, folderIcon);
                folder->setData(0, kFolderRole, folderPath);
                if (parent)
                    parent->addChild(folder);
                else
                    m_tree->addTopLevelItem(folder);
            }
            parent = folder;
        }
        auto *item = new TreeItem(false);
        item->setText(0, parts.last());
        item->setIcon(0, fileIcon);
        const QString absolute = QDir::cleanPath(base.filePath(rel));
        item->setData(0, kPathRole, absolute);
        item->setToolTip(0, QDir::toNativeSeparators(rel));
        if (parent)
            parent->addChild(item);
        else
            m_tree->addTopLevelItem(item);
        m_fileItems.insert(absolute, item);
    }
    m_tree->sortItems(0, Qt::AscendingOrder);

    for (const QString &folder : expanded) {
        if (QTreeWidgetItem *item = m_folderItems.value(folder))
            item->setExpanded(true);
    }
    m_tree->setUpdatesEnabled(true);
    revealCurrent();
    if (m_tree->verticalScrollBar())
        m_tree->verticalScrollBar()->setValue(scroll);
    if (!m_filter->text().isEmpty())
        applyFilter();
}

void FilesPanel::revealCurrent()
{
    QTreeWidgetItem *item = m_fileItems.value(QDir::cleanPath(m_currentFile));
    const QSignalBlocker blocker(m_tree);
    if (!item) {
        m_tree->clearSelection();
        m_tree->setCurrentItem(nullptr);
        return;
    }
    for (QTreeWidgetItem *p = item->parent(); p; p = p->parent())
        p->setExpanded(true);
    m_tree->setCurrentItem(item);
    m_tree->scrollToItem(item);
}

void FilesPanel::applyFilter()
{
    const QString needle = m_filter->text().trimmed();
    m_tree->setUpdatesEnabled(false);

    // Files match on their path within the folder, so "guide/inst" works.
    std::function<bool(QTreeWidgetItem *)> filter = [&](QTreeWidgetItem *item) -> bool {
        if (isFolderItem(item)) {
            bool any = false;
            for (int i = 0; i < item->childCount(); ++i)
                any |= filter(item->child(i));
            item->setHidden(!any);
            if (!needle.isEmpty() && any)
                item->setExpanded(true);
            return any;
        }
        const bool match = needle.isEmpty()
            || item->toolTip(0).contains(needle, Qt::CaseInsensitive)
            || QDir::fromNativeSeparators(item->toolTip(0)).contains(needle, Qt::CaseInsensitive);
        item->setHidden(!match);
        return match;
    };
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        filter(m_tree->topLevelItem(i));

    if (needle.isEmpty()) {
        // Back to the quiet view: collapsed, except the way to the current file.
        m_tree->collapseAll();
        revealCurrent();
    }
    m_tree->setUpdatesEnabled(true);
}

bool FilesPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_filter && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Down) {
            m_tree->setFocus();
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            // Open the first visible file.
            for (QTreeWidgetItemIterator it(m_tree, QTreeWidgetItemIterator::NotHidden); *it; ++it) {
                if (!isFolderItem(*it)) {
                    emit fileActivated((*it)->data(0, kPathRole).toString());
                    break;
                }
            }
            return true;
        }
        if (key->key() == Qt::Key_Escape && !m_filter->text().isEmpty()) {
            m_filter->clear();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FilesPanel::showContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_tree->itemAt(pos);
    if (!item)
        return;
    const bool folder = isFolderItem(item);
    const QString path = folder
        ? QDir::cleanPath(QDir(m_folder).filePath(item->data(0, kFolderRole).toString()))
        : item->data(0, kPathRole).toString();

    QMenu menu(this);
    if (!folder) {
        menu.addAction(tr("&Open"), this, [this, path] { emit fileActivated(path); });
        menu.addAction(tr("Open in &Default Editor"), this, [path] {
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        });
        menu.addSeparator();
    }
    menu.addAction(tr("Copy &Path"), this, [path] {
        QGuiApplication::clipboard()->setText(QDir::toNativeSeparators(path));
    });
#if defined(Q_OS_WIN)
    const QString revealText = tr("Show in &Explorer");
#elif defined(Q_OS_MACOS)
    const QString revealText = tr("Show in &Finder");
#else
    const QString revealText = tr("Open Containing &Folder");
#endif
    menu.addAction(revealText, this, [path, folder] {
#ifdef Q_OS_WIN
        if (!folder) {
            QProcess::startDetached(QStringLiteral("explorer.exe"),
                                    {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
            return;
        }
#endif
        QDesktopServices::openUrl(
            QUrl::fromLocalFile(folder ? path : QFileInfo(path).absolutePath()));
    });
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}
