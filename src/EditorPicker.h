#pragma once

#include "ExternalEditor.h"

#include <QWidget>

class QComboBox;
class QLineEdit;

// Choosing the editor for Edit (Ctrl+E): a preset, or any command line
// using {file} and {line}. Shared by Preferences and the welcome dialog.
class EditorPicker : public QWidget
{
    Q_OBJECT

public:
    explicit EditorPicker(QWidget *parent = nullptr);

    // The list: a label's buddy must be this, as the picker itself
    // takes no focus (QLabel skips buddies that don't).
    QWidget *buddy() const;

    QString command() const;
    void setCommand(const QString &command);

private:
    void syncPreset();

    QList<ExternalEditor::Preset> m_presets;
    QComboBox *m_preset = nullptr;
    QLineEdit *m_command = nullptr;
};
