#include "ExternalEditor.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
const QString kCommandKey = QStringLiteral("editor/command");

QString tr(const char *text)
{
    return QCoreApplication::translate("ExternalEditor", text);
}

// Programs that are often installed but not on PATH, by their usual
// command name.
QStringList knownLocations(const QString &program)
{
    QStringList candidates;
#ifdef Q_OS_WIN
    const QString programFiles = qEnvironmentVariable("ProgramFiles");
    const QString programFilesX86 = qEnvironmentVariable("ProgramFiles(x86)");
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    const QString name = program.toLower();
    if (name == QLatin1String("code")) {
        candidates << localAppData + QStringLiteral("/Programs/Microsoft VS Code/bin/code.cmd")
                   << programFiles + QStringLiteral("/Microsoft VS Code/bin/code.cmd");
    } else if (name == QLatin1String("notepad++")) {
        candidates << programFiles + QStringLiteral("/Notepad++/notepad++.exe")
                   << programFilesX86 + QStringLiteral("/Notepad++/notepad++.exe");
    } else if (name == QLatin1String("subl")) {
        candidates << programFiles + QStringLiteral("/Sublime Text/subl.exe")
                   << programFiles + QStringLiteral("/Sublime Text 3/subl.exe");
    }
#elif defined(Q_OS_MACOS)
    const QString name = program.toLower();
    if (name == QLatin1String("code")) {
        candidates << QStringLiteral(
            "/Applications/Visual Studio Code.app/Contents/Resources/app/bin/code");
    } else if (name == QLatin1String("subl")) {
        candidates << QStringLiteral(
            "/Applications/Sublime Text.app/Contents/SharedSupport/bin/subl");
    }
#else
    Q_UNUSED(program);
#endif
    return candidates;
}

QString resolveProgram(const QString &program)
{
    if (QFileInfo(program).isAbsolute())
        return QFileInfo::exists(program) ? program : QString();
    const QString onPath = QStandardPaths::findExecutable(program);
    if (!onPath.isEmpty())
        return onPath;
    for (const QString &candidate : knownLocations(program)) {
        if (QFileInfo::exists(candidate))
            return QDir::toNativeSeparators(candidate);
    }
    return QString();
}
} // namespace

QList<ExternalEditor::Preset> ExternalEditor::presets()
{
    QList<Preset> list = {
        {tr("System default app"), QString()},
        {tr("Visual Studio Code"), QStringLiteral("code -g \"{file}:{line}\"")},
        {tr("Sublime Text"), QStringLiteral("subl \"{file}:{line}\"")},
    };
#if defined(Q_OS_WIN)
    list << Preset{tr("Notepad++"), QStringLiteral("notepad++ -n{line} \"{file}\"")}
         << Preset{tr("Notepad"), QStringLiteral("notepad \"{file}\"")};
#elif defined(Q_OS_MACOS)
    list << Preset{tr("BBEdit"), QStringLiteral("bbedit +{line} \"{file}\"")}
         << Preset{tr("TextEdit"), QStringLiteral("open -e \"{file}\"")};
#else
    list << Preset{tr("Kate"), QStringLiteral("kate --line {line} \"{file}\"")}
         << Preset{tr("gedit"), QStringLiteral("gedit +{line} \"{file}\"")};
#endif
    return list;
}

QString ExternalEditor::command()
{
    return QSettings().value(kCommandKey).toString().trimmed();
}

void ExternalEditor::setCommand(const QString &command)
{
    QSettings().setValue(kCommandKey, command.trimmed());
}

QString ExternalEditor::displayName()
{
    const QString cmd = command();
    for (const Preset &preset : presets()) {
        if (preset.command == cmd)
            return preset.name;
    }
    const QStringList parts = QProcess::splitCommand(cmd);
    return parts.isEmpty() ? tr("System default app")
                           : QFileInfo(parts.first()).completeBaseName();
}

bool ExternalEditor::open(const QString &file, int line, QString *error)
{
    const QString cmd = command();
    if (cmd.isEmpty()) {
        if (QDesktopServices::openUrl(QUrl::fromLocalFile(file)))
            return true;
        *error = tr("No app is set to open this kind of file. "
                    "Choose an editor in Preferences.");
        return false;
    }

    QStringList args = QProcess::splitCommand(cmd);
    if (args.isEmpty()) {
        *error = tr("The editor command in Preferences is empty.");
        return false;
    }
    const QString program = args.takeFirst();
    const QString nativeFile = QDir::toNativeSeparators(file);
    bool hasFile = false;
    for (QString &arg : args) {
        hasFile |= arg.contains(QLatin1String("{file}"));
        arg.replace(QLatin1String("{file}"), nativeFile);
        arg.replace(QLatin1String("{line}"), QString::number(qMax(1, line)));
    }
    if (!hasFile)
        args << nativeFile;

    const QString resolved = resolveProgram(program);
    if (resolved.isEmpty()) {
        *error = tr("Couldn't find the editor \"%1\". Check the editor in Preferences.")
                     .arg(program);
        return false;
    }

    QProcess process;
    process.setProgram(resolved);
    process.setArguments(args);
    process.setWorkingDirectory(QFileInfo(file).absolutePath());
#ifdef Q_OS_WIN
    // Launchers like VS Code's code.cmd are batch files: run them without
    // flashing a console window.
    const QString suffix = QFileInfo(resolved).suffix().toLower();
    if (suffix == QLatin1String("cmd") || suffix == QLatin1String("bat")) {
        process.setCreateProcessArgumentsModifier(
            [](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
    }
#endif
    if (!process.startDetached()) {
        *error = tr("Couldn't start the editor \"%1\".").arg(QDir::toNativeSeparators(resolved));
        return false;
    }
    return true;
}
