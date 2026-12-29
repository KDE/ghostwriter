/*
 * SPDX-FileCopyrightText: 2014-2024 Megan Conkle <megan.conkle@kdemail.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QApplication>
#include <QBrush>
#include <QColor>
#include <QDebug>
#include <QFont>
#include <QHash>
#include <QObject>
#include <QPainter>
#include <QRegularExpression>
#include <QStack>
#include <QStaticText>
#include <QString>
#include <QStyle>
#include <QSyntaxHighlighter>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <Qt>

#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/State>

#include "markdownhighlighter.h"
#include "markdownstates.h"
#include "textblockdata.h"

namespace ghostwriter
{
class MarkdownHighlighterPrivate : public KSyntaxHighlighting::AbstractHighlighter
{
    Q_DISABLE_COPY(MarkdownHighlighterPrivate)
    Q_DECLARE_PUBLIC(MarkdownHighlighter)

public:
    MarkdownHighlighterPrivate(MarkdownHighlighter *highlighter) :
        q_ptr(highlighter),
        inBlockquote(false),
        useUnderlineForEmphasis(false)
    {
        ;
    }

    ~MarkdownHighlighterPrivate()
    {
        ;
    }

    MarkdownHighlighter *const q_ptr;

    ColorScheme colors;
    QTextBlock currentLine;
    QTextCharFormat defaultFormat;
    MarkdownEditor *editor;
    QRegularExpression heading1SetextRegex;
    QRegularExpression heading2SetextRegex;
    bool inBlockquote;
    QRegularExpression referenceDefinitionRegex;
    QRegularExpression inlineHtmlCommentRegex;
    bool useLargeHeadings;
    bool useUnderlineForEmphasis;
    bool italicizeBlockquotes;

    bool isSetextHeadingState(const int state);
    bool lineMatchesNode(const int line, const MarkdownNode *const node) const;
    void applyFormattingForNode(const MarkdownNode *const node);

    void highlightCurrentCodeBlock(const MarkdownNode *const node);
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override;

    QHash<int, KSyntaxHighlighting::State> codeBlockStates;

    // NOTE: cmark-gfm returns column numbers and string lengths that are
    // actually byte number positions and number of bytes rather than UTF-8
    // character positions and character counts.  These methods will do the
    // necessary conversions between the MarkdownNode's position and length
    // and the current text block's character position and length.
    //
    int asciiToUtf8Pos(int pos) const;
    int asciiLenToUtf8Len(int start, // Must be value returned by asciiToUtf8Pos
                          int length) const;
};

MarkdownHighlighter::MarkdownHighlighter
(
    MarkdownEditor *editor,
    const ColorScheme &colors
) : QSyntaxHighlighter(editor),
    d_ptr(new MarkdownHighlighterPrivate(this))
{
    Q_D(MarkdownHighlighter);

    d->colors = colors;
    d->editor = editor;
    d->useLargeHeadings = false;
    d->useUnderlineForEmphasis = false;
    d->italicizeBlockquotes = false;
    d->inBlockquote = false;

    setDocument(editor->document());

    connect(document(), &QTextDocument::contentsChange, this, [this](int position, int, int) {
        auto *doc = static_cast<MarkdownDocument *>(document());
        auto *ast = doc->markdownAST();
        if (!ast) {
            return;
        }
        auto *node = ast->findBlockAtLine(doc->findBlock(position).blockNumber() + 1);

        if (node && node->type() == MarkdownNode::CodeBlock) {
            for (int line = node->startLine(); line <= node->endLine(); line++) {
                rehighlightBlock(doc->findBlockByNumber(line - 1));
            }
        }
    });

    d->referenceDefinitionRegex.setPattern("^\\s*\\[(.+?)[^\\\\]\\]:");
    d->inlineHtmlCommentRegex.setPattern("^\\s*<\\!--.*-->\\s*$");

    connect
    (
        this,
        SIGNAL(highlightBlockAtPosition(int)),
        this,
        SLOT(onHighlightBlockAtPosition(int)),
        Qt::QueuedConnection
    );

    QFont font;
    font.setFamily("Monospace");
    font.setWeight(QFont::Normal);
    font.setItalic(false);
    font.setPointSizeF(12.0);
    font.setStyleStrategy(QFont::PreferAntialias);
    d->defaultFormat.setFont(font);
    d->defaultFormat.setForeground(QBrush(d->colors.foreground));
}

MarkdownHighlighter::~MarkdownHighlighter()
{
    ;
}

// Note:  Never set the QTextBlockFormat for a QTextBlock from within the
// highlighter.  Depending on how the block format is modified, a recursive call
// to the highlighter may be triggered, which will cause the application to
// crash.
//
// Likewise, don't try to set the QTextBlockFormat outside the highlighter
// (i.e., from within the text editor).  While the application will not crash,
// the format change will be added to the undo stack.  Attempting to undo from
// that point on will cause the undo stack to be virtually frozen, since undoing
// the format operation causes the text to be considered changed, thus
// triggering the slot that changes the text formatting to be triggered yet
// again.
//
void MarkdownHighlighter::highlightBlock(const QString &text)
{
    Q_UNUSED(text)

    Q_D(MarkdownHighlighter);

    int line = currentBlock().blockNumber() + 1;
    int oldState = currentBlock().userState();

    MarkdownAST *ast = ((MarkdownDocument *) this->document())->markdownAST();
    MarkdownNode *node = nullptr;

    if (nullptr != ast) {
        node = ast->findBlockAtLine(line);
    }

    if ((nullptr != node) && (MarkdownNode::Invalid != node->type())) {
        d->applyFormattingForNode(node);
    } else {
        // setFormat(0, currentBlock().length(), d->colors.foreground);

        if (currentBlock().text().trimmed().isEmpty()) {
            setCurrentBlockState(MarkdownStateParagraphBreak);
        } else if (d->referenceDefinitionRegex.match(currentBlock().text()).hasMatch()) {
            QTextCharFormat format = d->defaultFormat;
            format.setForeground(d->colors.link);

            setFormat(0, currentBlock().text().indexOf(':'), format);
            setCurrentBlockState(MarkdownStateParagraph);
        } else if (d->inlineHtmlCommentRegex.match(currentBlock().text()).hasMatch()) {
            QTextCharFormat format = d->defaultFormat;
            format.setForeground(d->colors.inlineHtml);
            setFormat(0, currentBlock().text().length(), format);

            if (previousBlockState() != MarkdownStateUnknown) {
                setCurrentBlockState(previousBlockState());
            } else {
                setCurrentBlockState(MarkdownStateParagraph);
            }
        }
    }

    if (d->isSetextHeadingState(oldState) && !d->isSetextHeadingState(currentBlockState())) {
        QTextBlock block = currentBlock();

        while (block.previous().isValid()
                && (d->isSetextHeadingState(block.previous().userState()))) {
            block = block.previous();
        }

        if (currentBlock() != block) {
            emit highlightBlockAtPosition(block.position());
        }
    } else if (currentBlock().previous().isValid()
               && (((MarkdownStatePipeTableDivider == (oldState & MarkdownStateMask))
                    && (MarkdownStatePipeTableDivider != (currentBlockState() & MarkdownStateMask)))
                   || ((MarkdownStatePipeTableDivider != (oldState & MarkdownStateMask))
                       && (MarkdownStatePipeTableDivider == (currentBlockState() & MarkdownStateMask))))) {
        emit highlightBlockAtPosition(currentBlock().previous().position());
    }
}

void MarkdownHighlighter::increaseFontSize()
{
    Q_D(MarkdownHighlighter);

    d->defaultFormat.setFontPointSize(d->defaultFormat.fontPointSize() + 1.0);
    rehighlight();
}

void MarkdownHighlighter::decreaseFontSize()
{
    Q_D(MarkdownHighlighter);

    d->defaultFormat.setFontPointSize(d->defaultFormat.fontPointSize() - 1.0);
    rehighlight();
}

void MarkdownHighlighter::setColorScheme(const ColorScheme &colors)
{
    Q_D(MarkdownHighlighter);

    d->colors = colors;
    d->defaultFormat.setForeground(QBrush(colors.foreground));
    rehighlight();
}

void MarkdownHighlighter::setEnableLargeHeadingSizes(const bool enable)
{
    Q_D(MarkdownHighlighter);

    d->useLargeHeadings = enable;
    rehighlight();
}

void MarkdownHighlighter::setUseUnderlineForEmphasis(const bool enable)
{
    Q_D(MarkdownHighlighter);

    d->useUnderlineForEmphasis = enable;
    rehighlight();
}

void MarkdownHighlighter::setItalicizeBlockquotes(const bool enable)
{
    Q_D(MarkdownHighlighter);

    d->italicizeBlockquotes = enable;
    rehighlight();
}

void MarkdownHighlighter::setFont(const QString &fontFamily, const double fontSize)
{
    Q_D(MarkdownHighlighter);

    QFont font;
    font.setFamily(fontFamily);
    font.setWeight(QFont::Normal);
    font.setItalic(false);
    font.setPointSizeF(fontSize);
    d->defaultFormat.setFont(font);

    rehighlight();
}

void MarkdownHighlighter::onHighlightBlockAtPosition(int position)
{
    QTextBlock block = document()->findBlock(position);
    rehighlightBlock(block);
}

void MarkdownHighlighterPrivate::applyFormattingForNode(const MarkdownNode *const node)
{
    Q_Q(MarkdownHighlighter);

    MarkdownNode::NodeType type = node->type();

    int pos = asciiToUtf8Pos(node->position());
    int length = asciiLenToUtf8Len(pos, node->length());
    int currentLine = q->currentBlock().blockNumber() + 1;
    MarkdownState state = MarkdownStateParagraphBreak;

    QTextCharFormat baseFormat = defaultFormat;

    unsigned int indent = 0;
    QString text = q->currentBlock().text();

    for (int i = 0; i < text.length(); i++) {
        if (text[i].isSpace()) {
            indent++;
        } else {
            break;
        }
    }

    bool inBlockquote = node->isInsideBlockquote();

    if (inBlockquote) {
        baseFormat.setForeground(colors.blockquoteMarkup);
        baseFormat.setFontItalic(italicizeBlockquotes);

        q->setFormat(
            0,
            q->currentBlock().length(),
            baseFormat
        );

        baseFormat.setForeground(colors.blockquoteText);
    }

    // Clear out any markup ranges from the block user data.
    TextBlockData *blockData = (TextBlockData *) q->currentBlock().userData();

    if (nullptr == blockData) {
        blockData = new TextBlockData();
        q->currentBlock().setUserData(blockData);
    } else {
        blockData->clearMarkup();
    }

    // Do a pre-order traversal of the nodes.
    QStack<const MarkdownNode *> nodes;
    QStack<QTextCharFormat> nodeFormats;
    nodes.push(node);
    nodeFormats.push(baseFormat);

    while (!nodes.isEmpty()) {
        const MarkdownNode *current = nodes.pop();
        QTextCharFormat contextFormat;

        contextFormat = nodeFormats.pop();

        MarkdownNode::NodeType parentType = MarkdownNode::Invalid;

        if (nullptr != current->parent()) {
            parentType = current->parent()->type();
        }

        pos = asciiToUtf8Pos(current->position());
        length = asciiLenToUtf8Len(pos, current->length());
        type = current->type();

        if (lineMatchesNode(currentLine, current)) {
            if ((MarkdownNode::FootnoteDefinition == parentType)
                    || (MarkdownNode::FootnoteReference == parentType)) {
                type = parentType;
            }

            QTextCharFormat format = contextFormat;

            switch (type) {
            case MarkdownNode::Heading:
                length = q->currentBlock().length();
                format.setFontWeight(QFont::Bold);
                contextFormat.setFontWeight(QFont::Bold);

                if (useLargeHeadings) {
                    format.setFontPointSize(format.fontPointSize()
                                            + (qreal)(7 - current->headingLevel()));
                    contextFormat.setFontPointSize(format.fontPointSize());
                }

                if (inBlockquote) {
                    format.setForeground(colors.blockquoteMarkup);
                    contextFormat.setForeground(colors.blockquoteText);
                } else {
                    format.setForeground(colors.headingMarkup);
                    contextFormat.setForeground(colors.headingText);
                }

                if (current->isSetextHeading()) {
                    switch (current->headingLevel()) {
                    case 1:
                        state = MarkdownStateSetextHeading1;
                        break;
                    case 2:
                        state = MarkdownStateSetextHeading2;
                        break;
                    default:
                        state = MarkdownStateUnknown;
                    }

                    // Rehighlight all blocks contained within this heading node.
                    if (currentLine != current->startLine()) {
                        QTextBlock block = q->document()->findBlockByNumber(current->startLine() - 1);

                        if (block.isValid()) {
                            emit q->highlightBlockAtPosition(block.position());
                        }
                    }
                } else {
                    switch (current->headingLevel()) {
                    case 1:
                        state = MarkdownStateAtxHeading1;
                        break;
                    case 2:
                        state = MarkdownStateAtxHeading2;
                        break;
                    case 3:
                        state = MarkdownStateAtxHeading3;
                        break;
                    case 4:
                        state = MarkdownStateAtxHeading4;
                        break;
                    case 5:
                        state = MarkdownStateAtxHeading5;
                        break;
                    case 6:
                        state = MarkdownStateAtxHeading6;
                        break;
                    default:
                        state = MarkdownStateUnknown;
                    }
                }

                break;
            case MarkdownNode::Text:
                break;
            case MarkdownNode::Paragraph:
                if (MarkdownStateUnknown == state) {
                    state = MarkdownStateParagraph;
                }

                break;
            case MarkdownNode::BlockQuote:
                format.setForeground(colors.blockquoteMarkup);
                format.setFontItalic(italicizeBlockquotes);
                contextFormat.setForeground(colors.blockquoteText);
                contextFormat.setFontItalic(italicizeBlockquotes);
                inBlockquote = true;
                break;
            case MarkdownNode::CodeBlock:
                if (current->isFencedCodeBlock()
                        && (((q->currentBlock().blockNumber() + 1) == current->startLine())
                            || ((q->currentBlock().blockNumber() + 1) == current->endLine()))) {
                    format.setForeground(colors.codeMarkup);
                    state = MarkdownStateCodeBlock;
                } else if (((q->currentBlock().blockNumber() + 1) == current->endLine())
                        && (current->length() <= 0)) {
                    state = MarkdownStateParagraphBreak;
                } else {
                    format.setForeground(colors.codeText);
                    length = q->currentBlock().length() - pos + 1;
                    state = MarkdownStateCodeBlock;
                }

                break;
            case MarkdownNode::ListItem:
                format.setForeground(colors.listMarkup);
                format.setFontWeight(QFont::Bold);

                if (current->isNumberedListItem()) {
                    state = MarkdownStateNumberedList;
                } else { // Assume bullet list item
                    state = MarkdownStateBulletPointList;
                }

                break;
            case MarkdownNode::TaskListItem:
                state = MarkdownStateTaskList;
                format.setForeground(colors.listMarkup);
                format.setFontWeight(QFont::Bold);
                break;
            case MarkdownNode::Emph:
                format.setForeground(colors.emphasisMarkup);

                if (useUnderlineForEmphasis) {
                    contextFormat.setFontUnderline(true);
                } else {
                    contextFormat.setFontItalic(true);
                    format.setFontItalic(true);
                }

                contextFormat.setForeground(colors.emphasisText);
                blockData->markup.append({pos, pos + length, MarkdownNode::Emph});
                break;
            case MarkdownNode::Strong:
                contextFormat.setForeground(colors.emphasisText);
                contextFormat.setFontWeight(QFont::Bold);
                format.setForeground(colors.emphasisMarkup);
                format.setFontWeight(QFont::Bold);
                blockData->markup.append({pos, pos + length, MarkdownNode::Strong});
                break;
            case MarkdownNode::Code: {
                int backticks = 0;

                for (int i = pos - 1; i >= 0; i--) {
                    if (text[i] == QChar('`')) {
                        backticks++;
                    } else {
                        break;
                    }
                }

                format.setForeground(colors.codeMarkup);
                q->setFormat(
                    pos - backticks,
                    length + (2 * backticks),
                    format
                );
                format.setForeground(colors.codeText);
                break;
            }
            case MarkdownNode::HtmlInline:
                format.setForeground(colors.inlineHtml);
                contextFormat.setForeground(colors.inlineHtml);
                break;
            case MarkdownNode::Link:
                format.setForeground(colors.link);
                contextFormat.setForeground(colors.link);
                break;
            case MarkdownNode::Image:
                format.setForeground(colors.image);
                contextFormat.setForeground(colors.image);
                break;
            case MarkdownNode::ThematicBreak:
                format.setForeground(colors.divider);
                state = MarkdownStateHorizontalRule;
                break;
            case MarkdownNode::FootnoteReference:
                format.setForeground(colors.link);
                contextFormat.setForeground(colors.link);
                break;
            case MarkdownNode::FootnoteDefinition:
                format.setForeground(colors.link);
                contextFormat.setForeground(colors.link);
                state = MarkdownStateParagraph;
                break;
            case MarkdownNode::TableHeading:
                format.setForeground(colors.emphasisMarkup);
                pos = 0;
                length = q->currentBlock().length();
                contextFormat.setFontWeight(QFont::Bold);
                state = MarkdownStatePipeTableHeader;
                break;
            case MarkdownNode::TableRow:
                format.setForeground(colors.emphasisMarkup);
                pos = 0;
                length = q->currentBlock().length();
                state = MarkdownStatePipeTableRow;
                break;
            case MarkdownNode::TableCell:
                format = contextFormat;

                if ((nullptr != current->parent())
                        && (MarkdownNode::TableHeading
                            == current->parent()->type())) {
                    format.setFontWeight(QFont::Bold);
                }
                break;
            case MarkdownNode::Table:
                format.setForeground(colors.emphasisMarkup);
                pos = 0;
                length = q->currentBlock().length();
                state = MarkdownStatePipeTableDivider;
                break;
            case MarkdownNode::Strikethrough:
                format.setForeground(colors.emphasisMarkup);
                contextFormat.setFontStrikeOut(true);
                blockData->markup.append({pos, pos + length, MarkdownNode::Strikethrough});
                break;
            default:
                if (referenceDefinitionRegex.match(q->currentBlock().text()).hasMatch()) {
                    pos = 0;
                    length = q->currentBlock().text().indexOf(':') + 1;
                    format.setForeground(colors.link);
                } else if (inBlockquote) {
                    format.setForeground(colors.blockquoteMarkup);
                }

                break;
            }

            if ((length <= 0) || (length > q->currentBlock().length())) {
                length = q->currentBlock().length();
            }

            q->setFormat(
                pos,
                length,
                format
            );

            if (type == MarkdownNode::CodeBlock && format.foreground() == colors.codeText) {
                highlightCurrentCodeBlock(current);
            }

            if (MarkdownNode::TaskListItem == type) {
                format = contextFormat;
                format.setForeground(colors.link);

                int checkboxStart = text.indexOf('[');
                int checkboxEnd = text.indexOf(']');

                q->setFormat(
                    checkboxStart,
                    checkboxEnd - checkboxStart + 1,
                    format
                );
            }
        }

        MarkdownNode *child = current->lastChild();

        while ((nullptr != child) && (!child->isInvalid())) {
            nodes.push(child);
            nodeFormats.push(contextFormat);
            child = child->previous();
        }
    }

    if (MarkdownStateUnknown != state) {
        state |= indent;

        if (inBlockquote) {
            state |= MarkdownStateBlockquote;
        }

        q->setCurrentBlockState(state);
    }
}

void MarkdownHighlighterPrivate::highlightCurrentCodeBlock(const MarkdownNode *const node)
{
    Q_Q(const MarkdownHighlighter);

    // TODO: Consider make this Q_GLOBAL_STATIC if add highlight for preview later...
    static KSyntaxHighlighting::Repository repository;

    const QString language = node->fenceInfo().trimmed();
    auto definition = repository.definitionForName(language);

    if (!definition.isValid()) {
        return;
    }

    const int blockNumber = q->currentBlock().blockNumber();

    setDefinition(definition);
    auto theme = KSyntaxHighlighting::Repository::LightTheme;
    if (colors.background.lightness() < 96) {
        theme = KSyntaxHighlighting::Repository::DarkTheme;
    }
    setTheme(repository.defaultTheme(theme));

    // The first line of code follows the opening fence, for which there is no
    // state.  Don't look it up, since there may be an outdated state stored for
    // that line from before the document was last edited.
    KSyntaxHighlighting::State previousState;

    if (blockNumber > node->startLine()) {
        previousState = codeBlockStates.value(blockNumber - 1);
    }

    auto state = highlightLine(q->currentBlock().text(), previousState);
    codeBlockStates.insert(blockNumber, state);
}

void MarkdownHighlighterPrivate::applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format)
{
    Q_Q(MarkdownHighlighter);

    const auto theme = this->theme();

    if (format.isDefaultTextStyle(theme)) {
        return;
    }

    QTextCharFormat charFormat = defaultFormat;
    charFormat.setForeground(format.hasTextColor(theme) ? format.textColor(theme) : colors.codeText);
    charFormat.setFontWeight(format.isBold(theme) ? QFont::Bold : QFont::Normal);
    charFormat.setFontItalic(format.isItalic(theme));
    charFormat.setFontUnderline(format.isUnderline(theme));
    charFormat.setFontStrikeOut(format.isStrikeThrough(theme));

    q->setFormat(offset, length, charFormat);
}

int MarkdownHighlighterPrivate::asciiToUtf8Pos(int pos) const
{
    Q_Q(const MarkdownHighlighter);

    QString text = q->currentBlock().text();
    int current = 0;

    if (pos < 0) {
        return 0;
    }

    for (int i = 0; i < text.length(); i++) {
        if (current == pos) {
            return i;
        }

        QByteArray bytes = QString(text.at(i)).toUtf8();
        current += bytes.size();
    }

    return current;
}

int MarkdownHighlighterPrivate::asciiLenToUtf8Len(int start, int length) const
{
    Q_Q(const MarkdownHighlighter);

    QString text = q->currentBlock().text();
    int count = 0;

    if (text.length() <= 0) {
        return 0;
    }

    if ((start < 0) || (start >= text.length())) {
        return 0;
    }

    if (length < 0) {
        return 0;
    }

    for (int i = start; i < text.length(); i++) {
        QByteArray bytes = QString(text.at(i)).toUtf8();
        count += bytes.size();

        if (count >= length) {
            return i - start + 1;
        }
    }

    return text.length() - start + 1;
}

bool MarkdownHighlighterPrivate::lineMatchesNode(const int line, const MarkdownNode *const node) const
{
    return ((node->isBlockType()
                && (line >= node->startLine())
                && ((line <= node->endLine()) || (0 == node->endLine())))
            || (node->isInlineType()
                && ((line == node->startLine())
                    || (line == node->endLine())
                    || (0 == node->endLine()))));
}

bool MarkdownHighlighterPrivate::isSetextHeadingState(const int state)
{
    switch (state & MarkdownStateMask) {
    case MarkdownStateSetextHeading1:
    case MarkdownStateSetextHeading2:
        return true;
    default:
        return false;
    }
}
} // namespace ghostwriter
