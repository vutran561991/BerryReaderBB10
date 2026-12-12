// Device self-test "durable-commit". Debug builds only (BR_DEVTOOLS).
#include "selftestdurable.h"

#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>

#include <set>
#include <string>
#include <vector>

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include "core/durablecommit.h"
#include "core/queuerecovery.h"
#include "platform/durablefs.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestspikes_common.h"

using namespace berryreader::core;

namespace {

const char *const kOldGen = "g1-00000000000000a1";
const char *const kNewGen = "g1-00000000000000b2";
const int kKillExit = 86;

QByteArray patternBytes(int seed, int size)
{
    QByteArray data(size, 0);
    for (int i = 0; i < size; ++i) {
        data[i] = static_cast<char>((i * 31 + seed * 17) & 0xFF);
    }
    return data;
}

/** Writes a file and fsyncs it (the scenario's own files must be durable before the test starts). */
bool writeSynced(const QString &path, const QByteArray &bytes)
{
    QFile out(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const bool ok = out.write(bytes) == bytes.size() && out.flush() && ::fsync(out.handle()) == 0;
    out.close();
    return ok;
}

QByteArray readAll(const QString &path)
{
    QFile in(path);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
}

/** A generation-shaped folder: the five files and three resources, content depends on `seed`. */
bool makeGeneration(const QString &dir, int seed)
{
    const char *const names[5] = {"manifest.json", "content.idx", "content.bin", "styles.bin",
                                  "toc.json"};
    for (int i = 0; i < 5; ++i) {
        if (!writeSynced(dir + "/" + names[i], patternBytes(seed * 10 + i, 3000 + i * 1000))) {
            return false;
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (!writeSynced(dir + QString("/resources/i%1.png").arg(i),
                         patternBytes(seed * 100 + i, 1500))) {
            return false;
        }
    }
    return true;
}

/** Same file names and bytes below both folders. */
bool sameTree(const QString &a, const QString &b)
{
    QStringList filesA, dirsA, filesB, dirsB;
    if (!StagingCommitOps::listTree(a, &filesA, &dirsA) ||
        !StagingCommitOps::listTree(b, &filesB, &dirsB) || filesA.size() != filesB.size()) {
        return false;
    }
    for (int i = 0; i < filesA.size(); ++i) {
        const QString rel = filesA.at(i).mid(a.size());
        if (readAll(filesA.at(i)) != readAll(b + rel) || readAll(filesA.at(i)).isEmpty()) {
            return false;
        }
    }
    return true;
}

/** One scenario folder: generations, a staging folder and the stand-in "database" pointer. */
struct Scenario {
    explicit Scenario(const QString &r) : root(r) {}
    QString gens() const { return root + "/gens"; }
    QString staging() const { return root + "/staging"; }
    QString pointer() const { return root + "/active.txt"; }
    QString pending() const { return root + "/pending.txt"; }
    QString root;
};

/** The pointer is replaced atomically: write a temp file, fsync it, rename over the pointer. */
bool setActive(const Scenario &s, const QString &gen)
{
    const QString tmp = s.pointer() + ".tmp";
    return writeSynced(tmp, gen.toLatin1()) &&
           ::rename(QFile::encodeName(tmp).constData(),
                    QFile::encodeName(s.pointer()).constData()) == 0;
}

QString activeOf(const Scenario &s)
{
    return QString::fromLatin1(readAll(s.pointer()).constData());
}

bool prepare(const Scenario &s)
{
    ImportJob::removeTree(s.root);
    return QDir().mkpath(s.gens()) && makeGeneration(s.gens() + "/" + kOldGen, 1) &&
           setActive(s, kOldGen) && makeGeneration(s.staging(), 2);
}

/** Wraps the real operations; at the chosen point it "crashes" (stops, or ends the process). */
class FaultOps : public IDurableOps
{
public:
    FaultOps(IDurableOps *inner, CommitPoint point, bool kill)
        : crashed(false), m_inner(inner), m_point(point), m_kill(kill) {}

    bool cancelled() { return m_inner->cancelled(); }
    bool syncFiles() { return m_point == kPointBeforeSync ? crash() : m_inner->syncFiles(); }
    DirSyncResult syncDirectories() { return m_inner->syncDirectories(); }
    bool renameIntoPlace()
    {
        if (m_point == kPointBeforeRename) {
            return crash();
        }
        const bool renamed = m_inner->renameIntoPlace();
        // The "after rename" crash fires here, not in syncParent(): the SD policy assumes no directory
        // sync, so the core never calls syncParent() there and the crash would never happen.
        if (renamed && m_point == kPointAfterRename) {
            return crash();
        }
        return renamed;
    }
    DirSyncResult syncParent() { return m_inner->syncParent(); }
    /** The kill after the whole commit and before the database update. */
    void crashBeforeDb() { crash(); }

    bool crashed;

private:
    bool crash()
    {
        crashed = true;
        if (m_kill) {
            ::_exit(kKillExit);   // like a kill: no cleanup, no flush
        }
        return false;
    }

    IDurableOps *m_inner;
    CommitPoint m_point;
    bool m_kill;
};

/** After a kill: check the state, run the startup reconcile, check the invariant. */
QString reconcileAndCheck(const Scenario &s, CommitPoint point)
{
    const CrashState expected = expectedStateAfterKill(point);
    if (QFileInfo(s.staging()).isDir() != expected.stagingPresent) {
        return "staging folder presence differs from the expectation";
    }
    if (QFileInfo(s.gens() + "/" + kNewGen).isDir() != expected.finalPresent) {
        return "final generation presence differs from the expectation";
    }
    if (activeOf(s) != kOldGen) {
        return "the active pointer moved before the database step";
    }
    // Startup reconcile: an orphan staging folder goes, an unreferenced generation is swept.
    ImportJob::removeTree(s.staging());
    std::vector<std::string> onDisk;
    const QFileInfoList dirs = QDir(s.gens()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (int i = 0; i < dirs.size(); ++i) {
        onDisk.push_back(dirs.at(i).fileName().toStdString());
    }
    const GenerationSweep sweep = planGenerationSweep(kOldGen, onDisk, std::set<std::string>(), false);
    if (sweep.blocked) {
        return "the sweep refused although the active generation is on disk";
    }
    for (std::size_t i = 0; i < sweep.toRemove.size(); ++i) {
        ImportJob::removeTree(s.gens() + "/" + QString::fromStdString(sweep.toRemove[i]));
    }
    const QString ref = s.root + "/ref";
    ImportJob::removeTree(ref);
    if (!makeGeneration(ref, 1) || !sameTree(s.gens() + "/" + kOldGen, ref)) {
        return "the old active generation is incomplete or changed";
    }
    ImportJob::removeTree(ref);
    if (QDir(s.gens()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot).size() != 1) {
        return "an unreferenced generation is left after the sweep";
    }
    return QString();
}

CommitPoint pointFromName(const QString &name, bool *ok)
{
    *ok = true;
    if (name == "before_sync") return kPointBeforeSync;
    if (name == "before_rename") return kPointBeforeRename;
    if (name == "after_rename") return kPointAfterRename;
    if (name == "before_db") return kPointBeforeDb;
    *ok = false;
    return kPointBeforeSync;
}

const char *pointName(CommitPoint point)
{
    switch (point) {
    case kPointBeforeSync: return "before_sync";
    case kPointBeforeRename: return "before_rename";
    case kPointAfterRename: return "after_rename";
    case kPointBeforeDb: return "before_db";
    }
    return "?";
}

/** One commit with a (simulated or real) crash at `point`; returns an error text or empty. */
QString crashRun(const Scenario &s, CommitPoint point, bool kill, bool dirSync, spike::Log *log)
{
    if (!prepare(s)) {
        return "cannot prepare the scenario";
    }
    if (kill && !writeSynced(s.pending(), QByteArray(pointName(point)))) {
        return "cannot write the pending note";
    }
    StagingCommitOps real(s.staging(), s.gens() + "/" + kNewGen, 0, 0);
    FaultOps ops(&real, point, kill);
    const DurableOutcome out = runDurableCommit(&ops, dirSync);
    if (point == kPointBeforeDb) {
        if (out.result != kDurableOk) {
            return QString("the full commit failed before the database step: %1").arg(real.error());
        }
        ops.crashBeforeDb();   // ends the process when `kill`
    } else if (!ops.crashed) {
        return "the injected crash did not trigger";
    }
    log->add(QString("  crash at %1: commit result %2 steps %3").arg(pointName(point))
                 .arg(static_cast<int>(out.result)).arg(out.stepsRun));
    return reconcileAndCheck(s, point);
}

/** A full commit, the activation and the sweep that follows it. */
QString fullRun(const Scenario &s, bool dirSync, const QString &tag, spike::Log *log)
{
    if (!prepare(s)) {
        return "cannot prepare the scenario";
    }
    StagingCommitOps ops(s.staging(), s.gens() + "/" + kNewGen, 0, 0);
    const DurableOutcome out = runDurableCommit(&ops, dirSync);
    log->add(QString("%1 full commit: result %2 steps %3 weaker=%4 %5").arg(tag)
                 .arg(static_cast<int>(out.result)).arg(out.stepsRun)
                 .arg(out.weakerGuarantee ? "yes" : "no").arg(ops.error()));
    if (out.result != kDurableOk) {
        return "the full commit failed: " + ops.error();
    }
    const QString ref = s.root + "/ref";
    ImportJob::removeTree(ref);
    if (QFileInfo(s.staging()).exists() || !makeGeneration(ref, 2) ||
        !sameTree(s.gens() + "/" + kNewGen, ref)) {
        return "the committed generation differs from the staged one";
    }
    ImportJob::removeTree(ref);
    if (!setActive(s, kNewGen)) {
        return "cannot store the active pointer";
    }
    std::vector<std::string> onDisk;
    onDisk.push_back(kOldGen);
    onDisk.push_back(kNewGen);
    const GenerationSweep sweep = planGenerationSweep(kNewGen, onDisk, std::set<std::string>(), false);
    if (sweep.blocked || sweep.toRemove.size() != 1 || sweep.toRemove[0] != kOldGen) {
        return "the sweep after activation is wrong";
    }
    ImportJob::removeTree(s.gens() + "/" + kOldGen);
    return QString();
}

/** Marker file: "<point> <volume>". */
bool readMarker(const QString &sharedFolder, QString *point, QString *volume)
{
    const QString path = sharedFolder + "/durable-kill.txt";
    const QStringList parts = QString::fromLatin1(readAll(path)).trimmed().split(QChar(' '));
    if (!QFileInfo(path).isFile() || parts.isEmpty() || parts.at(0).isEmpty()) {
        return false;
    }
    *point = parts.at(0);
    *volume = parts.size() > 1 ? parts.at(1) : QString("internal");
    QFile::remove(path);   // one kill per marker
    return true;
}

class DurableCommitCase : public SelfTestCase
{
public:
    explicit DurableCommitCase(const QString &sharedFolder) : m_shared(sharedFolder) {}
    QString id() const { return "durable-commit"; }
    QString englishName() const { return "Durable commit: fsync order and kill points"; }
    QString title() const { return "Durable commit"; }
    QString hint() const
    {
        return "Commits a generation-shaped folder on private, shared and SD storage with the real "
               "fsync/rename order, simulates a kill at each commit point and checks the old "
               "generation stays active. A durable-kill.txt marker makes it end the process.";
    }
    int timeoutMs() const { return 120000; }

    SelfTestOutcome execute()
    {
        spike::Log log("durable");
        QList<spike::Volume> volumes;
        spike::Volume priv;
        priv.name = "private";
        priv.base = StoragePaths::defaultRoot() + "/spike-durable-base";
        priv.how = "app private data root";
        QDir().mkpath(priv.base);
        volumes << priv;
        volumes += spike::findVolumes(m_shared, &log);

        QStringList failures;
        QString markPoint, markVolume;
        const bool hasMarker = !m_shared.isEmpty() && readMarker(m_shared, &markPoint, &markVolume);

        // 1. A kill scenario left by an earlier run is verified before anything is rewritten.
        for (int v = 0; v < volumes.size(); ++v) {
            const Scenario kill(volumes.at(v).base + "/spike-durable-kill");
            if (QFileInfo(kill.pending()).isFile()) {
                bool ok = false;
                const CommitPoint point = pointFromName(QString::fromLatin1(readAll(kill.pending())), &ok);
                const QString err = ok ? reconcileAndCheck(kill, point) : QString("bad pending note");
                log.add(QString("pending kill scenario on %1: %2").arg(volumes.at(v).name)
                            .arg(err.isEmpty() ? "state OK after the kill" : err));
                if (!err.isEmpty()) {
                    failures << "pending kill on " + volumes.at(v).name + ": " + err;
                }
                ImportJob::removeTree(kill.root);
            }
        }

        // 2. Normal checks on every volume: policy, forced directory sync, four crash points.
        for (int v = 0; v < volumes.size(); ++v) {
            const spike::Volume &vol = volumes.at(v);
            const Scenario s(vol.base + "/spike-durable");
            const bool policy = assumeDirectorySync(QFile::encodeName(vol.base).constData());
            log.add(QString("volume %1 (%2): directory sync assumed by policy: %3")
                        .arg(vol.name, vol.how, policy ? "yes" : "no"));
            QString err = fullRun(s, policy, vol.name + " policy", &log);
            if (err.isEmpty()) {
                err = fullRun(s, true, vol.name + " forced dir sync", &log);
            }
            const CommitPoint points[4] = {kPointBeforeSync, kPointBeforeRename, kPointAfterRename,
                                           kPointBeforeDb};
            for (int p = 0; p < 4 && err.isEmpty(); ++p) {
                err = crashRun(s, points[p], false, policy, &log);
            }
            log.add(QString("volume %1: %2").arg(vol.name, err.isEmpty() ? "all checks OK" : err));
            if (!err.isEmpty()) {
                failures << vol.name + ": " + err;
            }
            ImportJob::removeTree(s.root);
        }

        // 3. The real kill: this never returns when the point triggers.
        if (hasMarker) {
            bool ok = false;
            const CommitPoint point = pointFromName(markPoint, &ok);
            for (int v = 0; v < volumes.size() && ok; ++v) {
                if (volumes.at(v).name == markVolume) {
                    const Scenario kill(volumes.at(v).base + "/spike-durable-kill");
                    log.add(QString("ending the process at %1 on %2 (exit %3)")
                                .arg(markPoint, markVolume).arg(kKillExit));
                    crashRun(kill, point, true, assumeDirectorySync(
                                 QFile::encodeName(volumes.at(v).base).constData()), &log);
                }
            }
            failures << "kill marker '" + markPoint + " " + markVolume + "' matched no volume or point";
        }

        if (!failures.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, failures.join("; ") + "\n" + log.summary());
        }
        return SelfTestOutcome(berryreader::core::kStatusPass, log.summary());
    }

private:
    QString m_shared;
};

} // namespace

SelfTestCase *createDurableCommitSelfTest(const QString &sharedFolder)
{
    return new DurableCommitCase(sharedFolder);
}

QList<SelfTestCase *> createDurableSelfTests(const QString &sharedFolder)
{
    QList<SelfTestCase *> tests;
    tests << createDurableCommitSelfTest(sharedFolder) << createPauseInPlaceSelfTest();
    return tests;
}
