#include "DocumentTab.h"
#include "CodeHighlighter.h"
#include "MarkdownFiles.h"
#include "MarkdownView.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace {
// Markdown files are small; anything past this is almost certainly not
// meant to be read as Markdown, and would make the view crawl.
constexpr qint64 kMaxFileSize = qint64(64) * 1024 * 1024;

// Debounce for file-change notifications: editors often write a file in
// several steps (truncate, write, rename); wait for it to settle.
constexpr int kReloadDelayMs = 150;
constexpr int kMaxReloadAttempts = 10;

constexpr int kMaxMatches = 5000;
constexpr int kMinZoomSteps = -6;
constexpr int kMaxZoomSteps = 12;
constexpr qreal kZoomFactor = 1.1;

constexpr int kRenderedColumnChars = 100;
constexpr int kRawColumnChars = 100;

QString monoFamily()
{
    static const QString family = RenderTheme::light().monoFamily;
    return family;
}
} // namespace

DocumentTab::DocumentTab(const QString &filePath, QWidget *parent)
    : QWidget(parent)
    , m_filePath(filePath)
{
    m_valid = readFile(&m_source);

    m_view = new MarkdownView(this);
    m_view->setAccessibleName(QFileInfo(m_filePath).fileName());
    m_view->setFileName(QFileInfo(m_filePath).fileName());
    m_view->document()->setBaseUrl(
        QUrl::fromLocalFile(QFileInfo(m_filePath).absolutePath() + QLatin1Char('/')));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_view, 1);
    setFocusProxy(m_view);

    connect(m_view, &QTextBrowser::anchorClicked, this, &DocumentTab::linkActivated);
    connect(m_view, &MarkdownView::zoomRequested, this, &DocumentTab::zoomBy);
    connect(m_view, &MarkdownView::backRequested, this, &DocumentTab::goBack);
    connect(m_view, &MarkdownView::forwardRequested, this, &DocumentTab::goForward);
    connect(m_view->verticalScrollBar(), &QScrollBar::valueChanged,
            this, &DocumentTab::updateCurrentHeading);
    connect(m_view->verticalScrollBar(), &QScrollBar::rangeChanged,
            this, &DocumentTab::updateCurrentHeading);

    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(kReloadDelayMs);
    connect(m_reloadTimer, &QTimer::timeout, this, &DocumentTab::reloadFromWatcher);

    applyFont();
    if (m_valid)
        renderContent();
}

bool DocumentTab::readFile(QByteArray *out) const
{
    // Read fully into memory and close: the file is never held open (or
    // locked, on Windows), so editors can rewrite or replace it freely.
    QFile file(m_filePath);
    if (file.size() > kMaxFileSize || !file.open(QIODevice::ReadOnly))
        return false;
    *out = file.readAll();
    return file.error() == QFileDevice::NoError;
}

// ---------------------------------------------------------------------------
// Rendering

void DocumentTab::renderContent()
{
    QTextDocument *doc = m_view->document();
    if (m_rawMode) {
        QByteArray text = m_source;
        if (text.startsWith("\xEF\xBB\xBF"))
            text.remove(0, 3);
        doc->setDefaultStyleSheet(QString());
        // Color the source as Markdown, in the current light/dark palette.
        const bool dark = RenderTheme::forPalette().dark;
        if (m_sourceHighlighter)
            CodeHighlighter::setDark(m_sourceHighlighter, dark);
        else
            m_sourceHighlighter = CodeHighlighter::attachMarkdownSource(doc, dark);
        m_view->setPlainText(QString::fromUtf8(text));
        // Headings still drive the outline; parse once just to list them.
        m_headings = MarkdownRenderer::render(m_source, RenderTheme::forPalette()).headings;
    } else {
        // The rendered page has its own colors; detach the source coloring
        // before replacing the content, so it doesn't repaint the HTML.
        delete m_sourceHighlighter;
        m_sourceHighlighter = nullptr;
        const RenderTheme theme = RenderTheme::forPalette();
        const RenderResult result = MarkdownRenderer::render(m_source, theme);
        doc->setDefaultStyleSheet(MarkdownRenderer::styleSheet(theme));
        m_view->setHtml(result.html);
        m_headings = result.headings;
    }
    m_view->applyColumn();
    indexAnchors();
    m_currentHeading = -1;
    emit headingsChanged();
    updateCurrentHeading();
    refreshSearch(true);
}

void DocumentTab::rerender()
{
    const Place place = capturePlace();
    renderContent();
    restorePlace(place);
}

// Finds the block each heading landed in. Rendered: by the named anchor
// the renderer placed in it, falling back to document order. Raw: the n-th
// ATX heading line ("## ...") of the source.
void DocumentTab::indexAnchors()
{
    m_anchorBlock.clear();
    QTextDocument *doc = m_view->document();

    QVector<int> ordered;
    static const QRegularExpression atx(QStringLiteral("^ {0,3}#{1,6}(\\s|$)"));
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        if (m_rawMode) {
            if (atx.match(block.text()).hasMatch())
                ordered << block.position();
            continue;
        }
        if (block.blockFormat().headingLevel() > 0)
            ordered << block.position();
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QStringList names = it.fragment().charFormat().anchorNames();
            for (const QString &name : names)
                m_anchorBlock.insert(name, block.position());
        }
    }

    for (int i = 0; i < m_headings.size(); ++i) {
        const QString &anchor = m_headings[i].anchor;
        if (m_rawMode || !m_anchorBlock.contains(anchor)) {
            if (i < ordered.size())
                m_anchorBlock.insert(anchor, ordered[i]);
        }
    }
}

int DocumentTab::headingTop(int index) const
{
    if (index < 0 || index >= m_headings.size())
        return -1;
    const auto it = m_anchorBlock.constFind(m_headings[index].anchor);
    if (it == m_anchorBlock.constEnd())
        return -1;
    QTextDocument *doc = m_view->document();
    const QTextBlock block = doc->findBlock(*it);
    return int(doc->documentLayout()->blockBoundingRect(block).top());
}

void DocumentTab::updateCurrentHeading()
{
    const int top = m_view->verticalScrollBar()->value() + 4;
    int current = m_headings.isEmpty() ? -1 : 0; // above the first: count as the first
    for (int i = 0; i < m_headings.size(); ++i) {
        const int y = headingTop(i);
        if (y < 0)
            continue;
        if (y > top)
            break;
        current = i;
    }
    setCurrentHeading(current);
}

void DocumentTab::setCurrentHeading(int index)
{
    if (index != m_currentHeading) {
        m_currentHeading = index;
        emit currentHeadingChanged(index);
    }
}

DocumentTab::Place DocumentTab::capturePlace() const
{
    Place place;
    const QScrollBar *bar = m_view->verticalScrollBar();
    const int top = bar->value();
    place.fraction = bar->maximum() > 0 ? double(top) / bar->maximum() : 0.0;
    for (int i = 0; i < m_headings.size(); ++i) {
        const int y = headingTop(i);
        if (y < 0)
            continue;
        if (y > top + 1)
            break;
        place.anchor = m_headings[i].anchor;
        place.offset = top - y;
    }
    return place;
}

void DocumentTab::restorePlace(const Place &place)
{
    for (int i = 0; i < m_headings.size(); ++i) {
        if (m_headings[i].anchor == place.anchor) {
            const int y = headingTop(i);
            if (y >= 0) {
                scrollToY(y + place.offset);
                return;
            }
        }
    }
    restoreScrollFraction(place.fraction);
}

double DocumentTab::scrollFraction() const
{
    const QScrollBar *bar = m_view->verticalScrollBar();
    return bar->maximum() > 0 ? double(bar->value()) / bar->maximum() : 0.0;
}

void DocumentTab::restoreScrollFraction(double fraction)
{
    QScrollBar *bar = m_view->verticalScrollBar();
    bar->setValue(int(std::lround(qBound(0.0, fraction, 1.0) * bar->maximum())));
}

void DocumentTab::scrollToY(int y)
{
    m_view->verticalScrollBar()->setValue(y);
}

// ---------------------------------------------------------------------------
// Navigation

bool DocumentTab::scrollToAnchor(const QString &anchor)
{
    if (anchor.isEmpty())
        return false;
    for (Qt::CaseSensitivity cs : {Qt::CaseSensitive, Qt::CaseInsensitive}) {
        for (int i = 0; i < m_headings.size(); ++i) {
            if (m_headings[i].anchor.compare(anchor, cs) == 0) {
                scrollToHeading(i);
                return true;
            }
        }
    }
    // Not a heading: maybe an anchor in raw HTML (<a name="...">).
    if (!m_rawMode && m_anchorBlock.contains(anchor)) {
        pushHistory();
        m_view->scrollToAnchor(anchor);
        return true;
    }
    return false;
}

void DocumentTab::scrollToHeading(int index)
{
    const int y = headingTop(index);
    if (y < 0)
        return;
    pushHistory();
    scrollToY(y);
    // Near the end the heading can't reach the top of the view; it's still
    // the one the reader asked for.
    setCurrentHeading(index);
}

void DocumentTab::pushHistory()
{
    m_backStack.append(m_view->verticalScrollBar()->value());
    m_forwardStack.clear();
    emit historyChanged();
}

void DocumentTab::goBack()
{
    if (m_backStack.isEmpty())
        return;
    m_forwardStack.append(m_view->verticalScrollBar()->value());
    scrollToY(m_backStack.takeLast());
    emit historyChanged();
}

void DocumentTab::goForward()
{
    if (m_forwardStack.isEmpty())
        return;
    m_backStack.append(m_view->verticalScrollBar()->value());
    scrollToY(m_forwardStack.takeLast());
    emit historyChanged();
}

void DocumentTab::linkActivated(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    const QString fragment = url.fragment(QUrl::FullyDecoded);

    // "#section": within this document.
    if (scheme.isEmpty() && url.path().isEmpty()) {
        if (!scrollToAnchor(fragment))
            emit statusMessage(tr("No heading \"%1\" in this document").arg(fragment));
        return;
    }

    if (scheme == QLatin1String("wikilink")) {
        openWikilink(url.path(QUrl::FullyDecoded), fragment);
        return;
    }

    // Web, mail, and anything else with a real scheme: the system handles it.
    if (scheme.size() > 1 && scheme != QLatin1String("file")) {
        QDesktopServices::openUrl(url);
        return;
    }

    QString path;
    if (scheme == QLatin1String("file"))
        path = url.toLocalFile();
    else if (scheme.size() == 1) // "C:/docs/x.md" parses with scheme "c"
        path = url.toString(QUrl::RemoveFragment | QUrl::PreferLocalFile);
    else
        path = QDir(QFileInfo(m_filePath).absolutePath()).filePath(url.path(QUrl::FullyDecoded));
    path = QFileInfo(path).absoluteFilePath();

    if (path == m_filePath) {
        if (!fragment.isEmpty())
            scrollToAnchor(fragment);
        return;
    }
    const QFileInfo info(path);
    if (!info.exists()) {
        emit statusMessage(tr("Not found: %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    if (info.isFile() && markdownSuffixes().contains(info.suffix().toLower())) {
        emit openFileRequested(path, fragment);
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

// [[Note]], [[Note#Heading]], [[#Heading]]. Notes are found the way note
// apps do it: by name, first beside this file, then anywhere under the
// vault root (the nearest folder above holding ".obsidian"), or under this
// file's folder when there is no vault.
void DocumentTab::openWikilink(const QString &target, const QString &heading)
{
    const QString anchor = MarkdownRenderer::slugify(heading);
    const QString name = target.trimmed();
    if (name.isEmpty()) {
        if (!scrollToAnchor(anchor))
            emit statusMessage(tr("No heading \"%1\" in this document").arg(heading));
        return;
    }

    const QString fileName = markdownSuffixes().contains(QFileInfo(name).suffix().toLower())
        ? name
        : name + QStringLiteral(".md");
    const QDir here = QFileInfo(m_filePath).absoluteDir();

    QString found;
    if (QFileInfo(here.filePath(fileName)).isFile()) {
        found = here.filePath(fileName);
    } else {
        // Search root: an Obsidian vault around the note, else the folder
        // open in the Files sidebar (when it contains the note), else the
        // note's own folder.
        QDir root = here;
        bool inVault = false;
        for (QDir up = here; ; ) {
            if (QFileInfo(up.filePath(QStringLiteral(".obsidian"))).isDir()) {
                root = up;
                inVault = true;
                break;
            }
            if (!up.cdUp())
                break;
        }
        if (!inVault && !m_workspaceRoot.isEmpty()) {
            const QString ws = QDir::cleanPath(m_workspaceRoot) + QLatin1Char('/');
            if (QDir::cleanPath(m_filePath).startsWith(ws, Qt::CaseInsensitive))
                root = QDir(m_workspaceRoot);
        }
        // Match on the file name alone (a target may include folders), case-
        // insensitively, and give up after a bounded walk of a huge tree.
        const QString wanted = QFileInfo(fileName).fileName();
        const QString wantedPath = QDir::fromNativeSeparators(fileName);
        QDirIterator it(root.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
        for (int seen = 0; it.hasNext() && seen < 20000; ++seen) {
            const QString path = it.next();
            if (it.fileName().compare(wanted, Qt::CaseInsensitive) == 0
                && path.endsWith(wantedPath, Qt::CaseInsensitive)) {
                found = path;
                break;
            }
        }
    }

    if (found.isEmpty()) {
        emit statusMessage(tr("No note named \"%1\"").arg(name));
        return;
    }
    found = QFileInfo(found).absoluteFilePath();
    if (found == m_filePath)
        scrollToAnchor(anchor);
    else
        emit openFileRequested(found, anchor);
}

// ---------------------------------------------------------------------------
// Font, zoom, raw mode

void DocumentTab::applyFont()
{
    QFont font = QApplication::font();
    if (m_rawMode)
        font.setFamily(monoFamily());
    font.setPointSizeF(m_baseFontSize * std::pow(kZoomFactor, m_zoomSteps));
    m_view->setFont(font);
    m_view->setColumnChars(m_rawMode ? kRawColumnChars : kRenderedColumnChars);
}

void DocumentTab::setBaseFontSize(qreal points)
{
    if (qFuzzyCompare(points, m_baseFontSize))
        return;
    const Place place = capturePlace();
    m_baseFontSize = points;
    applyFont();
    restorePlace(place);
}

void DocumentTab::zoomBy(int steps)
{
    const int target = qBound(kMinZoomSteps, m_zoomSteps + steps, kMaxZoomSteps);
    if (target == m_zoomSteps)
        return;
    const Place place = capturePlace();
    m_zoomSteps = target;
    applyFont();
    restorePlace(place);
    emit zoomChanged();
}

void DocumentTab::resetZoom()
{
    zoomBy(-m_zoomSteps);
}

int DocumentTab::zoomPercent() const
{
    return int(std::lround(100.0 * std::pow(kZoomFactor, m_zoomSteps)));
}

void DocumentTab::setRawMode(bool raw)
{
    if (raw == m_rawMode)
        return;
    // Headings are the shared landmarks between the two views.
    const Place place = capturePlace();
    m_rawMode = raw;
    applyFont();
    renderContent();
    restorePlace(place);
}

int DocumentTab::currentSourceLine() const
{
    if (m_rawMode) {
        // Plain text: one block per source line.
        return m_view->cursorForPosition(QPoint(0, 4)).blockNumber() + 1;
    }

    // Find the current heading's line: the n-th ATX heading of the source,
    // ignoring '#' lines inside fenced code. (Setext headings, "Title\n===",
    // aren't counted by this scan; documents using them land on line 1.)
    const int target = m_currentHeading;
    if (target < 0)
        return 1;
    const QStringList lines = QString::fromUtf8(m_source).split(QLatin1Char('\n'));
    static const QRegularExpression atx(QStringLiteral("^ {0,3}#{1,6}(\\s|$)"));
    static const QRegularExpression fence(QStringLiteral("^ {0,3}(`{3,}|~{3,})"));
    QString openFence;
    int seen = -1;
    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines[i];
        const QRegularExpressionMatch f = fence.match(line);
        if (f.hasMatch()) {
            const QString marker = f.captured(1);
            if (openFence.isEmpty())
                openFence = marker.left(1).repeated(marker.size());
            else if (marker.startsWith(openFence.left(1)) && marker.size() >= openFence.size())
                openFence.clear();
            continue;
        }
        if (openFence.isEmpty() && atx.match(line).hasMatch() && ++seen == target)
            return i + 1;
    }
    return 1;
}

// ---------------------------------------------------------------------------
// Reload

bool DocumentTab::reload()
{
    QByteArray data;
    if (!readFile(&data))
        return false;
    const Place place = capturePlace();
    const auto back = m_backStack;
    const auto forward = m_forwardStack;
    m_source = data;
    m_valid = true;
    renderContent();
    restorePlace(place);
    // Pixel history is approximate after an edit, but better kept than lost.
    m_backStack = back;
    m_forwardStack = forward;
    emit reloaded();
    return true;
}

void DocumentTab::setAutoReload(bool enabled)
{
    if (enabled == (m_watcher != nullptr))
        return;
    if (enabled) {
        m_watcher = new QFileSystemWatcher(this);
        m_watcher->addPath(m_filePath);
        connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
            m_reloadAttempts = 0;
            m_reloadTimer->start();
        });
    } else {
        delete m_watcher;
        m_watcher = nullptr;
        m_reloadTimer->stop();
    }
}

void DocumentTab::reloadFromWatcher()
{
    if (!m_watcher)
        return;
    // Editors that save by delete+rename drop the watch; the file may also
    // be briefly missing. Retry a few times before giving up.
    const bool exists = QFileInfo::exists(m_filePath);
    if (exists && !m_watcher->files().contains(m_filePath))
        m_watcher->addPath(m_filePath);
    if (exists) {
        QByteArray data;
        if (readFile(&data)) {
            if (data != m_source)
                reload();
            return;
        }
    }
    if (++m_reloadAttempts < kMaxReloadAttempts)
        m_reloadTimer->start();
}

// ---------------------------------------------------------------------------
// Search

void DocumentTab::setSearchText(const QString &text)
{
    if (text == m_searchText)
        return;
    m_searchText = text;
    refreshSearch(false);
    // Jump to the first match at or after the current position, like a
    // browser's find-as-you-type.
    if (!m_matches.isEmpty()) {
        const int top = m_view->cursorForPosition(QPoint(0, 0)).position();
        int first = 0;
        for (int i = 0; i < m_matches.size(); ++i) {
            if (m_matches[i].selectionStart() >= top) {
                first = i;
                break;
            }
        }
        jumpToMatch(first);
    }
}

void DocumentTab::refreshSearch(bool keepCurrent)
{
    const int previous = m_currentMatch;
    m_matches.clear();
    m_currentMatch = -1;
    if (!m_searchText.isEmpty()) {
        QTextDocument *doc = m_view->document();
        QTextCursor cursor(doc);
        while (m_matches.size() < kMaxMatches) {
            cursor = doc->find(m_searchText, cursor);
            if (cursor.isNull())
                break;
            m_matches.append(cursor);
        }
        if (keepCurrent && previous >= 0 && !m_matches.isEmpty())
            m_currentMatch = qMin(previous, int(m_matches.size()) - 1);
    }
    applyHighlights();
    emit searchStatusChanged();
}

void DocumentTab::applyHighlights()
{
    const bool dark = RenderTheme::forPalette().dark;
    QTextCharFormat all;
    all.setBackground(dark ? QColor(0x5c, 0x4b, 0x00) : QColor(0xff, 0xf1, 0x8c));
    QTextCharFormat current;
    current.setBackground(dark ? QColor(0xc2, 0x7c, 0x0e) : QColor(0xff, 0xa5, 0x2b));
    if (!dark)
        current.setForeground(QColor(0x1f, 0x23, 0x28));

    QList<QTextEdit::ExtraSelection> selections;
    selections.reserve(m_matches.size());
    for (int i = 0; i < m_matches.size(); ++i)
        selections.append({m_matches[i], i == m_currentMatch ? current : all});
    m_view->setExtraSelections(selections);
}

void DocumentTab::findNext()
{
    if (m_matches.isEmpty())
        return;
    jumpToMatch((m_currentMatch + 1) % m_matches.size());
}

void DocumentTab::findPrevious()
{
    if (m_matches.isEmpty())
        return;
    jumpToMatch(m_currentMatch <= 0 ? int(m_matches.size()) - 1 : m_currentMatch - 1);
}

void DocumentTab::jumpToMatch(int index)
{
    m_currentMatch = index;
    applyHighlights();
    const QRect rect = m_view->cursorRect(m_matches[index]);
    const int height = m_view->viewport()->height();
    if (rect.top() < 0 || rect.bottom() > height) {
        QScrollBar *bar = m_view->verticalScrollBar();
        bar->setValue(bar->value() + rect.top() - height / 3);
    }
    emit searchStatusChanged();
}

QString DocumentTab::searchStatus() const
{
    if (m_searchText.isEmpty())
        return QString();
    if (m_matches.isEmpty())
        return tr("No matches");
    const QString count = m_matches.size() >= kMaxMatches
        ? QStringLiteral("%1+").arg(kMaxMatches)
        : QString::number(m_matches.size());
    if (m_currentMatch >= 0)
        return tr("%1 of %2").arg(m_currentMatch + 1).arg(count);
    return tr("%1 matches").arg(count);
}

// ---------------------------------------------------------------------------
// Printing

QTextDocument *DocumentTab::createPrintDocument() const
{
    auto *doc = new QTextDocument(m_view);
    doc->setBaseUrl(m_view->document()->baseUrl());
    QFont font = QApplication::font();
    font.setPointSizeF(m_baseFontSize);
    if (m_rawMode) {
        font.setFamily(monoFamily());
        doc->setDefaultFont(font);
        QByteArray text = m_source;
        if (text.startsWith("\xEF\xBB\xBF"))
            text.remove(0, 3);
        doc->setPlainText(QString::fromUtf8(text));
    } else {
        // Paper is white: always print with the light theme.
        const RenderTheme theme = RenderTheme::light();
        doc->setDefaultFont(font);
        doc->setDefaultStyleSheet(MarkdownRenderer::styleSheet(theme));
        doc->setHtml(MarkdownRenderer::render(m_source, theme).html);
    }
    return doc;
}
