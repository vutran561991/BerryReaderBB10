// Device spike S8: can another process change files under documents/BerryReader/BBIF,
// and are file sizes and times stable enough for the validation checks?
// Debug builds only (BR_DEVTOOLS), throwaway.
//
// Run 1 creates `<shared>/BBIF/spike-probe/probe.bin` (4096 bytes) and records its size, mtime and the
// first bytes of its SHA-256 in the app-private data folder. The dev then changes the file from a PC
// and runs S8 again: it logs size, mtime and content before and after.
// A file named `remove.me` in the probe folder (created from the PC) makes the next run delete the probe.

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>

#include <dirent.h>
#include <openssl/sha.h>
#include <sys/stat.h>
#include <unistd.h>

#include "selftestspikes_cases.h"
#include "selftestspikes_common.h"

using namespace spike;

namespace {

struct Facts {
    Facts() : ok(false), size(-1), mtime(-1), ctime(-1) {}
    bool ok;
    long long size, mtime, ctime;
    QString sha4;
};

QByteArray enc(const QString &path)
{
    return QFile::encodeName(path);
}

QString sha4Of(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return "unreadable";
    }
    SHA256_CTX ctx;
    SHA256_Init(&ctx);
    char buf[8192];
    for (int i = 0; i < 1024; ++i) {   // bounded: 8 MiB at most
        const qint64 n = file.read(buf, sizeof(buf));
        if (n <= 0) {
            break;
        }
        SHA256_Update(&ctx, buf, static_cast<size_t>(n));
    }
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256_Final(digest, &ctx);
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(digest), 4).toHex());
}

Facts factsOf(const QString &path)
{
    Facts f;
    struct stat st;
    if (stat(enc(path).constData(), &st) != 0) {
        return f;
    }
    f.ok = true;
    f.size = st.st_size;
    f.mtime = st.st_mtime;
    f.ctime = st.st_ctime;
    f.sha4 = sha4Of(path);
    return f;
}

QString describe(const Facts &f)
{
    if (!f.ok) {
        return "missing";
    }
    return QString("size=%1 mtime=%2 (parity %3) ctime=%4 sha256_first4=%5").arg(f.size).arg(f.mtime).arg(f.mtime % 2)
        .arg(f.ctime).arg(f.sha4);
}

QString baselineFile()
{
    return QDir::currentPath() + "/data/selftest/spike-s8-baseline.txt";
}

int countEntries(const QString &dir)
{
    DIR *d = opendir(enc(dir).constData());
    if (!d) {
        return -1;
    }
    int count = 0;
    while (struct dirent *e = readdir(d)) {
        const QByteArray name(e->d_name);
        if (name != "." && name != ".." && count < 10000) {
            ++count;
        }
    }
    closedir(d);
    return count;
}

class S8Case : public SelfTestCase
{
public:
    explicit S8Case(const QString &shared) : m_shared(shared) {}
    QString id() const { return "spike-s8"; }
    QString englishName() const { return "Spike S8: files changed by another process"; }
    QString title() const { return "Spike S8: external change"; }
    QString hint() const
    {
        return "Run once to create a probe file in documents/BerryReader/BBIF/spike-probe, change it from the PC, run again to log size/time before and after.";
    }
    int timeoutMs() const { return 30000; }

    SelfTestOutcome execute()
    {
        Log log("S8");
        if (m_shared.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, "no shared folder (access_shared?)");
        }
        const QString dir = m_shared + "/BBIF/spike-probe";
        const QString probe = dir + "/probe.bin";
        log.add("API: stat(), opendir/readdir count, SHA-256 (libcrypto); another process changes the file");

        if (QFileInfo(dir + "/remove.me").exists()) {
            const bool removed = removeTree(dir);
            QDir().rmdir(m_shared + "/BBIF");
            QFile::remove(baselineFile());
            log.add(QString("remove.me found: probe folder removed=%1, baseline removed").arg(removed));
            return manual(log);
        }

        QFile baseline(baselineFile());
        const bool haveBaseline = baseline.open(QIODevice::ReadOnly);
        QString before;
        if (haveBaseline) {
            before = QString::fromUtf8(baseline.readAll()).trimmed();
            baseline.close();
        }
        const bool probeExists = QFileInfo(probe).isFile();

        if (!probeExists || !haveBaseline) {
            if (!QDir().mkpath(dir)) {
                return SelfTestOutcome(berryreader::core::kStatusFail, "cannot create " + dir);
            }
            QFile out(probe);
            QByteArray data(4096, 0);
            for (int i = 0; i < data.size(); ++i) {
                data[i] = static_cast<char>(i * 7 + 1);
            }
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(data) != data.size()) {
                return SelfTestOutcome(berryreader::core::kStatusFail, "cannot write the probe file");
            }
            out.close();
            const Facts created = factsOf(probe);
            log.add("RUN 1: probe created: " + describe(created));
            // Stability of what we just wrote: three reads of the file times, 1 s apart, on our own file.
            for (int i = 0; i < 3; ++i) {
                sleep(1);
                log.add(QString("stability re-stat #%1: %2").arg(i + 1).arg(describe(factsOf(probe))));
            }
            QDir().mkpath(QFileInfo(baselineFile()).absolutePath());
            QFile store(baselineFile());
            if (store.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                store.write(describe(created).toUtf8());
                store.close();
            }
            log.add(QString("entries in probe folder=%1").arg(countEntries(dir)));
            log.add("NEXT: change documents/BerryReader/BBIF/spike-probe/probe.bin from the PC (overwrite or append), then run S8 again");
            return manual(log);
        }

        const Facts now = factsOf(probe);
        log.add("RUN N: baseline (from the previous run): " + before);
        log.add("RUN N: now: " + describe(now));
        const QString nowText = describe(now);
        log.add(QString("changed since baseline: %1 (compare size, mtime and sha256_first4 above)").arg(nowText != before ? "yes" : "no"));
        for (int i = 0; i < 3; ++i) {
            sleep(1);
            log.add(QString("stability re-stat #%1: %2").arg(i + 1).arg(describe(factsOf(probe))));
        }
        log.add(QString("entries in probe folder=%1 (a file added from the PC raises this)").arg(countEntries(dir)));
        QFile store(baselineFile());
        if (store.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            store.write(nowText.toUtf8());
            store.close();
        }
        log.add("baseline updated to the current values; to delete the probe, create remove.me in the probe folder from the PC and run S8 again");
        return manual(log);
    }

private:
    QString m_shared;
};

} // namespace

SelfTestCase *createSpikeS8(const QString &sharedFolder)
{
    return new S8Case(sharedFolder);
}
