#include "EditorPicker.h"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

EditorPicker::EditorPicker(QWidget *parent)
    : QWidget(parent), m_presets(ExternalEditor::presets())
{
    m_preset = new QComboBox(this);
    for (const ExternalEditor::Preset &preset : m_presets)
        m_preset->addItem(preset.name, preset.command);
    m_preset->addItem(tr("Custom command"));
    const int customIndex = m_preset->count() - 1;

    m_command = new QLineEdit(this);
    m_command->setPlaceholderText(tr("Opens with the system's default app"));
    m_preset->setAccessibleName(tr("Editor"));
    m_command->setAccessibleName(tr("Editor command"));
    auto *browse = new QPushButton(tr("&Browse..."), this);
    auto *hint = new QLabel(
        tr("{file} is the document, {line} the line you're reading. "
           "Without {file}, the path is added at the end."), this);
    hint->setWordWrap(true);
    hint->setEnabled(false);

    connect(m_command, &QLineEdit::textEdited, this, &EditorPicker::syncPreset);
    // Any change of choice, not just a click: also accessibility tools. syncPreset()
    // blocks signals, so it never comes back here.
    connect(m_preset, &QComboBox::currentIndexChanged, this, [this, customIndex](int index) {
        if (index == customIndex) {
            m_command->setFocus();
            m_command->selectAll();
            return;
        }
        m_command->setText(m_presets[index].command);
    });
    connect(browse, &QPushButton::clicked, this, [this] {
#ifdef Q_OS_WIN
        const QString filter = tr("Programs (*.exe *.cmd *.bat);;All files (*)");
#else
        const QString filter;
#endif
        const QString program =
            QFileDialog::getOpenFileName(this, tr("Choose Editor"), QString(), filter);
        if (program.isEmpty())
            return;
        m_command->setText(QStringLiteral("\"%1\" \"{file}\"")
                               .arg(QDir::toNativeSeparators(program)));
        syncPreset();
    });

    auto *row = new QHBoxLayout;
    row->addWidget(m_command, 1);
    row->addWidget(browse);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_preset);
    layout->addLayout(row);
    layout->addWidget(hint);

    setCommand(ExternalEditor::command());
}

QString EditorPicker::command() const
{
    return m_command->text();
}

void EditorPicker::setCommand(const QString &command)
{
    m_command->setText(command);
    syncPreset();
}

void EditorPicker::syncPreset()
{
    const QString cmd = m_command->text().trimmed();
    int match = m_preset->count() - 1; // custom
    for (int i = 0; i < m_presets.size(); ++i) {
        if (m_presets[i].command == cmd)
            match = i;
    }
    const QSignalBlocker blocker(m_preset);
    m_preset->setCurrentIndex(match);
}

QWidget *EditorPicker::buddy() const
{
    return m_preset;
}
