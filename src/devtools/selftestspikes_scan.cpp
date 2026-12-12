// Device spike S9: library scan speed (listing + stat) and SHA-256 time.
// Debug builds only (BR_DEVTOOLS), throwaway. Generated files only; nothing of the user's.

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/sha.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "selftestspikes_cases.h"
#include "selftestspikes_common.h"

using namespace spike;

namespace {

const int kSubfolders = 10;
const int kFileBytes = 512;
const int kChunk = 64 * 1024;   // the import copy/hash chunk (core::kImportChunkBytes)

QByteArray enc(const QString &path)
{
    return QFile::encodeName(path);
}

struct ScanResult {
    ScanResult() : us(0), entries(0), bytes(0) {}
    long long us;
    int entries;
    long long bytes;
};

/** Directory listing plus lstat of every entry, one level of subfolders (POSIX calls). */
ScanResult scanPosix(const QString &root)
{
    ScanResult r;
    const long long t0 = monoUs();
    QStringList dirs;
    dirs << root;
    for (int d = 0; d < dirs.size() && d < 64; ++d) {
        DIR *dir = opendir(enc(dirs.at(d)).constData());
        if (!dir) {
            continue;
        }
        while (struct dirent *e = readdir(dir)) {
            const QString name = QFile::decodeName(e->d_name);
            if (name == "." || name == "..") {
                continue;
            }
            struct stat st;
            const QString full = dirs.at(d) + "/" + name;
            if (lstat(enc(full).constData(), &st) != 0) {
                continue;
            }
            ++r.entries;
            r.bytes += st.st_size;
            if (S_ISDIR(st.st_mode) && d == 0) {
                dirs << full;
            }
        }
        closedir(dir);
    }
    r.us = monoUs() - t0;
    return r;
}

/** The same scan through QDir / QFileInfo (size and last-modified), what the app would call. */
ScanResult scanQt(const QString &root)
{
    ScanResult r;
    const long long t0 = monoUs();
    const QFileInfoList top = QDir(root).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (int i = 0; i < top.size(); ++i) {
        ++r.entries;
        r.bytes += top.at(i).size();
        top.at(i).lastModified();
        if (top.at(i).isDir()) {
            const QFileInfoList sub = QDir(top.at(i).absoluteFilePath())
                .entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
            for (int k = 0; k < sub.size(); ++k) {
                ++r.entries;
                r.bytes += sub.at(k).size();
                sub.at(k).lastModified();
            }
        }
    }
    r.us = monoUs() - t0;
    return r;
}

/** Creates `count` small files spread over kSubfolders folders. Returns microseconds, -1 on failure. */
long long generate(const QString &root, int count)
{
    const long long t0 = monoUs();
    const QByteArray data(kFileBytes, 'b');
    for (int s = 0; s < kSubfolders; ++s) {
        const QString sub = root + QString("/s%1").arg(s);
        if (mkdir(enc(sub).constData(), 0755) != 0) {
            return -1;
        }
        for (int i = 0; i < count / kSubfolders; ++i) {
            const int fd = open(enc(sub + QString("/b%1.epub").arg(i)).constData(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd < 0) {
                return -1;
            }
            const ssize_t n = write(fd, data.constData(), data.size());
            close(fd);
            if (n != data.size()) {
                return -1;
            }
        }
    }
    return monoUs() - t0;
}

/** Writes `mb` MiB of pseudo-random bytes in 1 MiB steps. Returns microseconds, -1 on failure. */
long long writeBig(const QString &path, int mb)
{
    const long long t0 = monoUs();
    const int fd = open(enc(path).constData(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return -1;
    }
    QByteArray chunk(1024 * 1024, 0);
    unsigned seed = 12345u + static_cast<unsigned>(mb);
    bool ok = true;
    for (int i = 0; i < mb && ok; ++i) {
        for (int k = 0; k < chunk.size(); ++k) {
            seed = seed * 1103515245u + 12345u;
            chunk[k] = static_cast<char>(seed >> 16);
        }
        ok = write(fd, chunk.constData(), chunk.size()) == chunk.size();
    }
    close(fd);
    return ok ? monoUs() - t0 : -1;
}

/** SHA-256 of a file in 64 KB reads; fills wall and thread CPU time. Returns false on a read error. */
bool hashFile(const QString &path, long long *wallUs, long long *cpuUs, QString *digestPrefix)
{
    const int fd = open(enc(path).constData(), O_RDONLY);
    if (fd < 0) {
        return false;
    }
    SHA256_CTX ctx;
    SHA256_Init(&ctx);
    QByteArray buf(kChunk, 0);
    const long long w0 = monoUs();
    const long long c0 = threadCpuUs();
    bool ok = true;
    for (;;) {
        const ssize_t n = read(fd, buf.data(), buf.size());
        if (n < 0) {
            ok = false;
            break;
        }
        if (n == 0) {
            break;
        }
        SHA256_Update(&ctx, buf.constData(), static_cast<size_t>(n));
    }
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256_Final(digest, &ctx);
    *wallUs = monoUs() - w0;
    *cpuUs = c0 < 0 ? -1 : threadCpuUs() - c0;
    *digestPrefix = QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(digest), 4).toHex());
    close(fd);
    return ok;
}

void logScan(Log *log, const QString &tag, const QString &api, const QString &phase, const ScanResult &r)
{
    log->add(QString("%1 scan[%2] %3 entries=%4 bytes=%5 us=%6").arg(tag, api, phase).arg(r.entries)
        .arg(r.bytes).arg(r.us));
}

void runScans(const Volume &vol, Log *log)
{
    const int counts[] = { 100, 1000 };
    for (int c = 0; c < 2; ++c) {
        const QString root = vol.base + QString("/spike-s9-%1").arg(counts[c]);
        removeTree(root);
        if (mkdir(enc(root).constData(), 0755) != 0) {
            log->add(QString("%1 mkdir for %2 files failed errno=%3").arg(vol.name).arg(counts[c]).arg(errno));
            continue;
        }
        const long long gen = generate(root, counts[c]);
        log->add(QString("%1 generate files=%2 subfolders=%3 bytes_each=%4 us=%5 (-1 = failed)").arg(vol.name)
            .arg(counts[c]).arg(kSubfolders).arg(kFileBytes).arg(gen));
        if (gen >= 0) {
            const QString tag = QString("%1 n=%2").arg(vol.name).arg(counts[c]);
            // The first scan follows the file creation, so the cache is not truly cold: a cold
            // scan needs a reboot or a card re-insert, which a self-test cannot do.
            logScan(log, tag, "posix", "first-after-create", scanPosix(root));
            logScan(log, tag, "qt", "second", scanQt(root));
            logScan(log, tag, "posix", "warm-1", scanPosix(root));
            logScan(log, tag, "posix", "warm-2", scanPosix(root));
            logScan(log, tag, "qt", "warm-1", scanQt(root));
            logScan(log, tag, "qt", "warm-2", scanQt(root));
        }
        log->add(QString("%1 cleanup n=%2 removeTree=%3").arg(vol.name).arg(counts[c]).arg(removeTree(root)));
    }
}

void runHashes(const Volume &vol, Log *log)
{
    struct statvfs sv;
    long long freeBytes = -1;
    if (statvfs(enc(vol.base).constData(), &sv) == 0) {
        freeBytes = static_cast<long long>(sv.f_bavail) * static_cast<long long>(sv.f_frsize);
    }
    if (freeBytes >= 0 && freeBytes < 200LL * 1024 * 1024) {
        log->add(QString("%1 hash skipped: free %2 bytes < 200 MB").arg(vol.name).arg(freeBytes));
        return;
    }
    const QString dir = vol.base + "/spike-s9-hash";
    removeTree(dir);
    if (mkdir(enc(dir).constData(), 0755) != 0) {
        log->add(QString("%1 mkdir for hash failed errno=%2").arg(vol.name).arg(errno));
        return;
    }
    const int sizes[] = { 1, 10, 50 };
    for (int i = 0; i < 3; ++i) {
        const QString path = dir + QString("/big%1.bin").arg(sizes[i]);
        const long long wr = writeBig(path, sizes[i]);
        log->add(QString("%1 write %2 MiB us=%3 (-1 = failed)").arg(vol.name).arg(sizes[i]).arg(wr));
        if (wr < 0) {
            continue;
        }
        for (int pass = 0; pass < 2; ++pass) {
            long long wall = 0;
            long long cpu = 0;
            QString prefix;
            const bool ok = hashFile(path, &wall, &cpu, &prefix);
            const double mbps = wall > 0 ? (sizes[i] * 1000000.0 / wall) : 0.0;
            // Pass 1 follows the write (cached); pass 2 is the same file again. Neither is a cold read.
            log->add(QString("%1 sha256 %2 MiB pass=%3 ok=%4 wall_us=%5 thread_cpu_us=%6 MiB_per_s=%7 digest4=%8")
                .arg(vol.name).arg(sizes[i]).arg(pass + 1).arg(ok).arg(wall).arg(cpu)
                .arg(mbps, 0, 'f', 2).arg(prefix));
        }
    }
    log->add(QString("%1 cleanup hash removeTree=%2").arg(vol.name).arg(removeTree(dir)));
}

class S9Case : public SelfTestCase
{
public:
    explicit S9Case(const QString &shared) : m_shared(shared) {}
    QString id() const { return "spike-s9"; }
    QString englishName() const { return "Spike S9: scan speed and SHA-256 time"; }
    QString title() const { return "Spike S9: scan + SHA-256"; }
    QString hint() const
    {
        return "Generates 100 and 1000 small files and 1, 10, 50 MB files on internal storage and SD, times listing+stat and SHA-256, then deletes them.";
    }
    int timeoutMs() const { return 600000; }

    SelfTestOutcome execute()
    {
        Log log("S9");
        const QList<Volume> volumes = findVolumes(m_shared, &log);
        for (int i = 0; i < volumes.size(); ++i) {
            runScans(volumes.at(i), &log);
            runHashes(volumes.at(i), &log);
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

} // namespace

SelfTestCase *createSpikeS9(const QString &sharedFolder)
{
    return new S9Case(sharedFolder);
}
