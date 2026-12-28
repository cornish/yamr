#pragma once

#include <QFileInfo>
#include <QString>
#include <QStringList>

// What counts as a Markdown file, everywhere in yamr (links, wikilinks,
// the Files sidebar).
inline const QStringList &markdownSuffixes()
{
    static const QStringList suffixes = {
        QStringLiteral("md"), QStringLiteral("markdown"), QStringLiteral("mdown"),
        QStringLiteral("mkd"), QStringLiteral("mkdn"), QStringLiteral("mdwn"),
        QStringLiteral("mdx"), QStringLiteral("mdtxt"), QStringLiteral("mdtext"),
    };
    return suffixes;
}

inline bool isMarkdownFile(const QString &path)
{
    return markdownSuffixes().contains(QFileInfo(path).suffix().toLower());
}
