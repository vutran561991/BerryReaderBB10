// Device spikes S1 (file system operations) and S2 (SD mount path, removal).
// Debug builds only (BR_DEVTOOLS), throwaway.

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "selftestspikes_cases.h"
#include "selftestspikes_common.h"

using namespace spike;

namespace {

QByteArray enc(const QString &path)
{
    return QFile::encodeName(path);
}

/** Writes `bytes` of a pattern to a new file; returns the fd (>= 0) or -1. */
int createFile(const QString &path, int bytes)
{
    const int fd = open(enc(path).constData(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return -1;
    }
    QByteArray data(bytes, 'x');
    int done = 0;
    while (done < bytes) {
        const int n = static_cast<int>(write(fd, data.constData() + done, bytes - done));
        if (n <= 0) {
            break;
        }
        done += n;
    }
    return fd;
}

void logStatvfs(Log *log, const QString &tag, const QString &path)
{
    struct statvfs sv;
    if (statvfs(enc(path).constData(), &sv) != 0) {
        log->add(tag + " statvfs " + rcText(-1));
        return;
    }
    log->add(QString("%1 statvfs: frsize=%2 bsize=%3 blocks=%4 bfree=%5 bavail=%6 free_bytes=%7 namemax=%8 flag=0x%9 basetype=%10")
        .arg(tag).arg(static_cast<unsigned long>(sv.f_frsize)).arg(static_cast<unsigned long>(sv.f_bsize))
        .arg(static_cast<unsigned long>(sv.f_blocks)).arg(static_cast<unsigned long>(sv.f_bfree))
        .arg(static_cast<unsigned long>(sv.f_bavail))
        .arg(static_cast<long long>(sv.f_bavail) * static_cast<long long>(sv.f_frsize))
        .arg(static_cast<unsigned long>(sv.f_namemax)).arg(static_cast<unsigned long>(sv.f_flag), 0, 16)
        .arg(QString::fromLatin1(sv.f_basetype)));
}

/** All the operations of S1 on one volume, inside `<base>/spike-s1`. */
void runVolume(const Volume &vol, Log *log)
{
    const QString tag = vol.name;
    const QString dir = vol.base + "/spike-s1";
    const QByteArray d = enc(dir);
    removeTree(dir);
    long long t = monoUs();
    int rc = mkdir(d.constData(), 0755);
    log->add(QString("%1 mkdir %2 us=%3").arg(tag, rcText(rc)).arg(monoUs() - t));
    if (rc != 0) {
        return;
    }

    // write + fsync + close of a 64 KB file
    const QString file = dir + "/a.bin";
    t = monoUs();
    int fd = createFile(file, 64 * 1024);
    log->add(QString("%1 open+write 64KB fd=%2 us=%3").arg(tag).arg(fd).arg(monoUs() - t));
    if (fd >= 0) {
        t = monoUs();
        rc = fsync(fd);
        log->add(QString("%1 fsync(file) %2 us=%3").arg(tag, rcText(rc)).arg(monoUs() - t));
        t = monoUs();
        rc = fdatasync(fd);
        log->add(QString("%1 fdatasync(file) %2 us=%3").arg(tag, rcText(rc)).arg(monoUs() - t));
        close(fd);
    }
    log->add(tag + " lstat(file) " + statText(file));

    // directory rename in the same folder, then fsync of the directory (a file must be inside)
    mkdir(enc(dir + "/d1").constData(), 0755);
    close(createFile(dir + "/d1/inner.bin", 1024));
    t = monoUs();
    rc = rename(enc(dir + "/d1").constData(), enc(dir + "/d2").constData());
    log->add(QString("%1 rename(dir d1->d2, same parent) %2 us=%3").arg(tag, rcText(rc)).arg(monoUs() - t));
    log->add(QString("%1 after dir rename: d1 exists=%2 d2 exists=%3 d2/inner exists=%4").arg(tag)
        .arg(QFileInfo(dir + "/d1").exists()).arg(QFileInfo(dir + "/d2").isDir())
        .arg(QFileInfo(dir + "/d2/inner.bin").exists()));
    fd = open(d.constData(), O_RDONLY);
    log->add(QString("%1 open(dir, O_RDONLY) fd=%2 errno=%3").arg(tag).arg(fd).arg(fd < 0 ? errno : 0));
    if (fd >= 0) {
        t = monoUs();
        rc = fsync(fd);
        log->add(QString("%1 fsync(dir) %2 us=%3").arg(tag, rcText(rc)).arg(monoUs() - t));
        close(fd);
    }

    // rename over an existing name: file over file, then directory over an empty directory
    close(createFile(dir + "/src.txt", 10));
    close(createFile(dir + "/dst.txt", 20));
    t = monoUs();
    rc = rename(enc(dir + "/src.txt").constData(), enc(dir + "/dst.txt").constData());
    log->add(QString("%1 rename(file over existing file) %2 us=%3 src exists=%4 dst size=%5")
        .arg(tag, rcText(rc)).arg(monoUs() - t).arg(QFileInfo(dir + "/src.txt").exists())
        .arg(QFileInfo(dir + "/dst.txt").size()));
    mkdir(enc(dir + "/e1").constData(), 0755);
    mkdir(enc(dir + "/e2").constData(), 0755);
    close(createFile(dir + "/e1/x.bin", 5));
    t = monoUs();
    rc = rename(enc(dir + "/e1").constData(), enc(dir + "/e2").constData());
    log->add(QString("%1 rename(dir over existing empty dir) %2 us=%3 e2/x exists=%4").arg(tag, rcText(rc))
        .arg(monoUs() - t).arg(QFileInfo(dir + "/e2/x.bin").exists()));

    // symbolic link: can one be created, does lstat see it (FAT/exFAT normally cannot hold one)
    struct stat st;
    t = monoUs();
    rc = symlink("a.bin", enc(dir + "/link").constData());
    log->add(QString("%1 symlink() %2 us=%3").arg(tag, rcText(rc)).arg(monoUs() - t));
    if (rc == 0) {
        const int lr = lstat(enc(dir + "/link").constData(), &st);
        log->add(QString("%1 lstat(link) %2 S_ISLNK=%3 mode=0%4").arg(tag, rcText(lr)).arg(S_ISLNK(st.st_mode) ? 1 : 0)
            .arg(static_cast<unsigned>(st.st_mode), 0, 8));
        const int sr = stat(enc(dir + "/link").constData(), &st);
        log->add(QString("%1 stat(link) %2 S_ISLNK=%3 S_ISREG=%4").arg(tag, rcText(sr)).arg(S_ISLNK(st.st_mode) ? 1 : 0)
            .arg(S_ISREG(st.st_mode) ? 1 : 0));
    }
    if (lstat(enc(dir + "/a.bin").constData(), &st) == 0) {
        log->add(QString("%1 lstat(regular) S_ISLNK=%2 S_ISREG=%3").arg(tag).arg(S_ISLNK(st.st_mode) ? 1 : 0)
            .arg(S_ISREG(st.st_mode) ? 1 : 0));
    }

    // mtime granularity: four files created 1.1 s apart, mtime against the clock at creation
    for (int i = 0; i < 4; ++i) {
        const QString f = dir + QString("/t%1.bin").arg(i);
        const time_t before = time(0);
        close(createFile(f, 16));
        struct stat s2;
        if (stat(enc(f).constData(), &s2) == 0) {
            log->add(QString("%1 mtime probe %2: clock=%3 mtime=%4 diff=%5 mtime_parity=%6").arg(tag).arg(i)
                .arg(static_cast<long long>(before)).arg(static_cast<long long>(s2.st_mtime))
                .arg(static_cast<long long>(s2.st_mtime - before)).arg(static_cast<long long>(s2.st_mtime % 2)));
        }
        usleep(1100000);
    }

    logStatvfs(log, tag, dir);

    // delete: unlink of a file, rmdir of an empty directory, rmdir of a non-empty one (must fail)
    t = monoUs();
    rc = unlink(enc(dir + "/a.bin").constData());
    log->add(QString("%1 unlink(file) %2 us=%3").arg(tag, rcText(rc)).arg(monoUs() - t));
    rc = rmdir(enc(dir + "/d2").constData());
    log->add(QString("%1 rmdir(non-empty dir) %2 (a failure is expected)").arg(tag, rcText(rc)));
    unlink(enc(dir + "/d2/inner.bin").constData());
    t = monoUs();
    rc = rmdir(enc(dir + "/d2").constData());
    log->add(QString("%1 rmdir(empty dir) %2 us=%3").arg(tag, rcText(rc)).arg(monoUs() - t));
    log->add(QString("%1 cleanup removeTree=%2").arg(tag).arg(removeTree(dir)));
}

class S1Case : public SelfTestCase
{
public:
    explicit S1Case(const QString &shared) : m_shared(shared) {}
    QString id() const { return "spike-s1"; }
    QString englishName() const { return "Spike S1: shared storage and SD file operations"; }
    QString title() const { return "Spike S1: storage ops"; }
    QString hint() const
    {
        return "Logs write, fsync, mkdir, directory rename, fsync(dir), rename over existing, delete, symlink, free space on internal storage and the SD card.";
    }
    int timeoutMs() const { return 90000; }

    SelfTestOutcome execute()
    {
        Log log("S1");
        log.add(QString("how paths are obtained: currentPath=%1 homePath=%2 HOME=%3 shared/documents isDir=%4")
            .arg(QDir::currentPath(), QDir::homePath(), QString::fromLocal8Bit(getenv("HOME") ? getenv("HOME") : ""))
            .arg(QFileInfo(QDir::currentPath() + "/shared/documents").isDir()));
        const QList<Volume> volumes = findVolumes(m_shared, &log);
        for (int i = 0; i < volumes.size(); ++i) {
            runVolume(volumes.at(i), &log);
            QDir().rmdir(volumes.at(i).base);
        }
        if (volumes.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, "no writable volume: " + log.summary());
        }
        return manual(log);
    }

private:
    QString m_shared;
};

/** One line of state for the S2 poll; compared to the previous one to log only changes. */
QString mediaSignature(const QString &mountPath, const MediaInfo *m)
{
    QString s;
    if (m) {
        s = QString("bps presence=%1 mounted=%2 online=%3 busy=%4 free=%5").arg(m->presence).arg(m->mounted)
            .arg(m->online).arg(m->busy).arg(m->freeSpace);
    } else {
        s = "bps entry=none";
    }
    if (!mountPath.isEmpty()) {
        s += QString(" access(R)=%1 access(W)=%2").arg(access(enc(mountPath).constData(), R_OK))
            .arg(access(enc(mountPath).constData(), W_OK));
        DIR *dir = opendir(enc(mountPath).constData());
        if (!dir) {
            s += QString(" opendir errno=%1").arg(errno);
        } else {
            int count = 0;
            while (readdir(dir) && count < 10000) {
                ++count;
            }
            closedir(dir);
            s += QString(" opendir ok entries=%1").arg(count);
        }
    }
    return s;
}

class S2Case : public SelfTestCase
{
public:
    explicit S2Case(const QString &shared) : m_shared(shared) {}
    QString id() const { return "spike-s2"; }
    QString englishName() const { return "Spike S2: SD mount path, removal, access_shared"; }
    QString title() const { return "Spike S2: SD mount/removal"; }
    QString hint() const
    {
        return "Logs the SD mount path and polls 40 s (1 s steps): pull the card out and push it back during the poll.";
    }
    int timeoutMs() const { return 70000; }

    SelfTestOutcome execute()
    {
        Log log("S2");
        QList<MediaInfo> media;
        int err = 0;
        int rc = readRemovableMedia(&media, &err);
        log.add(QString("removablemedia_get_info rc=%1 errno=%2 entries=%3 (bps_initialize on the worker thread)")
            .arg(rc).arg(err).arg(media.size()));
        QString mount;
        for (int i = 0; i < media.size(); ++i) {
            const MediaInfo &m = media.at(i);
            log.add(QString("media[%1] name=%2 type=%3 presence=%4 mounted=%5 busy=%6 online=%7 removable=%8 writeProtected=%9 formatted=%10 readOnly=%11 format=%12 capacity=%13 free=%14 mfr=%15 speedClass=%16 labelLen=%17 mount=%18 device=%19")
                .arg(i).arg(m.name).arg(m.type).arg(m.presence).arg(m.mounted).arg(m.busy).arg(m.online)
                .arg(m.removable).arg(m.writeProtected).arg(m.formatted).arg(m.readOnly).arg(m.format)
                .arg(m.capacity).arg(m.freeSpace).arg(m.manufacturerId).arg(m.speedClass).arg(m.labelLength)
                .arg(m.mountPath, m.devicePath));
            if (m.type == 1 && mount.isEmpty()) {
                mount = m.mountPath;
            }
        }
        const QString known = "/accounts/1000/removable/sdcard";
        const QString candidates[] = { mount, known, QDir::currentPath() + "/removable/sdcard" };
        for (int i = 0; i < 3; ++i) {
            if (candidates[i].isEmpty()) {
                continue;
            }
            log.add(QString("candidate #%1 exists=%2 %3").arg(i).arg(QFileInfo(candidates[i]).exists())
                .arg(mediaSignature(candidates[i], 0)));
        }
        log.add("access_shared: declared in bar-descriptor.xml (the only storage permission); the opendir/access results above are with it granted");
        if (mount.isEmpty() && QFileInfo(known).isDir()) {
            mount = known;
        }

        // Poll for 40 s; log the first state and every change (bounded: 40 iterations).
        QString last;
        for (int i = 0; i < 40; ++i) {
            readRemovableMedia(&media, &err);
            const MediaInfo *sd = 0;
            for (int k = 0; k < media.size(); ++k) {
                if (media.at(k).type == 1) {
                    sd = &media.at(k);
                    break;
                }
            }
            const QString path = (sd && !sd->mountPath.isEmpty()) ? sd->mountPath : mount;
            const QString now = mediaSignature(path, sd);
            if (now != last) {
                log.add(QString("t=%1s %2").arg(i).arg(now));
                last = now;
            }
            usleep(1000000);
        }
        log.add("poll finished: lines above show every observed change (none = nothing changed)");
        return manual(log);
    }

private:
    QString m_shared;
};

} // namespace

SelfTestCase *createSpikeS1(const QString &sharedFolder)
{
    return new S1Case(sharedFolder);
}

SelfTestCase *createSpikeS2(const QString &sharedFolder)
{
    return new S2Case(sharedFolder);
}
