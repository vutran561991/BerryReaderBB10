#include "mobilibrary.h"

#include <QtCore/QDebug>
#include <QtCore/QFile>

#include <dlfcn.h>

#include "libmobi_version.h"
#include "mobi.h"

namespace MobiLibrary {

QString buildVersion()
{
    return QString::fromLatin1(BERRYREADER_LIBMOBI_VERSION);
}

QString runtimeVersion()
{
    const char *version = mobi_version();
    return version ? QString::fromLatin1(version) : QString();
}

QString loadedPath()
{
    Dl_info info;
    // dladdr wants a data pointer; a function pointer cannot be cast to void* directly in
    // C++03, so it goes through an integer of pointer size.
    void *address = reinterpret_cast<void *>(reinterpret_cast<quintptr>(&mobi_version));
    if (dladdr(address, &info) == 0 || !info.dli_fname) {
        return QString();
    }
    return QFile::decodeName(info.dli_fname);
}

void logVersion()
{
    const QString path = loadedPath();
    qDebug() << "[mobi] libmobi" << runtimeVersion() << "built against" << buildVersion()
             << "loaded from" << (path.isEmpty() ? QString("(unknown)") : path);
}

} // namespace MobiLibrary
