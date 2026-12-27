#pragma once

#include <QTextBrowser>

// QTextBrowser tuned for reading:
//   - text sits in a centered column of comfortable width (the document's
//     root-frame margins grow with the window, so the background, wheel and
//     selection still cover the full width)
//   - images load only from local files, scaled down to the column
//   - Ctrl+wheel and the mouse back/forward buttons are reported as signals
//     so the tab can apply its own zoom and history
class MarkdownView : public QTextBrowser
{
    Q_OBJECT

public:
    explicit MarkdownView(QWidget *parent = nullptr);

    // Column width in average characters of the current font.
    void setColumnChars(int chars);
    // Re-applies the column margins; call after replacing the content,
    // which resets the document's root frame.
    void applyColumn();

    QVariant loadResource(int type, const QUrl &name) override;

    // File name used by "Copy Link to Heading" (e.g. "README.md").
    void setFileName(const QString &name) { m_fileName = name; }

signals:
    void zoomRequested(int steps);
    void backRequested();
    void forwardRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    int columnWidthPx() const;
    QImage renderSvg(const QString &path) const;

    QString m_fileName;
    int m_columnChars = 88;
    int m_appliedMargin = -1;
};
