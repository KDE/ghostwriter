/*
 * SPDX-FileCopyrightText: 2020-2023 Megan Conkle <megan.conkle@kdemail.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CMARK_GFM_EXPORTER_H
#define CMARK_GFM_EXPORTER_H

#include "exporter.h"

namespace ghostwriter
{
/**
 * Exports Markdown text to HTML via the built-in cmark-gfm processor.
 */
class CmarkGfmExporter : public Exporter
{
public:
    /**
     * Constructor.
     */
    explicit CmarkGfmExporter();

    /**
     * Destructor.
     */
    ~CmarkGfmExporter() override;

    /**
     * Exports the given Markdown text to HTML, setting the html parameter
     * to have the HTML output.
     */
    using Exporter::exportToHtml;
    void exportToHtml(const QString &text, QString &html, bool sourcePositionsEnabled) override;

    /**
     * Exports the given Markdown text to the given export format and
     * output file path.  Sets err to a non-null string error message
     * if the export fails.  Note that the only supported format for
     * this exporter is HTML.
     */
    void exportToFile
    (
        const ExportFormat *format,
        const QString &inputFilePath,
        const QString &text,
        const QString &outputFilePath,
        QString &err
    ) override;
};
}

#endif // CMARK_GFM_EXPORTER_H
