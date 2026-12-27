#pragma once

#include <QString>

// Syntax highlighting for fenced code blocks, via KDE's KSyntaxHighlighting
// (300+ languages). The language database loads on first use, so documents
// without tagged code blocks never pay for it.
namespace CodeHighlighter {

// True when yamr was built with KSyntaxHighlighting.
bool available();

// The code as HTML (escaped text and colored <span>s, newlines preserved,
// no wrapping element), or a null QString when the language is unknown or
// highlighting is unavailable — the caller then escapes the code itself.
// `language` is the fence's info word: "cpp", "python", "sh", "C#", ...
QString toHtml(const QString &code, const QString &language, bool dark);

} // namespace CodeHighlighter
