#pragma once

#include <QList>
#include <QString>

// Opening documents in the reader's editor of choice (Edit, Ctrl+E).
//
// The editor is a command line, e.g.  code -g "{file}:{line}"  where
// {file} is the document's path and {line} the line being read. Without
// {file}, the path is appended. An empty command means the system's
// default app for the file type.
namespace ExternalEditor {

struct Preset {
    QString name;
    QString command; // empty: system default
};

// Known editors for this platform, plus "System default" first.
QList<Preset> presets();

// The configured command (Preferences), possibly empty.
QString command();
void setCommand(const QString &command);

// A short name for menus and tooltips: "VS Code", "notepad++", ...
QString displayName();

// Starts the editor on `file` at `line`. On failure returns false and
// describes the problem in `error` for the user.
bool open(const QString &file, int line, QString *error);

} // namespace ExternalEditor
