#ifndef BERRYREADER_PLATFORM_EPUBXML_H
#define BERRYREADER_PLATFORM_EPUBXML_H

#include <QtCore/QString>
#include <string>
#include <vector>

#include "core/epubpackage.h"

/**
 * Reads the XML files of an unpacked EPUB with QXmlStreamReader.
 * Only data is extracted: nothing is fetched, no entity is expanded, and nothing is
 * interpreted as markup for display. The XML is untrusted, so:
 *  - a file over the size limit (core::kMaxPackageXmlBytes, kMaxContainerXmlBytes) is refused;
 *  - a document type that declares entities is refused (Qt 4.8 has no entity expansion
 *    limit, so "billion laughs" style files must never reach the expansion step);
 *  - lists are bounded.
 * Each function returns false with an English `error` for the log when the file cannot be
 * used. They do blocking file work: never call them on the UI thread. The element and
 * attribute names are compared by local name, so any namespace prefix works.
 */
namespace epubxml {

/**
 * Reads META-INF/container.xml and returns the path of the package document (the OPF) as
 * written in `full-path` (relative to the archive root, not yet checked).
 */
bool readContainer(const QString &file, std::string *opfPath, QString *error);

/**
 * Reads the OPF: `dc:title`, `dc:creator`, `dc:language` and `dc:identifier`, the manifest,
 * the spine (`itemref`, `toc`) and the EPUB 2 cover `meta`. A syntax error after the
 * manifest and the spine were read is not fatal (the book is kept, `error` says what
 * happened); an error before that is.
 */
bool readOpf(const QString &file, berryreader::core::OpfPackage *opf, QString *error);

/**
 * Reads the table of contents of an EPUB 3 navigation document: the entries of the
 * `nav` element whose `epub:type` contains "toc", with their nesting depth. Returns false
 * when there is none, so the caller can fall back to the NCX.
 */
bool readNav(const QString &file, std::vector<berryreader::core::NavEntry> *entries,
             QString *error);

/** Reads the table of contents of an EPUB 2 NCX (`navMap`, nested `navPoint`). Same result rules as readNav. */
bool readNcx(const QString &file, std::vector<berryreader::core::NavEntry> *entries,
             QString *error);

} // namespace epubxml

#endif
