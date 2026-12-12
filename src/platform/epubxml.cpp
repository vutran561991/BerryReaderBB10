#include "epubxml.h"

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtCore/QXmlStreamReader>

using namespace berryreader::core;

namespace {

/** Bounds on how many values one list may collect from a hostile file. */
const int kMaxMetadataValues = 100;
const int kMaxManifestItems = 20000;

const char *const kOpsNamespace = "http://www.idpf.org/2007/ops";
const char *const kPackageMediaType = "application/oebps-package+xml";

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString localName(const QXmlStreamReader &reader)
{
    return reader.name().toString().toLower();
}

/** Opens `file` for streaming after the size check; false with `error` on any problem. */
bool openXml(const QString &file, std::size_t maxBytes, QFile *device, QString *error)
{
    const QFileInfo info(file);
    if (!info.isFile()) {
        *error = "file is missing: " + info.fileName();
        return false;
    }
    if (static_cast<qint64>(maxBytes) < info.size()) {
        *error = QString("%1 is larger than %2 bytes").arg(info.fileName()).arg(maxBytes);
        return false;
    }
    device->setFileName(file);
    if (!device->open(QIODevice::ReadOnly)) {
        *error = "cannot open " + info.fileName() + ": " + device->errorString();
        return false;
    }
    return true;
}

/** True when the token just read is a document type that declares entities. */
bool declaresEntities(const QXmlStreamReader &reader)
{
    return reader.isDTD() && !reader.entityDeclarations().isEmpty();
}

QString describeError(const QXmlStreamReader &reader)
{
    return QString("XML error at line %1: %2").arg(reader.lineNumber()).arg(reader.errorString());
}

void pushLimited(std::vector<std::string> *list, const QString &text)
{
    if (static_cast<int>(list->size()) < kMaxMetadataValues) {
        list->push_back(toStd(text));
    }
}

bool containsToken(const QString &list, const char *token)
{
    return list.split(QChar(' '), QString::SkipEmptyParts).contains(QString::fromLatin1(token));
}

} // namespace

namespace epubxml {

bool readContainer(const QString &file, std::string *opfPath, QString *error)
{
    QFile device;
    if (!openXml(file, kMaxContainerXmlBytes, &device, error)) {
        return false;
    }
    QXmlStreamReader reader(&device);
    QString first;
    QString preferred;
    while (!reader.atEnd()) {
        reader.readNext();
        if (declaresEntities(reader)) {
            *error = "container.xml declares entities";
            return false;
        }
        if (reader.isStartElement() && localName(reader) == "rootfile") {
            const QString path = reader.attributes().value("full-path").toString();
            if (path.isEmpty()) {
                continue;
            }
            if (first.isEmpty()) {
                first = path;
            }
            if (preferred.isEmpty() &&
                reader.attributes().value("media-type").toString() == kPackageMediaType) {
                preferred = path;
            }
        }
    }
    if (reader.hasError()) {
        *error = "container.xml: " + describeError(reader);
        return false;
    }
    const QString chosen = preferred.isEmpty() ? first : preferred;
    if (chosen.isEmpty()) {
        *error = "container.xml has no rootfile";
        return false;
    }
    *opfPath = toStd(chosen);
    return true;
}

bool readOpf(const QString &file, OpfPackage *opf, QString *error)
{
    QFile device;
    if (!openXml(file, kMaxPackageXmlBytes, &device, error)) {
        return false;
    }
    QXmlStreamReader reader(&device);
    bool sawPackage = false;
    bool inManifest = false;
    bool inSpine = false;
    int metadataDepth = 0;
    while (!reader.atEnd()) {
        reader.readNext();
        if (declaresEntities(reader)) {
            *error = "the package document declares entities";
            return false;
        }
        if (reader.isEndElement()) {
            const QString name = localName(reader);
            if (name == "manifest") {
                inManifest = false;
            } else if (name == "spine") {
                inSpine = false;
            } else if ((name == "metadata" || name == "dc-metadata" || name == "x-metadata") &&
                       metadataDepth > 0) {
                --metadataDepth;
            }
            continue;
        }
        if (!reader.isStartElement()) {
            continue;
        }
        const QString name = localName(reader);
        const QXmlStreamAttributes attributes = reader.attributes();
        if (name == "package") {
            sawPackage = true;
        } else if (name == "metadata" || name == "dc-metadata" || name == "x-metadata") {
            ++metadataDepth;
        } else if (name == "manifest") {
            inManifest = true;
        } else if (name == "spine") {
            inSpine = true;
            opf->spineTocId = toStd(attributes.value("toc").toString());
        } else if (name == "item" && inManifest) {
            if (static_cast<int>(opf->manifest.size()) < kMaxManifestItems) {
                OpfItem item;
                item.id = toStd(attributes.value("id").toString());
                item.href = toStd(attributes.value("href").toString());
                item.mediaType = toStd(attributes.value("media-type").toString());
                item.properties = toStd(attributes.value("properties").toString());
                opf->manifest.push_back(item);
            }
        } else if (name == "itemref" && inSpine) {
            if (opf->spineIdrefs.size() < kMaxSpineItems) {
                opf->spineIdrefs.push_back(toStd(attributes.value("idref").toString()));
            }
        } else if (name == "meta") {
            if (opf->coverMetaId.empty() &&
                attributes.value("name").toString().toLower() == "cover") {
                opf->coverMetaId = toStd(attributes.value("content").toString());
            }
        } else if (metadataDepth > 0 &&
                   (name == "title" || name == "creator" || name == "language" ||
                    name == "identifier")) {
            const QString text = reader.readElementText(QXmlStreamReader::SkipChildElements);
            if (name == "title") {
                pushLimited(&opf->titles, text);
            } else if (name == "creator") {
                pushLimited(&opf->creators, text);
            } else if (name == "language") {
                pushLimited(&opf->languages, text);
            } else {
                pushLimited(&opf->identifiers, text);
            }
        }
    }
    if (!sawPackage) {
        *error = reader.hasError() ? describeError(reader) : QString("no package element");
        return false;
    }
    if (reader.hasError()) {
        // Real books often have a small syntax error (an unescaped '&' in a title). What was
        // read before it is kept only when the reading order is already complete.
        *error = describeError(reader);
        return !opf->manifest.empty() && !opf->spineIdrefs.empty();
    }
    return true;
}

bool readNav(const QString &file, std::vector<NavEntry> *entries, QString *error)
{
    QFile device;
    if (!openXml(file, kMaxPackageXmlBytes, &device, error)) {
        return false;
    }
    QXmlStreamReader reader(&device);
    bool inToc = false;
    bool finished = false;
    int listDepth = 0;
    while (!reader.atEnd() && !finished) {
        reader.readNext();
        if (declaresEntities(reader)) {
            *error = "the navigation document declares entities";
            return false;
        }
        if (reader.isEndElement()) {
            const QString name = localName(reader);
            if (inToc && name == "ol" && listDepth > 0) {
                --listDepth;
            } else if (inToc && name == "nav") {
                finished = true;
            }
            continue;
        }
        if (!reader.isStartElement()) {
            continue;
        }
        const QString name = localName(reader);
        if (!inToc) {
            if (name == "nav") {
                const QXmlStreamAttributes attributes = reader.attributes();
                QString type = attributes.value(QLatin1String(kOpsNamespace), QLatin1String("type")).toString();
                if (type.isEmpty()) {
                    type = attributes.value("type").toString();
                }
                inToc = containsToken(type, "toc");
                listDepth = 0;
            }
        } else if (name == "ol") {
            ++listDepth;
        } else if (name == "a" && entries->size() < kMaxTocEntries) {
            NavEntry entry;
            entry.level = listDepth > 0 ? listDepth - 1 : 0;
            entry.href = toStd(reader.attributes().value("href").toString());
            entry.title = toStd(reader.readElementText(QXmlStreamReader::IncludeChildElements));
            entries->push_back(entry);
        }
    }
    if (reader.hasError()) {
        *error = describeError(reader);
        return !entries->empty();
    }
    if (entries->empty()) {
        *error = "no toc navigation entries";
        return false;
    }
    return true;
}

bool readNcx(const QString &file, std::vector<NavEntry> *entries, QString *error)
{
    QFile device;
    if (!openXml(file, kMaxPackageXmlBytes, &device, error)) {
        return false;
    }
    QXmlStreamReader reader(&device);
    bool inNavMap = false;
    bool inLabel = false;
    std::vector<std::size_t> open;  ///< Indexes of the navPoints that are still open.
    while (!reader.atEnd()) {
        reader.readNext();
        if (declaresEntities(reader)) {
            *error = "the NCX declares entities";
            return false;
        }
        if (reader.isEndElement()) {
            const QString name = localName(reader);
            if (name == "navmap") {
                inNavMap = false;
            } else if (name == "navlabel") {
                inLabel = false;
            } else if (name == "navpoint" && !open.empty()) {
                open.pop_back();
            }
            continue;
        }
        if (!reader.isStartElement()) {
            continue;
        }
        const QString name = localName(reader);
        if (name == "navmap") {
            inNavMap = true;
        } else if (!inNavMap) {
            continue;
        } else if (name == "navpoint") {
            if (entries->size() < kMaxTocEntries) {
                NavEntry entry;
                entry.level = static_cast<int>(open.size());
                entries->push_back(entry);
                open.push_back(entries->size() - 1);
            } else {
                // Keep the nesting balanced without storing the entry.
                open.push_back(kMaxTocEntries);
            }
        } else if (name == "navlabel") {
            inLabel = true;
        } else if (name == "text" && inLabel && !open.empty() && open.back() < entries->size()) {
            NavEntry &entry = (*entries)[open.back()];
            const QString text = reader.readElementText(QXmlStreamReader::SkipChildElements);
            if (entry.title.empty()) {
                entry.title = toStd(text);
            }
        } else if (name == "content" && !open.empty() && open.back() < entries->size()) {
            NavEntry &entry = (*entries)[open.back()];
            if (entry.href.empty()) {
                entry.href = toStd(reader.attributes().value("src").toString());
            }
        }
    }
    if (reader.hasError()) {
        *error = describeError(reader);
        return !entries->empty();
    }
    if (entries->empty()) {
        *error = "no navPoint entries";
        return false;
    }
    return true;
}

} // namespace epubxml
