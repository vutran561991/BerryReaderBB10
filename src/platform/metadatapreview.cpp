#include "metadatapreview.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtGui/QImageReader>

#include <string>

#include "core/metadatapolicy.h"
#include "coverwriter.h"
#include "importjob.h"

using namespace berryreader::core;

namespace {

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

} // namespace

namespace metadatapreview {

QVariantMap candidateMap(const MetadataCandidate &c)
{
    QVariantMap map;
    map.insert("title", fromUtf8(c.fields.title));
    map.insert("author", fromUtf8(c.fields.author));
    map.insert("isbn", fromUtf8(c.fields.isbn));
    map.insert("language", fromUtf8(c.fields.language));
    map.insert("year", fromUtf8(c.year));
    map.insert("hasCover", c.coverId > 0);
    map.insert("fromIsbn", c.fromIsbn);
    map.insert("editionCount", c.editionCount);
    return map;
}

QVariantList proposalList(const FieldProposal *rows)
{
    QVariantList list;
    for (int i = 0; i < kMetadataFieldCount; ++i) {
        QVariantMap row;
        row.insert("field", QString::fromLatin1(metadataFieldName(static_cast<MetadataField>(i))));
        row.insert("current", fromUtf8(rows[i].current));
        row.insert("proposed", fromUtf8(rows[i].proposed));
        row.insert("locked", rows[i].locked);
        row.insert("available", rows[i].available);
        row.insert("differs", rows[i].differs);
        row.insert("suggested", rows[i].suggested);
        list << row;
    }
    return list;
}

bool storeCoverPreview(const StoragePaths &paths, const QString &bookId, const QByteArray &data,
                       QString *imageFile, QString *thumbFile, bool *writeFailed, QString *error)
{
    *writeFailed = false;
    const QString staging = paths.metadataStagingDirectory(bookId);
    const QString file = staging + "/download.img";
    QFile out(file);
    if (staging.isEmpty() || !QDir().mkpath(staging) || !out.open(QIODevice::WriteOnly) ||
        out.write(data) != data.size()) {
        out.close();
        ImportJob::removeTree(staging);
        *writeFailed = true;
        *error = "cannot write the downloaded cover";
        return false;
    }
    out.close();
    const QByteArray format = QImageReader(file).format();
    const QString thumb = staging + "/preview-thumb.jpg";
    if (!isAcceptableCoverFileSize(data.size()) ||
        !isAcceptableCoverFormat(std::string(format.constData(), static_cast<std::size_t>(format.size()))) ||
        !CoverWriter::write(file, staging + "/preview-cover.jpg", thumb, error, format)) {
        if (error->isEmpty()) {
            *error = "not a JPEG, PNG or GIF image of an acceptable size";
        }
        ImportJob::removeTree(staging);
        return false;
    }
    *imageFile = file;
    *thumbFile = thumb;
    return true;
}

} // namespace metadatapreview
