#include "CodeHighlighter.h"

#ifdef YAMR_HAVE_KSYNTAXHIGHLIGHTING

#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/State>
#include <KSyntaxHighlighting/SyntaxHighlighter>
#include <KSyntaxHighlighting/Theme>

#include <QHash>

namespace {
using namespace KSyntaxHighlighting;

Repository &repository()
{
    // Loading the definition index takes a few tens of milliseconds; do it
    // once, and only when a document actually needs it.
    static Repository repo;
    return repo;
}

// Fence info words that neither a file extension nor a definition name
// resolves on their own.
const QHash<QString, QString> &aliases()
{
    static const QHash<QString, QString> map = {
        {QStringLiteral("sh"), QStringLiteral("Bash")},
        {QStringLiteral("shell"), QStringLiteral("Bash")},
        {QStringLiteral("console"), QStringLiteral("Bash")},
        {QStringLiteral("shell-session"), QStringLiteral("Bash")},
        {QStringLiteral("zsh"), QStringLiteral("Zsh")},
        {QStringLiteral("ps"), QStringLiteral("PowerShell")},
        {QStringLiteral("ps1"), QStringLiteral("PowerShell")},
        {QStringLiteral("pwsh"), QStringLiteral("PowerShell")},
        {QStringLiteral("bat"), QStringLiteral("MS-DOS Batch")},
        {QStringLiteral("cmd"), QStringLiteral("MS-DOS Batch")},
        {QStringLiteral("c++"), QStringLiteral("C++")},
        {QStringLiteral("cs"), QStringLiteral("C#")},
        {QStringLiteral("csharp"), QStringLiteral("C#")},
        {QStringLiteral("f#"), QStringLiteral("FSharp")},
        {QStringLiteral("objc"), QStringLiteral("Objective-C")},
        {QStringLiteral("objective-c"), QStringLiteral("Objective-C")},
        {QStringLiteral("js"), QStringLiteral("JavaScript")},
        {QStringLiteral("jsx"), QStringLiteral("JavaScript React (JSX)")},
        {QStringLiteral("ts"), QStringLiteral("TypeScript")},
        {QStringLiteral("tsx"), QStringLiteral("TypeScript React (TSX)")},
        {QStringLiteral("py"), QStringLiteral("Python")},
        {QStringLiteral("python3"), QStringLiteral("Python")},
        {QStringLiteral("rb"), QStringLiteral("Ruby")},
        {QStringLiteral("rs"), QStringLiteral("Rust")},
        {QStringLiteral("golang"), QStringLiteral("Go")},
        {QStringLiteral("kt"), QStringLiteral("Kotlin")},
        {QStringLiteral("yml"), QStringLiteral("YAML")},
        {QStringLiteral("md"), QStringLiteral("Markdown")},
        {QStringLiteral("html"), QStringLiteral("HTML")},
        {QStringLiteral("xml"), QStringLiteral("XML")},
        {QStringLiteral("svg"), QStringLiteral("XML")},
        {QStringLiteral("diff"), QStringLiteral("Diff")},
        {QStringLiteral("patch"), QStringLiteral("Diff")},
        {QStringLiteral("dockerfile"), QStringLiteral("Dockerfile")},
        {QStringLiteral("docker"), QStringLiteral("Dockerfile")},
        {QStringLiteral("make"), QStringLiteral("Makefile")},
        {QStringLiteral("makefile"), QStringLiteral("Makefile")},
        {QStringLiteral("cmake"), QStringLiteral("CMake")},
        {QStringLiteral("tex"), QStringLiteral("LaTeX")},
        {QStringLiteral("latex"), QStringLiteral("LaTeX")},
        {QStringLiteral("vim"), QStringLiteral("Vim Script")},
        {QStringLiteral("viml"), QStringLiteral("Vim Script")},
        {QStringLiteral("ini"), QStringLiteral("INI Files")},
        {QStringLiteral("toml"), QStringLiteral("TOML")},
        {QStringLiteral("json5"), QStringLiteral("JSON")},
        {QStringLiteral("jsonc"), QStringLiteral("JSON")},
        {QStringLiteral("proto"), QStringLiteral("Protobuf")},
        {QStringLiteral("graphql"), QStringLiteral("GraphQL")},
        {QStringLiteral("sql"), QStringLiteral("SQL")},
    };
    return map;
}

Definition definitionFor(const QString &language)
{
    static QHash<QString, Definition> cache;
    const QString key = language.trimmed().toLower();
    if (key.isEmpty())
        return {};
    const auto it = cache.constFind(key);
    if (it != cache.constEnd())
        return *it;

    Repository &repo = repository();
    Definition def;
    if (const auto alias = aliases().constFind(key); alias != aliases().constEnd())
        def = repo.definitionForName(*alias);
    if (!def.isValid())
        def = repo.definitionForName(language.trimmed()); // "Python", "C++", ...
    if (!def.isValid()) {
        // Case-insensitive name match ("python", "rust", "go").
        const QList<Definition> all = repo.definitions();
        for (const Definition &d : all) {
            if (d.name().compare(key, Qt::CaseInsensitive) == 0) {
                def = d;
                break;
            }
        }
    }
    if (!def.isValid())
        def = repo.definitionForFileName(QStringLiteral("file.") + key); // "cpp", "rs"
    if (!def.isValid())
        def = repo.definitionForFileName(key); // "Dockerfile", "CMakeLists.txt"
    cache.insert(key, def);
    return def;
}

Theme themeFor(bool dark)
{
    Repository &repo = repository();
    Theme theme = repo.theme(dark ? QStringLiteral("GitHub Dark") : QStringLiteral("GitHub Light"));
    if (!theme.isValid())
        theme = repo.defaultTheme(dark ? Repository::DarkTheme : Repository::LightTheme);
    return theme;
}

// Turns highlighter callbacks into HTML for one line at a time.
class HtmlWriter : public AbstractHighlighter
{
public:
    QString out;

    void writeLine(QStringView line)
    {
        m_line = line;
        m_done = 0;
        m_state = highlightLine(line, m_state);
        if (m_done < line.size()) // anything the definition left unformatted
            out += line.mid(m_done).toString().toHtmlEscaped();
    }

protected:
    void applyFormat(int offset, int length, const Format &format) override
    {
        if (offset > m_done)
            out += m_line.mid(m_done, offset - m_done).toString().toHtmlEscaped();
        const QString text = m_line.mid(offset, length).toString().toHtmlEscaped();
        m_done = offset + length;

        const Theme t = theme();
        if (!format.isValid() || format.isDefaultTextStyle(t)) {
            out += text;
            return;
        }
        QString style;
        if (format.hasTextColor(t))
            style += QStringLiteral("color:%1;").arg(format.textColor(t).name());
        if (format.isBold(t))
            style += QStringLiteral("font-weight:bold;");
        if (format.isItalic(t))
            style += QStringLiteral("font-style:italic;");
        if (format.isUnderline(t))
            style += QStringLiteral("text-decoration:underline;");
        if (style.isEmpty()) {
            out += text;
            return;
        }
        out += QStringLiteral("<span style=\"%1\">%2</span>").arg(style, text);
    }

private:
    QStringView m_line;
    qsizetype m_done = 0;
    State m_state;
};
} // namespace

bool CodeHighlighter::available()
{
    return true;
}

QString CodeHighlighter::toHtml(const QString &code, const QString &language, bool dark)
{
    const Definition def = definitionFor(language);
    if (!def.isValid())
        return QString();

    HtmlWriter writer;
    writer.setDefinition(def);
    writer.setTheme(themeFor(dark));
    writer.out.reserve(code.size() * 3);

    const QStringList lines = code.split(QLatin1Char('\n'));
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (i > 0)
            writer.out += QLatin1Char('\n');
        writer.writeLine(lines[i]);
    }
    return writer.out;
}

QObject *CodeHighlighter::attachMarkdownSource(QTextDocument *document, bool dark)
{
    const Definition def = repository().definitionForName(QStringLiteral("Markdown"));
    if (!def.isValid())
        return nullptr;
    auto *highlighter = new SyntaxHighlighter(document);
    highlighter->setTheme(themeFor(dark));
    highlighter->setDefinition(def);
    return highlighter;
}

void CodeHighlighter::setDark(QObject *highlighter, bool dark)
{
    if (auto *h = qobject_cast<SyntaxHighlighter *>(highlighter)) {
        h->setTheme(themeFor(dark));
        h->rehighlight();
    }
}

#else // !YAMR_HAVE_KSYNTAXHIGHLIGHTING

bool CodeHighlighter::available()
{
    return false;
}

QString CodeHighlighter::toHtml(const QString &, const QString &, bool)
{
    return QString();
}

QObject *CodeHighlighter::attachMarkdownSource(QTextDocument *, bool)
{
    return nullptr;
}

void CodeHighlighter::setDark(QObject *, bool)
{
}

#endif
