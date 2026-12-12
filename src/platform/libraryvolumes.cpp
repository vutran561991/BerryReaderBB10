#include "libraryvolumes.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#include <string>
#include <vector>

using namespace berryreader::core;

namespace {

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

void addUnique(QStringList *list, const QString &value)
{
    if (!value.isEmpty() && !list->contains(value)) {
        list->append(value);
    }
}

/** The path as typed (cleaned) and, when it exists, with its links resolved. */
QStringList candidates(const QString &path)
{
    QStringList out;
    addUnique(&out, QDir::cleanPath(path));
    const QString canonical = QFileInfo(path).canonicalFilePath();
    addUnique(&out, canonical);
    return out;
}

} // namespace

LibraryVolumes::LibraryVolumes()
{
    const QString cwd = QDir::currentPath();
    addUnique(&m_internal, cwd + "/shared");
    addUnique(&m_internal, QFileInfo(cwd + "/shared").canonicalFilePath());
    addUnique(&m_internal, "/accounts/1000/shared");
    addUnique(&m_sd, "/accounts/1000/removable/sdcard");
    addUnique(&m_sd, cwd + "/removable/sdcard");
    addUnique(&m_sd, QFileInfo(cwd + "/removable/sdcard").canonicalFilePath());
}

LibraryVolumes::LibraryVolumes(const QStringList &internalRoots, const QStringList &sdRoots)
    : m_internal(internalRoots)
    , m_sd(sdRoots)
{
}

VolumeKind LibraryVolumes::kindOf(const QString &path) const
{
    const QStringList forms = candidates(path);
    for (int f = 0; f < forms.size(); ++f) {
        const std::string form = toStd(forms.at(f));
        for (int i = 0; i < m_sd.size(); ++i) {
            if (volumeKindForPath(form, std::string(), toStd(m_sd.at(i))) == kVolumeSd) {
                return kVolumeSd;
            }
        }
        for (int i = 0; i < m_internal.size(); ++i) {
            if (volumeKindForPath(form, toStd(m_internal.at(i)), std::string()) == kVolumeInternal) {
                return kVolumeInternal;
            }
        }
    }
    return kVolumeOther;
}

QString LibraryVolumes::kindName(const QString &path) const
{
    return QString::fromLatin1(volumeKindName(kindOf(path)));
}

bool LibraryVolumes::isAllowed(const QString &path) const
{
    return kindOf(path) != kVolumeOther;
}

QString LibraryVolumes::primaryInternalRoot() const
{
    return m_internal.isEmpty() ? QString() : m_internal.first();
}

QString LibraryVolumes::primarySdRoot() const
{
    return m_sd.isEmpty() ? QString() : m_sd.first();
}

AddFolderResult LibraryVolumes::checkFolder(const QStringList &existing, const QString &path) const
{
    std::vector<std::string> stored;
    for (int i = 0; i < existing.size(); ++i) {
        stored.push_back(toStd(existing.at(i)));
    }
    AddFolderResult result = kAddFolderBadVolume;
    // Each alias pair is a complete check; the path passes when one of them accepts it.
    for (int s = 0; s < (m_sd.isEmpty() ? 1 : m_sd.size()); ++s) {
        for (int n = 0; n < (m_internal.isEmpty() ? 1 : m_internal.size()); ++n) {
            result = checkAddFolder(stored, toStd(path),
                                    m_internal.isEmpty() ? std::string() : toStd(m_internal.at(n)),
                                    m_sd.isEmpty() ? std::string() : toStd(m_sd.at(s)));
            if (result == kAddFolderOk) {
                return result;
            }
            if (result != kAddFolderBadVolume) {
                return result;   // a path, limit or overlap fault does not depend on the roots
            }
        }
    }
    return result;
}

AddFileResult LibraryVolumes::checkFile(const QString &path) const
{
    AddFileResult result = kAddFileBadVolume;
    for (int s = 0; s < (m_sd.isEmpty() ? 1 : m_sd.size()); ++s) {
        for (int n = 0; n < (m_internal.isEmpty() ? 1 : m_internal.size()); ++n) {
            result = checkAddFile(toStd(path),
                                  m_internal.isEmpty() ? std::string() : toStd(m_internal.at(n)),
                                  m_sd.isEmpty() ? std::string() : toStd(m_sd.at(s)));
            if (result != kAddFileBadVolume) {
                return result;
            }
        }
    }
    return result;
}
