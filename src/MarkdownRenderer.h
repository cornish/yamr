#pragma once

#include <QByteArray>
#include <QColor>
#include <QString>
#include <QVector>

// Colors the rendered page uses, beyond the widget palette's text/base.
// Picked per light/dark so code blocks, tables, and quotes read well in both.
struct RenderTheme
{
    bool dark = false;
    QColor text;
    QColor muted;        // blockquotes, front matter
    QColor link;
    QColor codeBackground;
    QColor border;       // table rules, blockquote bar
    QColor headerBackground;
    QString monoFamily;  // resolved to an installed font

    static RenderTheme light();
    static RenderTheme darkTheme();
    static RenderTheme forPalette(); // matches the current application palette
};

struct Heading
{
    int level = 1;  // 1..6
    QString text;   // plain text, for the outline
    QString anchor; // GitHub-style slug, unique within the document
};

struct RenderResult
{
    QString html;
    QVector<Heading> headings;
};

// Markdown (GitHub dialect: tables, task lists, strikethrough, autolinks)
// to the HTML subset QTextBrowser understands. md4c does the parsing; this
// class writes HTML shaped for Qt's rich-text engine rather than browsers:
// tables instead of CSS boxes for code blocks and quotes, named anchors on
// headings, and alt text in place of remote images (yamr never fetches from
// the network).
class MarkdownRenderer
{
public:
    static RenderResult render(const QByteArray &markdown, const RenderTheme &theme);

    // Default stylesheet to install on the QTextDocument alongside the HTML.
    static QString styleSheet(const RenderTheme &theme);

    // "Getting Started!" -> "getting-started", as GitHub does.
    static QString slugify(const QString &text);

    // Splits a leading YAML front matter block ("---" ... "---") off the
    // document. Returns the front matter text (without fences), or empty.
    static QByteArray splitFrontMatter(QByteArray &markdown);
};
