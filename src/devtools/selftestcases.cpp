#include "selftestcases.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>
#include <sys/statvfs.h>

#include "selftestcase.h"
#include "selftestbbif.h"
#include "selftestdatabase.h"
#include "selftestlibrary.h"
#include "selftestmobi.h"
#include "selftestmobiparse.h"
#include "selftestnativepoc.h"
#include "selftestnativereader.h"
#include "selftestcachelifecycle.h"
#include "selftestscheduler.h"
#include "selfteststress.h"
#include "selftestopenlibrary.h"
#include "selftestbookedit.h"
#include "selftestepub.h"
#include "selftestfonts.h"
#include "selftesttxt.h"
#include "selftestreading.h"
#include "selftestbookmarks.h"
#include "selftestcontrols.h"
#include "selftestzip.h"
#include "selftestspikes.h"
#include "selftestdurable.h"
#include "selftestlibraryscan.h"
#include "selftestqueue.h"
#include "selftestfaultenv.h"

using berryreader::core::kStatusFail;
using berryreader::core::kStatusManual;
using berryreader::core::kStatusNotRun;
using berryreader::core::kStatusPass;
using berryreader::core::kStatusSkipped;


namespace {

/** Free bytes for a non-privileged process on the volume holding `path`, or -1. */
qint64 freeBytes(const QString &path)
{
    struct statvfs info;
    if (statvfs(QFile::encodeName(path).constData(), &info) != 0) {
        return -1;
    }
    return static_cast<qint64>(info.f_bavail) * static_cast<qint64>(info.f_frsize);
}

/** Private, app-owned data folder (the working directory is the app sandbox). */
QString privateFolder()
{
    return QDir::currentPath() + "/data/selftest";
}

/**
 * Writes a 64 KB patterned file, reads it back, compares it, then removes it.
 * @return an empty string on success, otherwise the reason.
 */
QString writeReadCheck(const QString &folder, qint64 *elapsedMs)
{
    QDir dir;
    if (!dir.mkpath(folder)) {
        return QString("cannot create %1").arg(folder);
    }
    const QString path = folder + "/storage-check.bin";
    QByteArray data(64 * 1024, 0);
    for (int i = 0; i < data.size(); ++i) {
        data[i] = static_cast<char>(i * 31 + 7);
    }
    QElapsedTimer timer;
    timer.start();
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return QString("cannot write %1: %2").arg(path, out.errorString());
    }
    const qint64 written = out.write(data);
    out.close();
    if (written != data.size()) {
        QFile::remove(path);
        return QString("short write: %1 of %2 bytes").arg(written).arg(data.size());
    }
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        return QString("cannot read back %1: %2").arg(path, in.errorString());
    }
    const QByteArray back = in.readAll();
    in.close();
    QFile::remove(path);
    *elapsedMs = timer.elapsed();
    if (back != data) {
        return QString("read-back content differs in %1").arg(path);
    }
    return QString();
}

class StorageCase : public SelfTestCase
{
public:
    explicit StorageCase(const QString &sharedFolder) : m_shared(sharedFolder) {}
    QString id() const { return "storage"; }
    QString englishName() const { return "Storage write/read/free space"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Storage"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest", "Writes and reads a 64 KB file in app data and shared documents, and reports free space.");
    }

    SelfTestOutcome execute()
    {
        QStringList notes;
        qint64 ms = 0;
        const QString priv = privateFolder();
        QString error = writeReadCheck(priv, &ms);
        if (!error.isEmpty()) {
            return SelfTestOutcome(kStatusFail, "app data: " + error);
        }
        notes << QString("app data %1: write/read OK in %2 ms, free %3 bytes")
                     .arg(priv).arg(ms).arg(freeBytes(priv));
        if (m_shared.isEmpty()) {
            return SelfTestOutcome(kStatusFail,
                notes.join("; ") + "; shared documents folder not available (access_shared?)");
        }
        error = writeReadCheck(m_shared + "/selftest", &ms);
        if (!error.isEmpty()) {
            return SelfTestOutcome(kStatusFail, notes.join("; ") + "; shared: " + error);
        }
        QDir().rmdir(m_shared + "/selftest");
        notes << QString("shared %1: write/read OK in %2 ms, free %3 bytes")
                     .arg(m_shared).arg(ms).arg(freeBytes(m_shared));
        return SelfTestOutcome(kStatusPass, notes.join("; "));
    }

private:
    QString m_shared;
};

class SqliteCase : public SelfTestCase
{
public:
    QString id() const { return "sqlite"; }
    QString englishName() const { return "SQLite open/transaction/rollback"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "SQLite"); }
    QString hint() const { return QCoreApplication::translate("SelfTest", "Opens a database, commits one row and rolls back another."); }

    SelfTestOutcome execute()
    {
        QDir().mkpath(privateFolder());
        const QString path = privateFolder() + "/selftest.sqlite";
        QFile::remove(path);
        const QString connection = "selftest-sqlite";
        QString error;
        QString version;
        {
            // Queries and the database handle must be gone before removeDatabase().
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            if (!db.isValid()) {
                error = "QSQLITE driver not available, drivers: " + QSqlDatabase::drivers().join(",");
            } else {
                db.setDatabaseName(path);
                if (!db.open()) {
                    error = "open failed: " + db.lastError().text();
                } else {
                    error = runChecks(db, &version);
                    db.close();
                }
            }
        }
        QSqlDatabase::removeDatabase(connection);
        QFile::remove(path);
        if (!error.isEmpty()) {
            return SelfTestOutcome(kStatusFail, error);
        }
        return SelfTestOutcome(kStatusPass,
            "SQLite " + version + ": open, commit (1 row kept) and rollback (row discarded) OK");
    }

private:
    static QString runChecks(QSqlDatabase &db, QString *version)
    {
        QSqlQuery q(db);
        if (!q.exec("SELECT sqlite_version()") || !q.next()) {
            return "version query failed: " + q.lastError().text();
        }
        *version = q.value(0).toString();
        if (!q.exec("CREATE TABLE t (id INTEGER PRIMARY KEY, v TEXT)")) {
            return "create failed: " + q.lastError().text();
        }
        if (!db.transaction()) {
            return "begin failed: " + db.lastError().text();
        }
        q.prepare("INSERT INTO t (v) VALUES (?)");
        q.addBindValue("kept");
        if (!q.exec() || !db.commit()) {
            return "insert/commit failed: " + q.lastError().text() + db.lastError().text();
        }
        if (!db.transaction()) {
            return "second begin failed: " + db.lastError().text();
        }
        q.prepare("INSERT INTO t (v) VALUES (?)");
        q.addBindValue("discarded");
        if (!q.exec() || !db.rollback()) {
            return "insert/rollback failed: " + q.lastError().text() + db.lastError().text();
        }
        if (!q.exec("SELECT v FROM t ORDER BY id")) {
            return "select failed: " + q.lastError().text();
        }
        QStringList rows;
        while (q.next()) {
            rows << q.value(0).toString();
        }
        if (rows != QStringList("kept")) {
            return "after rollback expected [kept], found [" + rows.join(",") + "]";
        }
        return QString();
    }
};

class VietnameseCase : public SelfTestCase
{
public:
    QString id() const { return "vietnamese"; }
    QString englishName() const { return "Vietnamese rendering"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Vietnamese rendering"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest", "Compare the reference text at the bottom of this page, then take a Screenshot.");
    }

    SelfTestOutcome execute()
    {
        return SelfTestOutcome(kStatusManual,
            "Needs a human check of the on-screen text and a screenshot. Reference: " + vietnameseReferenceText());
    }
};

class KeyCase : public SelfTestCase
{
public:
    QString id() const { return "keys"; }
    QString englishName() const { return "Key event capture"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Key and swipe events"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest", "Press Space, press Shift+Space, then swipe on the screen or keyboard.");
    }
    bool needsEvents() const { return true; }

    void startListening() { m_seen.clear(); }

    bool handleEvent(const QString &event, SelfTestOutcome *outcome)
    {
        if (event != "space" && event != "shift-space" && event != "swipe") {
            return false;
        }
        m_seen.insert(event);
        if (m_seen.size() < 3) {
            return false;
        }
        *outcome = SelfTestOutcome(kStatusPass, "Space, Shift+Space and a swipe were all received");
        return true;
    }

    SelfTestOutcome timedOut()
    {
        if (m_seen.isEmpty()) {
            return SelfTestOutcome(kStatusNotRun, "No Space, Shift+Space or swipe event was seen");
        }
        QStringList missing;
        const char *const wanted[] = { "space", "shift-space", "swipe" };
        for (int i = 0; i < 3; ++i) {
            if (!m_seen.contains(wanted[i])) {
                missing << wanted[i];
            }
        }
        return SelfTestOutcome(kStatusNotRun, "Incomplete, still missing: " + missing.join(", "));
    }

private:
    QSet<QString> m_seen;
};

class VolumeCase : public SelfTestCase
{
public:
    QString id() const { return "volume"; }
    QString englishName() const { return "Volume key events"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Volume keys"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest", "Press Volume Up and Volume Down, then check whether the system volume also changed.");
    }
    bool needsEvents() const { return true; }

    void startListening() { m_seen.clear(); }

    bool handleEvent(const QString &event, SelfTestOutcome *outcome)
    {
        if (event != "volume-up" && event != "volume-down") {
            return false;
        }
        m_seen.insert(event);
        if (m_seen.size() < 2) {
            return false;
        }
        *outcome = SelfTestOutcome(kStatusPass,
            "Volume Up and Volume Down short presses were received. Whether the system volume also "
            "changed is not detectable here; check it by hand.");
        return true;
    }

    SelfTestOutcome timedOut()
    {
        if (m_seen.isEmpty()) {
            return SelfTestOutcome(kStatusNotRun, "No volume key event was seen");
        }
        return SelfTestOutcome(kStatusNotRun,
            "Incomplete, seen only: " + QStringList(m_seen.toList()).join(", "));
    }

private:
    QSet<QString> m_seen;
};

} // namespace

QString vietnameseReferenceText()
{
    return QString::fromUtf8("Tiếng Việt: Thư viện của tôi — Đặng Quốc Hưởng, người ở ngoài đồng.");
}

QList<SelfTestCase *> createBuiltInSelfTests(const QString &sharedFolder, PerfProbe *perfProbe)
{
    QList<SelfTestCase *> tests;
    tests << new StorageCase(sharedFolder)
          << new SqliteCase()
          << createDatabaseSelfTest()
          << createZipSelfTest()
          << createEpubSelfTest()
          << createTxtSelfTest()
          << createMobiSelfTest()
          << createMobiParseSelfTest()
          << createReadingSelfTest()
          << createBookmarksSelfTest()
          << createLibrarySelfTest()
          << createBookEditSelfTest()
          << createFontsSelfTest()
          << new VietnameseCase()
          << createFontRenderingSelfTest()
          << createControlsSelfTest()
          << createNativePocSelfTest()
          << createBbifSelfTest()
          << createNativeReaderSelfTest()
          << createCacheLifecycleSelfTest()
          << createSchedulerSelfTest()
          << createStressSelfTest(perfProbe)
          << new KeyCase()
          << new VolumeCase()
          << createOpenLibraryLimitsSelfTest()
          << createOpenLibraryApplySelfTest()
          << createHttpsSelfTest();
    // Device spikes S1 to S9 (throwaway, MANUAL results).
    tests += createSpikeSelfTests(sharedFolder);
    // Durable commit and pause in place (results PASS/FAIL from their own checks).
    tests += createDurableSelfTests(sharedFolder);
    // Library scan in place and untrusted BBIF tamper cases (PASS/FAIL from their own checks).
    tests += createLibrarySelfTests();
    tests << createQueueWorkerSelfTest();
    // Fault injection (crash at each commit step, failing environment).
    tests += createFaultSelfTests(sharedFolder);
    return tests;
}
