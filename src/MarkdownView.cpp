#include "MarkdownView.h"

#include <QAccessibleWidget>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSvgRenderer>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextFrameFormat>
#include <QTextTable>
#include <QWheelEvent>

namespace {
constexpr int kMinSideMargin = 28;
constexpr int kVerticalMargin = 24;

// Accessibility: Qt presents every QTextEdit, read-only or not, through an
// *editable* text interface, so writing assistants (Grammarly and the
// like) treat the page as a text box and paint their underlines over it.
// This interface presents the view as what it is: a read-only document,
// with full text, selection, and geometry access for screen readers.
class ReaderAccessible : public QAccessibleWidget, public QAccessibleTextInterface
{
public:
    explicit ReaderAccessible(MarkdownView *view)
        : QAccessibleWidget(view, QAccessible::Document), m_view(view) {}

    QAccessible::State state() const override
    {
        QAccessible::State s = QAccessibleWidget::state();
        s.readOnly = true;
        s.multiLine = true;
        s.selectableText = true;
        return s;
    }

    void *interface_cast(QAccessible::InterfaceType type) override
    {
        if (type == QAccessible::TextInterface)
            return static_cast<QAccessibleTextInterface *>(this);
        return QAccessibleWidget::interface_cast(type);
    }

    // selection
    void selection(int index, int *start, int *end) const override
    {
        const QTextCursor c = m_view->textCursor();
        *start = *end = 0;
        if (index == 0 && c.hasSelection()) {
            *start = c.selectionStart();
            *end = c.selectionEnd();
        }
    }
    int selectionCount() const override { return m_view->textCursor().hasSelection() ? 1 : 0; }
    void addSelection(int start, int end) override { setSelection(0, start, end); }
    void removeSelection(int) override
    {
        QTextCursor c = m_view->textCursor();
        c.clearSelection();
        m_view->setTextCursor(c);
    }
    void setSelection(int, int start, int end) override
    {
        QTextCursor c(m_view->document());
        c.setPosition(clamp(start));
        c.setPosition(clamp(end), QTextCursor::KeepAnchor);
        m_view->setTextCursor(c);
    }

    // cursor
    int cursorPosition() const override { return m_view->textCursor().position(); }
    void setCursorPosition(int position) override
    {
        QTextCursor c(m_view->document());
        c.setPosition(clamp(position));
        m_view->setTextCursor(c);
    }

    // text
    QString text(int start, int end) const override
    {
        QTextCursor c(m_view->document());
        c.setPosition(clamp(start));
        c.setPosition(clamp(end), QTextCursor::KeepAnchor);
        QString s = c.selectedText();
        s.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
        s.replace(QChar::LineSeparator, QLatin1Char('\n'));
        return s;
    }
    using QAccessibleWidget::text;
    int characterCount() const override { return m_view->document()->characterCount() - 1; }

    // geometry (screen coordinates)
    QRect characterRect(int offset) const override
    {
        QTextCursor c(m_view->document());
        c.setPosition(clamp(offset));
        QRect r = m_view->cursorRect(c);
        c.movePosition(QTextCursor::NextCharacter);
        const QRect next = m_view->cursorRect(c);
        r.setWidth(next.top() == r.top() && next.x() > r.x()
                       ? next.x() - r.x()
                       : m_view->fontMetrics().averageCharWidth());
        return QRect(m_view->viewport()->mapToGlobal(r.topLeft()), r.size());
    }
    int offsetAtPoint(const QPoint &point) const override
    {
        const QPoint local = m_view->viewport()->mapFromGlobal(point);
        if (!m_view->viewport()->rect().contains(local))
            return -1;
        return m_view->cursorForPosition(local).position();
    }
    void scrollToSubstring(int start, int) override
    {
        QTextCursor c(m_view->document());
        c.setPosition(clamp(start));
        const QRect r = m_view->cursorRect(c);
        if (!m_view->viewport()->rect().contains(r))
            m_view->verticalScrollBar()->setValue(m_view->verticalScrollBar()->value() + r.top()
                                                  - m_view->viewport()->height() / 3);
    }
    QString attributes(int offset, int *start, int *end) const override
    {
        *start = *end = offset;
        return QString();
    }

private:
    int clamp(int offset) const { return qBound(0, offset, characterCount()); }
    MarkdownView *m_view;
};

QAccessibleInterface *readerAccessibleFactory(const QString &, QObject *object)
{
    if (auto *view = qobject_cast<MarkdownView *>(object))
        return new ReaderAccessible(view);
    return nullptr;
}
} // namespace

MarkdownView::MarkdownView(QWidget *parent)
    : QTextBrowser(parent)
{
    static const bool factoryInstalled = [] {
        QAccessible::installFactory(readerAccessibleFactory);
        return true;
    }();
    Q_UNUSED(factoryInstalled);
    setOpenLinks(false);
    setOpenExternalLinks(false);
    setFrameShape(QFrame::NoFrame);
    setTextInteractionFlags(Qt::TextBrowserInteraction);
}

void MarkdownView::setColumnChars(int chars)
{
    m_columnChars = chars;
    m_appliedMargin = -1;
    applyColumn();
}

int MarkdownView::columnWidthPx() const
{
    return fontMetrics().averageCharWidth() * m_columnChars;
}

void MarkdownView::applyColumn()
{
    const int available = viewport()->width();
    const int margin = qMax(kMinSideMargin, (available - columnWidthPx()) / 2);
    QTextFrame *root = document()->rootFrame();
    QTextFrameFormat format = root->frameFormat();
    if (margin == m_appliedMargin && format.leftMargin() == margin
        && format.topMargin() == kVerticalMargin) {
        return;
    }
    m_appliedMargin = margin;
    format.setLeftMargin(margin);
    format.setRightMargin(margin);
    format.setTopMargin(kVerticalMargin);
    format.setBottomMargin(kVerticalMargin * 2);
    root->setFrameFormat(format);
}

QVariant MarkdownView::loadResource(int type, const QUrl &name)
{
    if (type != QTextDocument::ImageResource)
        return QTextBrowser::loadResource(type, name);

    // Resolve against the document's folder. A bare Windows path such as
    // "C:/pics/a.png" parses with a one-letter scheme; treat it as a path.
    QString path;
    if (name.scheme().size() == 1) {
        path = name.toString();
    } else if (name.isLocalFile()) {
        path = name.toLocalFile();
    } else if (name.scheme().isEmpty()) {
        path = document()->baseUrl().resolved(name).toLocalFile();
    } else {
        return {}; // remote: never fetched
    }
    if (path.isEmpty() || !QFileInfo(path).isFile())
        return {};

    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == QLatin1String("svg") || suffix == QLatin1String("svgz")) {
        const QImage svg = renderSvg(path);
        return svg.isNull() ? QVariant() : QVariant(svg);
    }

    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull())
        return {};

    // Fit the column. Render at device resolution so HiDPI stays crisp.
    const qreal dpr = devicePixelRatioF();
    const int maxWidth = int(columnWidthPx() * dpr);
    if (image.width() > maxWidth)
        image = image.scaledToWidth(maxWidth, Qt::SmoothTransformation);
    else if (dpr > 1.0)
        image = image.scaled(image.size() * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    image.setDevicePixelRatio(dpr);
    return image;
}

// SVGs are rendered at their final on-screen size (fitted to the column,
// at device resolution), so they stay sharp rather than being scaled from
// a bitmap.
QImage MarkdownView::renderSvg(const QString &path) const
{
    QSvgRenderer renderer(path);
    if (!renderer.isValid())
        return {};
    QSizeF size = renderer.defaultSize();
    if (size.isEmpty())
        size = renderer.viewBoxF().size();
    if (size.isEmpty())
        return {};
    const qreal column = columnWidthPx();
    if (size.width() > column)
        size *= column / size.width();
    const qreal dpr = devicePixelRatioF();
    QImage image((size * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
    if (image.isNull())
        return {};
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    painter.end();
    image.setDevicePixelRatio(dpr);
    return image;
}

void MarkdownView::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu *menu = createStandardContextMenu(event->pos());
    const QTextCursor at = cursorForPosition(event->pos());
    QList<QAction *> extras;

    // Inside a code block (a <pre> in the one-cell table that frames it).
    if (QTextTable *table = at.currentTable()) {
        const QTextTableCell cell = table->cellAt(at);
        if (cell.isValid()
            && cell.firstCursorPosition().block().blockFormat().nonBreakableLines()) {
            auto *copyCode = new QAction(tr("Copy &Code"), menu);
            connect(copyCode, &QAction::triggered, this, [cell] {
                QTextCursor range = cell.firstCursorPosition();
                range.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
                QString code = range.selectedText();
                code.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
                code.replace(QChar::LineSeparator, QLatin1Char('\n'));
                code.replace(QChar::Nbsp, QLatin1Char(' '));
                QGuiApplication::clipboard()->setText(code);
            });
            extras << copyCode;
        }
    }

    // On a heading: its anchor is the named anchor the renderer put in it.
    const QTextBlock block = at.block();
    if (block.blockFormat().headingLevel() > 0) {
        QString anchor;
        for (auto it = block.begin(); !it.atEnd() && anchor.isEmpty(); ++it) {
            const QStringList names = it.fragment().charFormat().anchorNames();
            if (!names.isEmpty())
                anchor = names.first();
        }
        if (!anchor.isEmpty()) {
            auto *copyLink = new QAction(tr("Copy &Link to Heading"), menu);
            const QString link = m_fileName + QLatin1Char('#') + anchor;
            copyLink->setToolTip(link);
            connect(copyLink, &QAction::triggered, this, [link] {
                QGuiApplication::clipboard()->setText(link);
            });
            extras << copyLink;
        }
    }

    if (!extras.isEmpty()) {
        QAction *first = menu->actions().value(0);
        menu->insertActions(first, extras);
        menu->insertSeparator(first);
    }
    menu->exec(event->globalPos());
    delete menu;
}

void MarkdownView::resizeEvent(QResizeEvent *event)
{
    QTextBrowser::resizeEvent(event);
    applyColumn();
}

void MarkdownView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y();
        if (delta != 0)
            emit zoomRequested(delta > 0 ? 1 : -1);
        event->accept();
        return;
    }
    QTextBrowser::wheelEvent(event);
}

void MarkdownView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::BackButton) {
        emit backRequested();
        return;
    }
    if (event->button() == Qt::ForwardButton) {
        emit forwardRequested();
        return;
    }
    QTextBrowser::mousePressEvent(event);
}

void MarkdownView::changeEvent(QEvent *event)
{
    QTextBrowser::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        m_appliedMargin = -1;
        applyColumn();
    }
}
