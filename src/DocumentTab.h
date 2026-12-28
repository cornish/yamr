#pragma once

#include "MarkdownRenderer.h"

#include <QHash>
#include <QTextCursor>
#include <QUrl>
#include <QVector>
#include <QWidget>

class MarkdownView;
class QFileSystemWatcher;
class QTextDocument;
class QTimer;

// One open Markdown file: the view, its rendered content, and its search
// and history state. The search UI itself lives in the main toolbar and
// drives the current tab.
class DocumentTab : public QWidget
{
    Q_OBJECT

public:
    explicit DocumentTab(const QString &filePath, QWidget *parent = nullptr);

    bool isValid() const { return m_valid; }
    QString filePath() const { return m_filePath; }
    MarkdownView *view() const { return m_view; }
    const QVector<Heading> &headings() const { return m_headings; }

    // Re-renders from the bytes already in memory (theme or font change).
    void rerender();

    // Reading position as a fraction of the document (0 = top).
    double scrollFraction() const;
    void restoreScrollFraction(double fraction);

    // Scrolls to a heading by anchor (case-insensitive fallback, as links
    // in the wild are sloppy about case). A navigation jump: adds history.
    bool scrollToAnchor(const QString &anchor);
    void scrollToHeading(int index);
    int currentHeading() const { return m_currentHeading; }

    // Text size: the base point size comes from Preferences; zoom steps are
    // per tab and never persisted (every document opens the same way).
    void setBaseFontSize(qreal points);
    void zoomBy(int steps);
    void resetZoom();
    int zoomPercent() const;

    // The 1-based line in the file the reader is looking at, for opening
    // an editor there: exact in the source view; in the rendered view, the
    // line of the heading being read (or 1 above the first heading).
    int currentSourceLine() const;

    // Raw source view (Ctrl+U).
    bool isRawMode() const { return m_rawMode; }
    void setRawMode(bool raw);

    // Search (driven by the toolbar Find box).
    QString searchText() const { return m_searchText; }
    void setSearchText(const QString &text);
    void findNext();
    void findPrevious();
    QString searchStatus() const; // e.g. "3 of 12", "No matches"

    // In-document navigation history (anchor links, outline clicks).
    void goBack();
    void goForward();
    bool canGoBack() const { return !m_backStack.isEmpty(); }
    bool canGoForward() const { return !m_forwardStack.isEmpty(); }

    // Re-reads the file from disk, keeping your place. On failure (e.g. the
    // file is mid-write) the current content stays on screen.
    bool reload();
    void setAutoReload(bool enabled);

    // The folder open in the Files sidebar, if any: wikilinks search it
    // when the note isn't inside an Obsidian vault.
    void setWorkspaceRoot(const QString &folder) { m_workspaceRoot = folder; }

    // A fresh light-themed copy of the content for printing / PDF export.
    // Parented to the view so images resolve; the caller deletes it.
    QTextDocument *createPrintDocument() const;

signals:
    void historyChanged();
    void searchStatusChanged();
    void headingsChanged();
    void currentHeadingChanged(int index);
    void zoomChanged();
    void reloaded();
    // A link to another local Markdown file (fragment may be empty).
    void openFileRequested(const QString &path, const QString &fragment);
    void statusMessage(const QString &message);

private:
    bool readFile(QByteArray *out) const;
    void renderContent();
    void indexAnchors();
    int headingTop(int index) const;
    void updateCurrentHeading();
    void setCurrentHeading(int index);
    void scrollToY(int y);
    void pushHistory();
    void linkActivated(const QUrl &url);
    void openWikilink(const QString &target, const QString &heading);
    void reloadFromWatcher();
    void applyFont();

    // Where the reader is, in terms that survive a re-render: the heading
    // above the top of the view and how far past it they've scrolled.
    struct Place {
        QString anchor;
        int offset = 0;
        double fraction = 0.0;
    };
    Place capturePlace() const;
    void restorePlace(const Place &place);

    void refreshSearch(bool keepCurrent);
    void jumpToMatch(int index);
    void applyHighlights();

    QString m_filePath;
    QString m_workspaceRoot;
    bool m_valid = false;
    QByteArray m_source;

    MarkdownView *m_view = nullptr;
    QVector<Heading> m_headings;
    QHash<QString, int> m_anchorBlock; // anchor -> block position
    int m_currentHeading = -1;

    bool m_rawMode = false;
    QObject *m_sourceHighlighter = nullptr; // colors View Source; owned by the document
    qreal m_baseFontSize = 11.0;
    int m_zoomSteps = 0;

    QString m_searchText;
    QVector<QTextCursor> m_matches;
    int m_currentMatch = -1;

    QVector<int> m_backStack;
    QVector<int> m_forwardStack;

    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_reloadTimer = nullptr;
    int m_reloadAttempts = 0;
};
