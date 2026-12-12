#include "selftestspikes_common.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMutexLocker>

#include <bps/bps.h>
#include <bps/removablemedia.h>
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "debuglog.h"

namespace spike {

namespace {

const int kMaxLines = 400;
const int kMaxSummaryChars = 8000;

QByteArray enc(const QString &path)
{
    return QFile::encodeName(path);
}

/** Recursive delete below an already validated spike folder; symbolic links are unlinked, never followed. */
bool removeBelow(const QString &path, int depth)
{
    if (depth > 8) {
        return false;
    }
    struct stat st;
    if (lstat(enc(path).constData(), &st) != 0) {
        return errno == ENOENT;
    }
    if (!S_ISDIR(st.st_mode)) {
        return unlink(enc(path).constData()) == 0;
    }
    DIR *dir = opendir(enc(path).constData());
    if (!dir) {
        return false;
    }
    QStringList names;
    while (struct dirent *entry = readdir(dir)) {
        const QString name = QFile::decodeName(entry->d_name);
        if (name != "." && name != "..") {
            names << name;
        }
    }
    closedir(dir);
    bool ok = true;
    for (int i = 0; i < names.size(); ++i) {
        ok = removeBelow(path + "/" + names.at(i), depth + 1) && ok;
    }
    return rmdir(enc(path).constData()) == 0 && ok;
}

/** Creates `path` (and parents) and proves it is writable. Logs the failure reason. */
bool prepareFolder(const QString &path, Log *log)
{
    if (!QDir().mkpath(path)) {
        log->add(QString("volume folder %1: mkpath failed").arg(path));
        return false;
    }
    const QString probe = path + "/.probe";
    QFile file(probe);
    if (!file.open(QIODevice::WriteOnly)) {
        log->add(QString("volume folder %1: not writable (%2)").arg(path, file.errorString()));
        return false;
    }
    file.close();
    QFile::remove(probe);
    return true;
}

} // namespace

long long monoUs()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<long long>(ts.tv_sec) * 1000000LL + ts.tv_nsec / 1000;
}

long long wallMs()
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<long long>(ts.tv_sec) * 1000LL + ts.tv_nsec / 1000000;
}

long long threadCpuUs()
{
    struct timespec ts;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) {
        return -1;
    }
    return static_cast<long long>(ts.tv_sec) * 1000000LL + ts.tv_nsec / 1000;
}

QString rcText(int rc)
{
    if (rc >= 0) {
        return QString("rc=%1").arg(rc);
    }
    const int code = errno;
    return QString("rc=%1 errno=%2 (%3)").arg(rc).arg(code).arg(QString::fromLatin1(strerror(code)));
}

Log::Log(const QString &id) : m_id("spike-" + id), m_dropped(0) {}

void Log::add(const QString &line)
{
    DebugLog::write(m_id, line);
    QMutexLocker lock(&m_lock);
    if (m_lines.size() < kMaxLines) {
        m_lines << line;
    } else {
        ++m_dropped;
    }
}

QString Log::summary() const
{
    QMutexLocker lock(&m_lock);
    QString text;
    for (int i = 0; i < m_lines.size(); ++i) {
        if (text.size() + m_lines.at(i).size() > kMaxSummaryChars) {
            text += QString(" | ... %1 more lines in berryreader.log").arg(m_lines.size() - i + m_dropped);
            return text;
        }
        text += (i ? " | " : "") + m_lines.at(i);
    }
    if (m_dropped) {
        text += QString(" | ... %1 more lines in berryreader.log").arg(m_dropped);
    }
    return text;
}

SelfTestOutcome manual(const Log &log)
{
    return SelfTestOutcome(berryreader::core::kStatusManual,
                           "Spike log, review by hand (no verdict): " + log.summary());
}

int readRemovableMedia(QList<MediaInfo> *media, int *err)
{
    media->clear();
    *err = 0;
    bps_initialize();
    removablemedia_info_t *info = 0;
    const int rc = removablemedia_get_info(&info);
    if (rc != BPS_SUCCESS) {
        *err = errno;
    } else {
        for (removablemedia_info_t *cur = info; cur; cur = removablemedia_info_get_next(cur)) {
            MediaInfo m;
            const char *name = removablemedia_info_get_name(cur);
            const char *mount = removablemedia_info_get_mount_path(cur);
            const char *device = removablemedia_info_get_device_path(cur);
            const char *label = removablemedia_info_get_volume_label(cur);
            m.name = QString::fromUtf8(name ? name : "");
            m.mountPath = QString::fromUtf8(mount ? mount : "");
            m.devicePath = QString::fromUtf8(device ? device : "");
            m.labelLength = label ? static_cast<int>(strlen(label)) : 0;
            m.type = removablemedia_info_get_type(cur);
            m.presence = removablemedia_info_get_presence(cur);
            m.mounted = removablemedia_info_is_mounted(cur);
            m.busy = removablemedia_info_is_busy(cur);
            m.online = removablemedia_info_is_online(cur);
            m.removable = removablemedia_info_is_removable(cur);
            m.writeProtected = removablemedia_info_is_write_protected(cur);
            m.formatted = removablemedia_info_is_formatted(cur);
            m.readOnly = removablemedia_info_is_read_only(cur);
            m.format = removablemedia_info_get_format(cur);
            m.capacity = removablemedia_info_get_capacity(cur);
            m.freeSpace = removablemedia_info_get_free_space(cur);
            m.manufacturerId = removablemedia_info_get_manufacturer_id(cur);
            m.speedClass = removablemedia_info_get_speed_class(cur);
            *media << m;
        }
        removablemedia_free_info(&info);
    }
    bps_shutdown();
    return rc;
}

QList<Volume> findVolumes(const QString &sharedFolder, Log *log)
{
    QList<Volume> volumes;
    if (sharedFolder.isEmpty()) {
        log->add("no shared folder: access_shared missing or DebugLog has no folder");
    } else {
        Volume v;
        v.name = "internal";
        v.base = sharedFolder + "/spike";
        v.how = "DebugLog folder = QDir::currentPath() + /shared/documents/BerryReader";
        if (prepareFolder(v.base, log)) {
            volumes << v;
        }
    }
    QStringList sdRoots;
    QStringList how;
    QList<MediaInfo> media;
    int err = 0;
    const int rc = readRemovableMedia(&media, &err);
    log->add(QString("removablemedia_get_info rc=%1 errno=%2 entries=%3").arg(rc).arg(err).arg(media.size()));
    for (int i = 0; i < media.size(); ++i) {
        // type 1 = REMOVABLEMEDIA_TYPE_SD, presence 1 = INSERTED
        if (media.at(i).type == 1 && media.at(i).presence == 1 && !media.at(i).mountPath.isEmpty()) {
            sdRoots << media.at(i).mountPath;
            how << "bps removablemedia_info_get_mount_path";
        }
    }
    const QString known = "/accounts/1000/removable/sdcard";
    if (!sdRoots.contains(known) && QFileInfo(known).isDir()) {
        sdRoots << known;
        how << "fixed path (exists)";
    }
    bool sdFound = false;
    for (int i = 0; i < sdRoots.size() && !sdFound; ++i) {
        Volume v;
        v.name = "sd";
        v.base = sdRoots.at(i) + "/BerryReader-spike";
        v.how = how.at(i);
        if (prepareFolder(v.base, log)) {
            volumes << v;
            sdFound = true;
        }
    }
    if (!sdFound) {
        log->add("no writable SD spike folder (no card, unmounted, or access denied)");
    }
    for (int i = 0; i < volumes.size(); ++i) {
        log->add(QString("volume %1 base=%2 via %3").arg(volumes.at(i).name, volumes.at(i).base, volumes.at(i).how));
    }
    return volumes;
}

bool removeTree(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    if (name != "spike" && name != "BerryReader-spike" && !name.startsWith("spike-")) {
        return false;
    }
    return removeBelow(path, 0);
}

QString statText(const QString &path)
{
    struct stat st;
    if (lstat(enc(path).constData(), &st) != 0) {
        return QString("lstat failed errno=%1 (%2)").arg(errno).arg(QString::fromLatin1(strerror(errno)));
    }
    return QString("size=%1 mtime=%2 mode=0%3").arg(static_cast<long long>(st.st_size))
        .arg(static_cast<long long>(st.st_mtime)).arg(static_cast<unsigned>(st.st_mode), 0, 8);
}

} // namespace spike
