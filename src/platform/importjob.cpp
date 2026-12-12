#include "importjob.h"

#include "faultinject.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

bool ImportJob::removeTree(const QString &path)
{
    if (path.isEmpty()) {
        return false;
    }
    // Fault injection (debug builds only): after a simulated crash no cleanup may run, like after a kill.
    if (BR_FAULT_CRASHED()) {
        return true;
    }
    const QFileInfo info(path);
    if (info.isSymLink() || (info.exists() && !info.isDir())) {
        return QFile::remove(path);
    }
    if (!info.exists()) {
        return true;
    }
    const QFileInfoList entries = QDir(path).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    bool ok = true;
    for (int i = 0; i < entries.size(); ++i) {
        ok = removeTree(entries.at(i).absoluteFilePath()) && ok;
    }
    return QDir().rmdir(path) && ok;
}
