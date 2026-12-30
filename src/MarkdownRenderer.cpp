#include "MarkdownRenderer.h"
#include "CodeHighlighter.h"

#include <QApplication>
#include <QFontDatabase>
#include <QHash>
#include <QPalette>
#include <QStyleHints>

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

extern "C" {
#include "md4c.h"
#include "entity.h"
}

namespace {

// --- small UTF-8 helpers ---------------------------------------------------

void appendCodepoint(std::string &out, unsigned cp)
{
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        cp = 0xFFFD;
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 0;
}

// "&amp;", "&#169;", "&#x1F600;" -> UTF-8 text (unescaped).
void appendEntity(std::string &out, const char *text, size_t size)
{
    if (size > 3 && text[1] == '#') {
        unsigned cp = 0;
        if (text[2] == 'x' || text[2] == 'X') {
            for (size_t i = 3; i < size - 1; ++i)
                cp = 16 * cp + unsigned(hexValue(text[i]));
        } else {
            for (size_t i = 2; i < size - 1; ++i)
                cp = 10 * cp + unsigned(text[i] - '0');
        }
        appendCodepoint(out, cp);
        return;
    }
    if (const ENTITY *ent = entity_lookup(text, size)) {
        appendCodepoint(out, ent->codepoints[0]);
        if (ent->codepoints[1])
            appendCodepoint(out, ent->codepoints[1]);
        return;
    }
    out.append(text, size); // unknown entity: show it literally
}

void appendEscaped(std::string &out, const char *text, size_t size)
{
    for (size_t i = 0; i < size; ++i) {
        switch (text[i]) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += text[i]; break;
        }
    }
}

void appendEscaped(std::string &out, const std::string &text)
{
    appendEscaped(out, text.data(), text.size());
}

// An md4c attribute (link href, image src, ...) as plain UTF-8 text.
std::string attributeText(const MD_ATTRIBUTE &attr)
{
    std::string out;
    if (!attr.text)
        return out;
    for (int i = 0; attr.substr_offsets[i] < attr.size; ++i) {
        const MD_OFFSET begin = attr.substr_offsets[i];
        const MD_OFFSET end = attr.substr_offsets[i + 1];
        const char *text = attr.text + begin;
        const size_t size = end - begin;
        switch (attr.substr_types[i]) {
        case MD_TEXT_ENTITY: appendEntity(out, text, size); break;
        case MD_TEXT_NULLCHAR: appendCodepoint(out, 0xFFFD); break;
        default: out.append(text, size); break;
        }
    }
    return out;
}

bool isRemoteUrl(const std::string &url)
{
    const auto startsWith = [&url](const char *prefix) {
        return QByteArray::fromStdString(url).toLower().startsWith(prefix);
    };
    return startsWith("http:") || startsWith("https:") || startsWith("//")
        || startsWith("ftp:") || startsWith("data:");
}

std::string colorName(const QColor &color)
{
    return color.name().toStdString();
}

// --- renderer state ----------------------------------------------------------

struct Renderer
{
    const RenderTheme &theme;
    std::string out;

    // Heading capture: the anchor is inserted at the heading's start once
    // its full text (and so its slug) is known.
    size_t headingInsertPos = 0;
    int headingLevel = 0;
    std::string headingText;
    QVector<Heading> headings;
    QHash<QString, int> slugCounts;

    // Image capture: alt text arrives as text callbacks between enter/leave.
    // Code block capture: highlighted as a whole when the block closes.
    bool inCodeBlock = false;
    std::string codeText;
    std::string codeLanguage;

    int imageDepth = 0;
    std::string imageSrc;
    std::string imageTitle;
    std::string imageAlt;

    int linkDepth = 0;

    // Position just past "<p" of the open paragraph (npos outside one), so
    // a paragraph holding an image can drop the 140% line height, which
    // would otherwise pad the image line with a large gap.
    size_t paragraphTagPos = std::string::npos;
    bool paragraphPatched = false;

    // Open blockquotes: where each starts and where its body starts.
    struct QuoteFrame {
        size_t openPos;
        size_t bodyPos;
    };
    std::vector<QuoteFrame> quoteStack;

    // Positions just past "<ul" for each open list, so a list that turns out
    // to hold task items can drop its bullets retroactively.
    std::vector<size_t> listTagPos;
    std::vector<bool> listPatched;

    // Open footnote definition: where it starts, so its back-links can go
    // at the end of its last paragraph when it closes.
    size_t footnoteDefStart = 0;

    explicit Renderer(const RenderTheme &t) : theme(t) {}

    void text(const char *s, size_t n) { out.append(s, n); }
    void text(const char *s) { out += s; }

    void addPlainText(const char *s, size_t n)
    {
        if (inCodeBlock) {
            codeText.append(s, n);
            return;
        }
        if (imageDepth > 0) {
            imageAlt.append(s, n);
            return;
        }
        if (headingLevel > 0)
            headingText.append(s, n);
        appendEscaped(out, s, n);
    }

    void openCodeBlock(const MD_BLOCK_CODE_DETAIL *detail)
    {
        out += "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"12\" border=\"0\" "
               "style=\"margin-top: 4px; margin-bottom: 12px;\" bgcolor=\"";
        out += colorName(theme.codeBackground);
        out += "\"><tr><td><pre class=\"code\">";
        inCodeBlock = true;
        codeText.clear();
        codeLanguage = attributeText(detail->lang);
    }

    void closeCodeBlock()
    {
        inCodeBlock = false;
        // md4c ends every code line with '\n'; highlight without the last.
        if (!codeText.empty() && codeText.back() == '\n')
            codeText.pop_back();
        const QString highlighted = codeLanguage.empty()
            ? QString()
            : CodeHighlighter::toHtml(QString::fromStdString(codeText),
                                      QString::fromStdString(codeLanguage), theme.dark);
        if (highlighted.isNull())
            appendEscaped(out, codeText);
        else
            out += highlighted.toStdString();
        out += "</pre></td></tr></table>\n";
    }

    static std::string quoteOpenTag(const QColor &bar, const char *bodyClass)
    {
        std::string tag = "<table cellspacing=\"0\" cellpadding=\"0\" border=\"0\" "
                          "style=\"margin-top: 4px; margin-bottom: 12px;\">"
                          "<tr><td width=\"4\" bgcolor=\"";
        tag += colorName(bar);
        tag += "\"></td><td class=\"";
        tag += bodyClass;
        tag += "\">";
        return tag;
    }

    void openQuote()
    {
        quoteStack.push_back({out.size(), 0});
        out += quoteOpenTag(theme.border, "quotebody");
        quoteStack.back().bodyPos = out.size();
    }

    void closeQuote()
    {
        const QuoteFrame frame = quoteStack.back();
        quoteStack.pop_back();
        convertAlert(frame);
        out += "</td></tr></table>\n";
    }

    // GitHub alerts: a quote whose first line is exactly "[!NOTE]" (or TIP,
    // IMPORTANT, WARNING, CAUTION) becomes a colored callout with a title.
    // Checked when the quote closes, by rewriting what was emitted for it;
    // only positions before the quote are still pending, so nothing shifts.
    void convertAlert(const QuoteFrame &frame)
    {
        static const struct { const char *marker; const char *title; QRgb light; QRgb dark; } kinds[] = {
            {"NOTE", "Note", 0x0969da, 0x4493f8},
            {"TIP", "Tip", 0x1a7f37, 0x3fb950},
            {"IMPORTANT", "Important", 0x8250df, 0xab7df8},
            {"WARNING", "Warning", 0x9a6700, 0xd29922},
            {"CAUTION", "Caution", 0xd1242f, 0xf85149},
        };
        const std::string prefix = "<p>[!";
        if (out.compare(frame.bodyPos, prefix.size(), prefix) != 0)
            return;
        const size_t nameStart = frame.bodyPos + prefix.size();
        const size_t close = out.find(']', nameStart);
        if (close == std::string::npos || close - nameStart > 10)
            return;
        const QByteArray name =
            QByteArray::fromStdString(out.substr(nameStart, close - nameStart)).toUpper();
        const auto *kind = std::find_if(std::begin(kinds), std::end(kinds),
                                        [&](const auto &k) { return name == k.marker; });
        if (kind == std::end(kinds))
            return;

        // The marker must be alone on its line: followed by a line break
        // (more text follows in the same paragraph) or the paragraph's end.
        size_t after = close + 1;
        while (after < out.size() && (out[after] == ' ' || out[after] == '\t'))
            ++after;
        std::string rest;
        if (out.compare(after, 1, "\n") == 0) {
            rest = "<p>" + out.substr(after + 1);
        } else if (out.compare(after, 4, "</p>") == 0) {
            size_t next = after + 4;
            if (out.compare(next, 1, "\n") == 0)
                ++next;
            rest = out.substr(next);
        } else {
            return;
        }

        const QColor color = QColor::fromRgb(theme.dark ? kind->dark : kind->light);
        std::string rebuilt = quoteOpenTag(color, "alertbody");
        rebuilt += "<p style=\"color: ";
        rebuilt += colorName(color);
        rebuilt += "; margin-bottom: 0;\"><b>";
        rebuilt += kind->title;
        rebuilt += "</b></p>\n";
        // Keep the body snug under its title.
        if (rest.compare(0, 3, "<p>") == 0)
            rest.replace(0, 3, "<p style=\"margin-top: 4px;\">");
        rebuilt += rest;
        out.replace(frame.openPos, std::string::npos, rebuilt);
    }

    void finishHeading()
    {
        const QString plain = QString::fromUtf8(headingText.data(), qsizetype(headingText.size()));
        QString slug = MarkdownRenderer::slugify(plain);
        if (slug.isEmpty())
            slug = QStringLiteral("section");
        const int seen = slugCounts.value(slug, 0);
        slugCounts.insert(slug, seen + 1);
        if (seen > 0)
            slug += QLatin1Char('-') + QString::number(seen);

        std::string anchor = "<a name=\"";
        appendEscaped(anchor, slug.toStdString());
        anchor += "\"></a>";
        out.insert(headingInsertPos, anchor);

        headings.push_back({headingLevel, plain.simplified(), slug});
        headingLevel = 0;
        headingText.clear();
    }

    void emitImage()
    {
        if (isRemoteUrl(imageSrc)) {
            // No network access, ever: show the alt text instead, linked to
            // the image unless it already sits inside a link (badges).
            const std::string label =
                imageAlt.empty() ? std::string("image") : imageAlt;
            if (linkDepth == 0) {
                out += "<a href=\"";
                appendEscaped(out, imageSrc);
                out += "\">";
            }
            out += "<span class=\"remoteimg\">[";
            appendEscaped(out, label);
            out += "]</span>";
            if (linkDepth == 0)
                out += "</a>";
            return;
        }
        if (paragraphTagPos != std::string::npos && !paragraphPatched) {
            out.insert(paragraphTagPos, " style=\"line-height: 100%;\"");
            paragraphPatched = true;
        }
        out += "<img src=\"";
        appendEscaped(out, imageSrc);
        out += "\" alt=\"";
        appendEscaped(out, imageAlt);
        out += "\"";
        if (!imageTitle.empty()) {
            out += " title=\"";
            appendEscaped(out, imageTitle);
            out += "\"";
        }
        out += " />";
    }

    // Footnotes, GitHub style: a superscript number links down to the note,
    // and each note ends with ↩ links back up to every place citing it.
    // Anchors are "fn-<id>" and "fnref-<id>-<n>", by md4c's numbering.
    void footnoteRef(const MD_SPAN_FOOTNOTE_REF_DETAIL *d)
    {
        const std::string id = std::to_string(d->id);
        out += "<sup><a name=\"fnref-" + id + "-" + std::to_string(d->ref_id)
             + "\" href=\"#fn-" + id + "\">" + id + "</a></sup>";
    }

    void openFootnotes()
    {
        out += "<hr />\n<ol class=\"footnotes\">\n";
        listTagPos.push_back(std::string::npos); // nested lists stay aligned
        listPatched.push_back(true);
    }

    void closeFootnotes()
    {
        out += "</ol>\n";
        listTagPos.pop_back();
        listPatched.pop_back();
    }

    void openFootnoteDef(const MD_BLOCK_FOOTNOTE_DEF_DETAIL *d)
    {
        out += "<li><a name=\"fn-" + std::to_string(d->id) + "\"></a>";
        footnoteDefStart = out.size();
    }

    void closeFootnoteDef(const MD_BLOCK_FOOTNOTE_DEF_DETAIL *d)
    {
        std::string back;
        const std::string id = std::to_string(d->id);
        for (unsigned n = 1; n <= d->ref_count; ++n) {
            back += " <a href=\"#fnref-" + id + "-" + std::to_string(n) + "\">\xE2\x86\xA9";
            if (d->ref_count > 1)
                back += "<sup>" + std::to_string(n) + "</sup>";
            back += "</a>";
        }
        // md4c's notes are inline content (one paragraph, no <p>), but
        // should one end with a paragraph, keep the arrows on its last line.
        const size_t lastP = out.rfind("</p>");
        if (lastP != std::string::npos && lastP >= footnoteDefStart
            && out.find_first_not_of(" \n", lastP + 4) == std::string::npos)
            out.insert(lastP, back);
        else
            out += back;
        out += "</li>\n";
    }
};

const char *alignAttr(MD_ALIGN align)
{
    switch (align) {
    case MD_ALIGN_LEFT: return " align=\"left\"";
    case MD_ALIGN_CENTER: return " align=\"center\"";
    case MD_ALIGN_RIGHT: return " align=\"right\"";
    default: return "";
    }
}

int enterBlock(MD_BLOCKTYPE type, void *detail, void *userdata)
{
    auto &r = *static_cast<Renderer *>(userdata);
    switch (type) {
    case MD_BLOCK_DOC: break;
    case MD_BLOCK_QUOTE: r.openQuote(); break;
    case MD_BLOCK_UL:
        r.text("<ul");
        r.listTagPos.push_back(r.out.size());
        r.listPatched.push_back(false);
        r.text(">\n");
        break;
    case MD_BLOCK_OL: {
        const auto *d = static_cast<MD_BLOCK_OL_DETAIL *>(detail);
        r.text("<ol");
        if (d->start != 1)
            r.text((" start=\"" + std::to_string(d->start) + "\"").c_str());
        r.text(">\n");
        // OLs never get patched, but keep the stacks aligned with nesting.
        r.listTagPos.push_back(std::string::npos);
        r.listPatched.push_back(true);
        break;
    }
    case MD_BLOCK_LI: {
        const auto *d = static_cast<MD_BLOCK_LI_DETAIL *>(detail);
        r.text("<li>");
        if (d->is_task) {
            if (!r.listTagPos.empty() && !r.listPatched.back()
                && r.listTagPos.back() != std::string::npos) {
                r.out.insert(r.listTagPos.back(), " style=\"list-style-type: none;\"");
                r.listPatched.back() = true;
            }
            r.text(d->task_mark == ' ' ? "\xE2\x98\x90\xC2\xA0" : "\xE2\x98\x91\xC2\xA0");
        }
        break;
    }
    case MD_BLOCK_HR: r.text("<hr />\n"); break;
    case MD_BLOCK_H: {
        const auto *d = static_cast<MD_BLOCK_H_DETAIL *>(detail);
        r.headingLevel = int(d->level);
        r.headingText.clear();
        r.text(("<h" + std::to_string(d->level) + ">").c_str());
        r.headingInsertPos = r.out.size();
        break;
    }
    case MD_BLOCK_CODE: r.openCodeBlock(static_cast<MD_BLOCK_CODE_DETAIL *>(detail)); break;
    case MD_BLOCK_HTML: break; // raw HTML passes through via text callbacks
    case MD_BLOCK_P:
        r.text("<p");
        r.paragraphTagPos = r.out.size();
        r.paragraphPatched = false;
        r.text(">");
        break;
    case MD_BLOCK_TABLE:
        r.out += "<table border=\"1\" cellspacing=\"0\" cellpadding=\"6\" class=\"grid\" "
                 "style=\"border-collapse: collapse; border-style: solid; "
                 "margin-top: 4px; margin-bottom: 12px; border-color: ";
        r.out += colorName(r.theme.border);
        r.out += ";\">\n";
        break;
    case MD_BLOCK_THEAD:
    case MD_BLOCK_TBODY: break;
    case MD_BLOCK_TR: r.text("<tr>"); break;
    case MD_BLOCK_TH: {
        const auto *d = static_cast<MD_BLOCK_TD_DETAIL *>(detail);
        r.out += "<th bgcolor=\"";
        r.out += colorName(r.theme.headerBackground);
        r.out += "\"";
        r.out += alignAttr(d->align);
        r.out += ">";
        break;
    }
    case MD_BLOCK_TD: {
        const auto *d = static_cast<MD_BLOCK_TD_DETAIL *>(detail);
        r.out += "<td";
        r.out += alignAttr(d->align);
        r.out += ">";
        break;
    }
    case MD_BLOCK_FOOTNOTE_DEF_SECTION: r.openFootnotes(); break;
    case MD_BLOCK_FOOTNOTE_DEF:
        r.openFootnoteDef(static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL *>(detail));
        break;
    case MD_BLOCK_ADMONITION: // not enabled: yamr renders GitHub alerts itself
    case MD_BLOCK_BLANK:      // not enabled
        break;
    }
    return 0;
}

int leaveBlock(MD_BLOCKTYPE type, void *detail, void *userdata)
{
    auto &r = *static_cast<Renderer *>(userdata);
    switch (type) {
    case MD_BLOCK_DOC: break;
    case MD_BLOCK_QUOTE: r.closeQuote(); break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        r.text(type == MD_BLOCK_UL ? "</ul>\n" : "</ol>\n");
        r.listTagPos.pop_back();
        r.listPatched.pop_back();
        break;
    case MD_BLOCK_LI: r.text("</li>\n"); break;
    case MD_BLOCK_HR: break;
    case MD_BLOCK_H: {
        const auto *d = static_cast<MD_BLOCK_H_DETAIL *>(detail);
        r.finishHeading();
        r.text(("</h" + std::to_string(d->level) + ">\n").c_str());
        break;
    }
    case MD_BLOCK_CODE: r.closeCodeBlock(); break;
    case MD_BLOCK_HTML: break;
    case MD_BLOCK_P:
        r.text("</p>\n");
        r.paragraphTagPos = std::string::npos;
        break;
    case MD_BLOCK_TABLE: r.text("</table>\n"); break;
    case MD_BLOCK_THEAD:
    case MD_BLOCK_TBODY: break;
    case MD_BLOCK_TR: r.text("</tr>\n"); break;
    case MD_BLOCK_TH: r.text("</th>"); break;
    case MD_BLOCK_TD: r.text("</td>"); break;
    case MD_BLOCK_FOOTNOTE_DEF_SECTION: r.closeFootnotes(); break;
    case MD_BLOCK_FOOTNOTE_DEF:
        r.closeFootnoteDef(static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL *>(detail));
        break;
    case MD_BLOCK_ADMONITION:
    case MD_BLOCK_BLANK:
        break;
    }
    return 0;
}

int enterSpan(MD_SPANTYPE type, void *detail, void *userdata)
{
    auto &r = *static_cast<Renderer *>(userdata);
    if (r.imageDepth > 0) {
        // Markup inside alt text is flattened to its text.
        if (type == MD_SPAN_IMG)
            ++r.imageDepth;
        return 0;
    }
    switch (type) {
    case MD_SPAN_EM: r.text("<i>"); break;
    case MD_SPAN_STRONG: r.text("<b>"); break;
    case MD_SPAN_A: {
        const auto *d = static_cast<MD_SPAN_A_DETAIL *>(detail);
        r.text("<a href=\"");
        appendEscaped(r.out, attributeText(d->href));
        r.text("\">");
        ++r.linkDepth;
        break;
    }
    case MD_SPAN_IMG: {
        const auto *d = static_cast<MD_SPAN_IMG_DETAIL *>(detail);
        r.imageDepth = 1;
        r.imageSrc = attributeText(d->src);
        r.imageTitle = attributeText(d->title);
        r.imageAlt.clear();
        break;
    }
    case MD_SPAN_CODE: r.text("<code>"); break;
    case MD_SPAN_DEL: r.text("<s>"); break;
    case MD_SPAN_U: r.text("<u>"); break;
    case MD_SPAN_WIKILINK: {
        // [[Target]] / [[Target#Heading|label]]: resolved when clicked,
        // since the target may live anywhere under the note's folder.
        const auto *d = static_cast<MD_SPAN_WIKILINK_DETAIL *>(detail);
        r.text("<a href=\"wikilink:");
        appendEscaped(r.out, attributeText(d->target));
        r.text("\">");
        ++r.linkDepth;
        break;
    }
    case MD_SPAN_FOOTNOTE_REF:
        r.footnoteRef(static_cast<MD_SPAN_FOOTNOTE_REF_DETAIL *>(detail));
        break;
    default: break;
    }
    return 0;
}

int leaveSpan(MD_SPANTYPE type, void *, void *userdata)
{
    auto &r = *static_cast<Renderer *>(userdata);
    if (r.imageDepth > 0) {
        if (type == MD_SPAN_IMG && --r.imageDepth == 0) {
            if (r.headingLevel > 0)
                r.headingText += r.imageAlt;
            r.emitImage();
        }
        return 0;
    }
    switch (type) {
    case MD_SPAN_EM: r.text("</i>"); break;
    case MD_SPAN_STRONG: r.text("</b>"); break;
    case MD_SPAN_A:
        r.text("</a>");
        --r.linkDepth;
        break;
    case MD_SPAN_CODE: r.text("</code>"); break;
    case MD_SPAN_DEL: r.text("</s>"); break;
    case MD_SPAN_U: r.text("</u>"); break;
    case MD_SPAN_WIKILINK:
        r.text("</a>");
        --r.linkDepth;
        break;
    default: break;
    }
    return 0;
}

int textCallback(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *userdata)
{
    auto &r = *static_cast<Renderer *>(userdata);
    switch (type) {
    case MD_TEXT_NULLCHAR: {
        std::string s;
        appendCodepoint(s, 0xFFFD);
        r.addPlainText(s.data(), s.size());
        break;
    }
    case MD_TEXT_BR:
        if (r.imageDepth > 0)
            r.imageAlt += ' ';
        else
            r.text("<br />");
        break;
    case MD_TEXT_SOFTBR:
        if (r.imageDepth > 0)
            r.imageAlt += ' ';
        else
            r.addPlainText("\n", 1);
        break;
    case MD_TEXT_ENTITY: {
        std::string decoded;
        appendEntity(decoded, text, size);
        r.addPlainText(decoded.data(), decoded.size());
        break;
    }
    case MD_TEXT_HTML:
        if (r.imageDepth == 0)
            r.text(text, size);
        break;
    default: // NORMAL, CODE, LATEXMATH
        r.addPlainText(text, size);
        break;
    }
    return 0;
}

QString pickMonoFamily()
{
    const QStringList families = QFontDatabase::families();
    for (const char *candidate : {"Cascadia Mono", "Consolas", "SF Mono", "Menlo",
                                  "JetBrains Mono", "DejaVu Sans Mono", "Liberation Mono",
                                  "Noto Sans Mono", "Ubuntu Mono"}) {
        if (families.contains(QLatin1String(candidate)))
            return QLatin1String(candidate);
    }
    return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
}

} // namespace

// ---------------------------------------------------------------------------

RenderTheme RenderTheme::light()
{
    RenderTheme t;
    t.dark = false;
    t.text = QColor(0x1f, 0x23, 0x28);
    t.muted = QColor(0x59, 0x63, 0x6e);
    t.link = QColor(0x09, 0x69, 0xda);
    t.codeBackground = QColor(0xf3, 0xf4, 0xf6);
    t.border = QColor(0xd0, 0xd7, 0xde);
    t.headerBackground = QColor(0xf6, 0xf8, 0xfa);
    t.monoFamily = pickMonoFamily();
    return t;
}

RenderTheme RenderTheme::darkTheme()
{
    RenderTheme t;
    t.dark = true;
    t.text = QColor(0xe6, 0xed, 0xf3);
    t.muted = QColor(0x91, 0x98, 0xa1);
    t.link = QColor(0x44, 0x93, 0xf8);
    t.codeBackground = QColor(0x26, 0x2c, 0x36);
    t.border = QColor(0x3d, 0x44, 0x4d);
    t.headerBackground = QColor(0x1c, 0x22, 0x2b);
    t.monoFamily = pickMonoFamily();
    return t;
}

RenderTheme RenderTheme::forPalette()
{
    const QPalette palette = QApplication::palette();
    const QColor base = palette.color(QPalette::Base);
    const QColor text = palette.color(QPalette::Text);
    const bool dark = base.lightness() < 128;
    RenderTheme t = dark ? darkTheme() : light();

    // Tints derived from the actual background, so code blocks and rules
    // sit naturally on whatever gray (or white) the platform style uses.
    const auto mix = [&](qreal amount) {
        return QColor::fromRgbF(base.redF() + (text.redF() - base.redF()) * amount,
                                base.greenF() + (text.greenF() - base.greenF()) * amount,
                                base.blueF() + (text.blueF() - base.blueF()) * amount);
    };
    t.text = text;
    t.muted = mix(0.62);
    t.codeBackground = mix(dark ? 0.07 : 0.045);
    t.headerBackground = mix(dark ? 0.04 : 0.025);
    t.border = mix(dark ? 0.22 : 0.17);
    return t;
}

QString MarkdownRenderer::styleSheet(const RenderTheme &theme)
{
    return QStringLiteral(
               "a { color: %1; text-decoration: none; }"
               "code { font-family: '%2'; background-color: %3; }"
               "pre.code { font-family: '%2'; margin: 0; }"
               "p, li { line-height: 140%; }"
               "td.quotebody { padding-left: 14px; color: %4; }"
               "td.alertbody { padding-left: 14px; }"
               ".remoteimg { color: %4; }"
               "pre.frontmatter { font-family: '%2'; color: %4; margin: 0; }"
               "ol.footnotes { color: %4; }"
               "h1, h2, h3, h4, h5, h6 { margin-top: 18px; }")
        .arg(theme.link.name(), theme.monoFamily, theme.codeBackground.name(),
             theme.muted.name());
}

QString MarkdownRenderer::slugify(const QString &text)
{
    QString slug;
    slug.reserve(text.size());
    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_'))
            slug += c;
        else if (c == QLatin1Char(' '))
            slug += QLatin1Char('-');
    }
    return slug;
}

QByteArray MarkdownRenderer::splitFrontMatter(QByteArray &markdown)
{
    if (!markdown.startsWith("---\n") && !markdown.startsWith("---\r\n"))
        return {};
    int pos = markdown.indexOf('\n') + 1;
    while (pos < markdown.size()) {
        int end = markdown.indexOf('\n', pos);
        if (end < 0)
            end = int(markdown.size());
        const QByteArray line = markdown.mid(pos, end - pos).trimmed();
        if (line == "---" || line == "...") {
            const int bodyStart = markdown.indexOf('\n') + 1;
            QByteArray front = markdown.mid(bodyStart, pos - bodyStart);
            markdown.remove(0, qMin(end + 1, int(markdown.size())));
            return front.trimmed();
        }
        pos = end + 1;
    }
    return {}; // unterminated: treat as ordinary markdown
}

RenderResult MarkdownRenderer::render(const QByteArray &source, const RenderTheme &theme)
{
    QByteArray markdown = source;
    if (markdown.startsWith("\xEF\xBB\xBF"))
        markdown.remove(0, 3);
    const QByteArray frontMatter = splitFrontMatter(markdown);

    Renderer r(theme);
    r.out.reserve(size_t(markdown.size()) * 2);

    if (!frontMatter.isEmpty()) {
        r.out += "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"10\" border=\"0\" bgcolor=\"";
        r.out += colorName(theme.codeBackground);
        r.out += "\"><tr><td><pre class=\"frontmatter\">";
        appendEscaped(r.out, frontMatter.constData(), size_t(frontMatter.size()));
        r.out += "</pre></td></tr></table>\n";
    }

    MD_PARSER parser = {};
    parser.abi_version = 0;
    // md4c's own GitHub admonitions stay off: convertAlert() handles those
    // (and is what the rest of the renderer's quote handling expects).
    parser.flags = (MD_DIALECT_GITHUB | MD_FLAG_WIKILINKS | MD_FLAG_FOOTNOTES)
                 & ~unsigned(MD_FLAG_ADMONITIONS);
    parser.enter_block = enterBlock;
    parser.leave_block = leaveBlock;
    parser.enter_span = enterSpan;
    parser.leave_span = leaveSpan;
    parser.text = textCallback;
    md_parse(markdown.constData(), MD_SIZE(markdown.size()), &parser, &r);

    RenderResult result;
    result.html = QString::fromUtf8(r.out.data(), qsizetype(r.out.size()));
    result.headings = std::move(r.headings);
    return result;
}
