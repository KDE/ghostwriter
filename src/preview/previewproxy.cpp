/*
 * SPDX-FileCopyrightText: 2018-2023 Megan Conkle <megan.conkle@kdemail.net>
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "previewproxy.h"

namespace ghostwriter
{
PreviewProxy::PreviewProxy(QObject *parent)
    : QObject(parent)
    , m_htmlContent("")
    , m_styleSheet("")
    , m_mathEnabled(false)
    , m_scrollSyncEnabled(false)
{
    ;
}

PreviewProxy::~PreviewProxy()
{
    ;
}

void PreviewProxy::setHtmlContent(const QString &html)
{
    m_htmlContent = html;
    emit htmlChanged(m_htmlContent);
}

QString PreviewProxy::htmlContent() const
{
    return m_htmlContent;
}

void PreviewProxy::setStyleSheet(const QString &css)
{
    m_styleSheet = css;
    emit styleSheetChanged(m_styleSheet);
}

QString PreviewProxy::styleSheet() const
{
    return m_styleSheet;
}

void PreviewProxy::setMathEnabled(bool enabled)
{
    if (enabled != m_mathEnabled) {
        m_mathEnabled = enabled;
        emit mathToggled(m_mathEnabled);
    }
}

bool PreviewProxy::mathEnabled() const
{
    return m_mathEnabled;
}

void PreviewProxy::setScrollSyncEnabled(bool enabled)
{
    if (enabled != m_scrollSyncEnabled) {
        m_scrollSyncEnabled = enabled;
        emit scrollSyncToggled(m_scrollSyncEnabled);
    }
}

bool PreviewProxy::scrollSyncEnabled() const
{
    return m_scrollSyncEnabled;
}

void PreviewProxy::reportSyncGeometry(const QVariantList &blocks, double contentHeight)
{
    emit syncGeometryReported(blocks, contentHeight);
}

void PreviewProxy::reportPreviewInput(const QString &kind)
{
    emit previewInputReported(kind);
}

void PreviewProxy::reportPreviewScroll(double centreY)
{
    emit previewScrollReported(centreY);
}

void PreviewProxy::reportHeadingGeometry(const QVariantList &headings, double contentHeight)
{
    emit headingGeometryReported(headings, contentHeight);
}
} // namespace ghostwriter
