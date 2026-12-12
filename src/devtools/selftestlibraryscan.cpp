// Device self-test "library-scan". Debug builds only (BR_DEVTOOLS).
#include "selftestlibraryscan.h"

#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <unistd.h>
#include <string>

#include "core/zipfixture.h"
#include "platform/bookrepository.h"
#include "platform/booksourceresolver.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/libraryfolderrepository.h"
#include "platform/libraryscanner.h"
#include "platform/librarysourcemanager.h"
#include "platform/libraryvolumes.h"
#include "platform/storagepaths.h"
#include "selftestbbifaudit.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-scan";

bool writeFile(const QString &path, const std::string &data)
{
    QFile out(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const bool ok = out.write(data.data(), static_cast<qint64>(data.size())) ==
                    static_cast<qint64>(data.size());
    out.close();
    return ok;
}

std::string text(const char *seed)
{
    std::string out;
    for (int i = 0; i < 60; ++i) {
        out += std::string(seed) + " line " + std::string(1, static_cast<char>('a' + i % 26)) +
               ": the quick brown fox jumps over the lazy dog.\n";
    }
    return out;
}

/** Two paths are the same file when their resolved forms are equal (the sandbox may use links). */
bool samePath(const QString &a, const QString &b)
{
    const QString ca = QFileInfo(a).canonicalFilePath();
    return !ca.isEmpty() && ca == QFileInfo(b).canonicalFilePath();
}

int scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    return query.exec(sql) && query.next() ? query.value(0).toInt() : -1;
}

/** Collects the progress batches of one scan. */
class CountingSink : public IScanSink
{
public:
    CountingSink() : batches(0) {}
    void scanBatch(const ScanSummary &) { ++batches; }
    int batches;
};

QString say(const ScanSummary &s)
{
    return QString("listed %1, unchanged %2, hashed %3, new %4, failed %5, duplicate %6, relinked %7, "
                   "updated %8, errors %9, folders %10 (unavailable %11), file sources %12 (missing %13), "
                   "%14 bytes hashed, %15 ms (%16 ms registering)")
        .arg(s.filesListed).arg(s.filesUnchanged).arg(s.filesHashed).arg(s.booksRegistered)
        .arg(s.failedBooks).arg(s.duplicates).arg(s.relinked).arg(s.updated).arg(s.errors)
        .arg(s.foldersScanned).arg(s.foldersUnavailable).arg(s.fileSourcesChecked)
        .arg(s.fileSourcesMissing).arg(s.bytesHashed).arg(s.totalMs).arg(s.registerMs);
}

#define EXPECT(cond, message) \
    do { if (!(cond)) { return QString(message); } } while (0)

/** No byte of a book is copied: no original/, no content/, nothing left in tmp/. */
QString checkNothingCopied(const StoragePaths &paths)
{
    const QFileInfoList books = QDir(paths.libraryDirectory()).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot);
    for (int i = 0; i < books.size(); ++i) {
        const QString id = books.at(i).fileName();
        EXPECT(!QFileInfo(paths.originalDirectory(id)).exists(), "a book was copied into original/");
        EXPECT(!QFileInfo(paths.bookDirectory(id) + "/content").exists(), "content/ was built at registration");
    }
    EXPECT(QDir(paths.tmpDirectory()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty(),
           "tmp/ was not left empty");
    return QString();
}

QString runScenario(const QString &root, QStringList *lines)
{
    const StoragePaths paths(root);
    const QString internalRoot = root + "/device";
    const QString sdRoot = root + "/sdcard";
    const QString libA = internalRoot + "/libA";      // "device storage"
    const QString libB = sdRoot + "/libB";            // "SD card"
    const std::string epub = epub2Fixture();
    const std::string epub3 = epub3Fixture();

    EXPECT(writeFile(libA + "/a1.epub", epub), "cannot write a1.epub");
    EXPECT(writeFile(libA + "/a2.txt", text("alpha")), "cannot write a2.txt");
    EXPECT(writeFile(libA + "/notes.pdf", "not a book"), "cannot write notes.pdf");
    EXPECT(writeFile(libA + "/.hidden.txt", text("hidden")), "cannot write .hidden.txt");
    EXPECT(writeFile(libA + "/Series/s1.epub", epub3), "cannot write s1.epub");
    EXPECT(writeFile(libA + "/Series/Deep/d1.txt", text("deep")), "cannot write d1.txt");
    const bool linked = ::symlink((libA + "/a2.txt").toLocal8Bit().constData(),
                                  (libA + "/link.txt").toLocal8Bit().constData()) == 0;
    EXPECT(writeFile(libB + "/b1.txt", text("bravo")), "cannot write b1.txt");
    EXPECT(writeFile(libB + "/dup.epub", epub), "cannot write dup.epub");
    EXPECT(writeFile(libB + "/drm.epub", drmEpubFixture()), "cannot write drm.epub");
    const qint64 expectedBytes = QFileInfo(libA + "/a1.epub").size() + QFileInfo(libA + "/a2.txt").size() +
                                 QFileInfo(libA + "/Series/s1.epub").size() +
                                 QFileInfo(libB + "/b1.txt").size() + QFileInfo(libB + "/dup.epub").size() +
                                 QFileInfo(libB + "/drm.epub").size();

    // Both the typed and the resolved form of each root: the sandbox may reach them through a link.
    QStringList internalRoots, sdRoots;
    internalRoots << internalRoot << QFileInfo(internalRoot).canonicalFilePath();
    sdRoots << sdRoot << QFileInfo(sdRoot).canonicalFilePath();
    const LibraryVolumes volumes(internalRoots, sdRoots);
    LibrarySourceManager manager(paths, kConnection, volumes);
    const AddFolderOutcome addA = manager.addFolder(libA);
    const AddFolderOutcome addB = manager.addFolder(libB);
    EXPECT(addA.status == kSourceAdded && addB.status == kSourceAdded, "adding the two folders failed");
    EXPECT(manager.addFolder(libA + "/Series").status == kSourceOverlaps, "a subfolder of a library folder was accepted");
    EXPECT(manager.addFolder(libA).status == kSourceOverlaps, "the same folder was accepted twice");
    EXPECT(manager.addFolder(root + "/elsewhere").status == kSourceBadPath, "a missing folder was accepted");
    EXPECT(QDir().mkpath(root + "/elsewhere") && manager.addFolder(root + "/elsewhere").status == kSourceBadVolume,
           "a folder outside both volumes was accepted");
    lines->append(QString("folders added: %1 and %2; overlap, duplicate, missing and outside refused")
                      .arg(addA.path, addB.path));

    // 1. First scan: every book is registered.
    LibraryScanner scanner(paths, kConnection);
    CountingSink sink;
    const ScanSummary first = scanner.scanAll(0, 0, &sink);
    lines->append("first scan: " + say(first));
    EXPECT(first.filesListed == 6, "the scan did not list exactly the six candidate books (one level, no hidden, no link)");
    EXPECT(first.booksRegistered == 4 && first.failedBooks == 1 && first.duplicates == 1 && first.errors == 0,
           "registration counts differ from 4 new, 1 failed, 1 duplicate, 0 errors");
    EXPECT(first.bytesHashed == expectedBytes, "bytes hashed differ from the size of the six files");
    EXPECT(sink.batches >= 1, "no progress batch was reported");
    EXPECT(scalar("SELECT count(*) FROM books") == 5, "the books table does not hold 5 books");
    EXPECT(scalar("SELECT count(*) FROM books WHERE state = 'QUEUED'") == 4, "4 books are not QUEUED");
    EXPECT(scalar("SELECT count(*) FROM books WHERE state = 'FAILED' AND state_error <> ''") == 1,
           "the DRM book is not a FAILED row with a reason");
    EXPECT(scalar("SELECT count(*) FROM processing_jobs") == 4 &&
           scalar("SELECT count(*) FROM books b WHERE b.state = 'QUEUED' AND NOT EXISTS "
                  "(SELECT 1 FROM processing_jobs j WHERE j.book_id = b.id AND j.state = 'QUEUED')") == 0,
           "a QUEUED book has no queued job (or a job has no book)");
    EXPECT(scalar("SELECT count(*) FROM book_sources") == 6, "the sources table does not hold 6 rows");
    EXPECT(scalar("SELECT count(*) FROM books WHERE native_format_version <> 0 OR active_generation <> ''") == 0,
           "registration activated a generation");
    EXPECT(checkNothingCopied(paths).isEmpty(), "a book file was copied, or content/ or tmp/ was not clean");
    lines->append(linked ? "symlink in the folder was skipped" : "no symlink could be created here: the symlink skip was not exercised");

    // 2. Rescan with nothing changed: no hashing (time logged against S9).
    const ScanSummary second = scanner.scanAll(0, 0, 0);
    lines->append("rescan, nothing changed: " + say(second));
    EXPECT(second.filesHashed == 0 && second.filesUnchanged == 6 && second.booksRegistered == 0 &&
           second.bytesHashed == 0, "a rescan hashed or registered something");

    // 3. Duplicate: one book with two sources; the internal copy is active, the SD copy the fallback.
    QString error;
    QString dupBook;
    {
        QSqlQuery q(QSqlDatabase::database(kConnection, false));
        EXPECT(q.exec("SELECT book_id FROM book_sources GROUP BY book_id HAVING count(*) = 2") && q.next(),
               "no book has two sources");
        dupBook = q.value(0).toString();
    }
    BookSourceResolver resolver(paths, kConnection);
    ResolvedSource active = resolver.resolve(dupBook);
    EXPECT(active.available() && samePath(active.path, libA + "/a1.epub") && active.volumeKind == "internal",
           "the internal copy is not the active source");
    EXPECT(QFile::remove(libA + "/a1.epub"), "cannot remove a1.epub");
    active = resolver.resolve(dupBook);
    EXPECT(active.available() && samePath(active.path, libB + "/dup.epub") && active.volumeKind == "sd",
           "the SD copy did not take over when the internal copy vanished");
    EXPECT(writeFile(libA + "/a1.epub", epub), "cannot restore a1.epub");
    EXPECT(samePath(resolver.resolve(dupBook).path, libA + "/a1.epub"), "the internal copy is not active again");
    // The rewritten a1.epub has a new modification time, so the next scan re-hashes it once (correct
    // product behaviour). Absorb that scan here so the "no hashing" assertion of step 4 only sees
    // files that really did not change.
    const ScanSummary absorbed = scanner.scanAll(0, 0, 0);
    lines->append("rescan after the rewrite of a1.epub: " + say(absorbed));
    EXPECT(absorbed.errors == 0 && absorbed.booksRegistered == 0 && scalar("SELECT count(*) FROM books") == 5,
           "rewriting a1.epub with the same content registered a new book or failed");
    lines->append("duplicate: one book, two sources; internal active, SD fallback and back");

    // 4. "Choose book": one file in place, its folder is NOT added.
    const QString solo = root + "/device/single/solo.txt";
    EXPECT(writeFile(solo, text("solo")), "cannot write solo.txt");
    AddBookOutcome added = manager.addBookFile(solo, 0, 0);
    EXPECT(added.status == kSourceAdded && added.registration.status == kRegisteredNew, "Choose book did not register the file");
    EXPECT(manager.addBookFile(solo, 0, 0).status == kSourceAlreadyKnown, "the same file was added twice");
    EXPECT(scalar("SELECT count(*) FROM library_folders") == 2, "Choose book added a folder");
    EXPECT(scalar("SELECT count(*) FROM book_sources WHERE kind = 'file' AND folder_id IS NULL") == 1,
           "no file source was stored");
    EXPECT(manager.addBookFile(root + "/elsewhere/x.epub", 0, 0).status == kSourceBadPath, "a missing file was accepted");
    EXPECT(writeFile(root + "/elsewhere/x.epub", epub) && manager.addBookFile(root + "/elsewhere/x.epub", 0, 0).status == kSourceBadVolume,
           "a file outside both volumes was accepted");
    EXPECT(checkNothingCopied(paths).isEmpty(), "Choose book copied the file");
    const ScanSummary third = scanner.scanAll(0, 0, 0);
    EXPECT(third.fileSourcesChecked == 1 && third.filesHashed == 0, "the single-file source was not re-checked cheaply");
    lines->append("Choose book: 1 file in place, folder not added, single-file re-check without hashing");

    // 5. Rename: the same size and SHA-256 at a new path relinks the book.
    const int booksBefore = scalar("SELECT count(*) FROM books");
    EXPECT(QFile::rename(libA + "/a2.txt", libA + "/a2-renamed.txt"), "cannot rename a2.txt");
    const ScanSummary renamed = scanner.scanAll(0, 0, 0);
    lines->append("after a rename: " + say(renamed));
    EXPECT(renamed.relinked == 1 && scalar("SELECT count(*) FROM books") == booksBefore, "a rename did not relink the book");
    EXPECT(scalar("SELECT count(*) FROM book_sources WHERE path = 'a2.txt'") == 0 &&
           scalar("SELECT count(*) FROM book_sources WHERE path = 'a2-renamed.txt'") == 1,
           "the source path was not moved");

    // 6. A replaced file registers its new content.
    EXPECT(writeFile(libA + "/a2-renamed.txt", text("replaced with longer text") + text("more")), "cannot rewrite the file");
    const ScanSummary replaced = scanner.scanAll(0, 0, 0);
    lines->append("after replacing a file: " + say(replaced));
    EXPECT(replaced.booksRegistered == 1 && scalar("SELECT count(*) FROM books") == booksBefore + 1,
           "a replaced file did not register as a new book");

    // 7. A vanished file and a vanished folder delete nothing (the host side of the rule).
    QString b1Book;
    {
        QSqlQuery q(QSqlDatabase::database(kConnection, false));
        EXPECT(q.exec("SELECT book_id FROM book_sources WHERE path = 'b1.txt'") && q.next(), "b1.txt has no source");
        b1Book = q.value(0).toString();
    }
    const int allBooks = scalar("SELECT count(*) FROM books");
    const std::string b1Bytes = text("bravo");
    EXPECT(QFile::remove(libB + "/b1.txt"), "cannot remove b1.txt");
    EXPECT(!resolver.resolve(b1Book).available(), "a missing file is still resolved");
    EXPECT(QDir().rename(libB, libB + ".gone"), "cannot move libB away");
    const ScanSummary gone = scanner.scanAll(0, 0, 0);
    lines->append("folder unavailable: " + say(gone));
    EXPECT(gone.foldersUnavailable == 1 && scalar("SELECT count(*) FROM books") == allBooks &&
           scalar("SELECT count(*) FROM book_sources WHERE book_id = '" + b1Book + "'") == 1,
           "a missing folder deleted something");
    EXPECT(QDir().rename(libB + ".gone", libB) && writeFile(libB + "/b1.txt", b1Bytes), "cannot restore libB");
    EXPECT(resolver.resolve(b1Book).available(), "the book is not available again after the file returned");

    // 8. Removing a folder removes only the books that live only there; the files stay.
    QStringList removed;
    EXPECT(manager.removeFolder(addB.folderId, &removed, &error), "removing the folder failed");
    EXPECT(removed.size() == 2, "removing libB did not remove exactly its two own books (b1 and the DRM book)");
    EXPECT(scalar("SELECT count(*) FROM books WHERE id = '" + dupBook + "'") == 1, "the book with a copy elsewhere left the library");
    EXPECT(QFileInfo(libB + "/dup.epub").isFile() && QFileInfo(libB + "/drm.epub").isFile(), "a book file was touched");
    EXPECT(samePath(resolver.resolve(dupBook).path, libA + "/a1.epub"), "the remaining copy is not resolved");
    lines->append("folder removed: its own books left the library, the shared book stayed, files untouched");
    return QString();
}

/**
 * Non-ASCII names (device fix): a Vietnamese folder and book file are stored and found
 * exactly as on disk (UTF-8 to QString and back), registered and still "unchanged" on a rescan.
 */
QString runNonAsciiScenario(const QString &root, QStringList *lines)
{
    const StoragePaths paths(root);
    const QString internalRoot = root + "/device";
    // Literals split so a hex escape never swallows the next letter: "Sách tiên hiệp", "Đấu phá.txt".
    const QString folderName = QString::fromUtf8("S\xC3\xA1" "ch ti\xC3\xAA" "n hi\xE1\xBB\x87" "p");
    const QString bookName = QString::fromUtf8("\xC4\x90\xE1\xBA\xA5" "u ph\xC3\xA1" ".txt");
    const QString folder = internalRoot + "/" + folderName;
    EXPECT(writeFile(folder + "/" + bookName, text("utf8 root")), "cannot write the Vietnamese-named book");
    EXPECT(writeFile(folder + "/" + folderName + "/" + bookName, text("utf8 sub")),
           "cannot write the Vietnamese-named book in a Vietnamese subfolder");
    QStringList internalRoots, sdRoots;
    internalRoots << internalRoot << QFileInfo(internalRoot).canonicalFilePath();
    sdRoots << root + "/sdcard";
    LibrarySourceManager manager(paths, kConnection, LibraryVolumes(internalRoots, sdRoots));
    const AddFolderOutcome add = manager.addFolder(folder);
    EXPECT(add.status == kSourceAdded, "the Vietnamese-named folder was refused");
    EXPECT(add.path.endsWith("/" + folderName), "the stored folder name differs from the on-disk name");
    QSqlQuery q(QSqlDatabase::database(kConnection, false));
    EXPECT(q.exec("SELECT path FROM library_folders") && q.next() && q.value(0).toString() == add.path &&
           add.path.endsWith("/" + folderName) && !q.next(),
           "library_folders.path is not the on-disk name (mojibake)");
    const ScanSummary first = LibraryScanner(paths, kConnection).scanAll(0, 0, 0);
    EXPECT(first.booksRegistered == 2 && first.errors == 0, "the Vietnamese-named books were not registered");
    const QString rels[2] = {bookName, folderName + "/" + bookName};
    for (int i = 0; i < 2; ++i) {
        QSqlQuery byPath(QSqlDatabase::database(kConnection, false));
        byPath.prepare("SELECT count(*) FROM book_sources WHERE path = ?");
        byPath.addBindValue(rels[i]);
        EXPECT(byPath.exec() && byPath.next() && byPath.value(0).toInt() == 1,
               "book_sources.path is not the on-disk relative name (mojibake)");
    }
    const ScanSummary again = LibraryScanner(paths, kConnection).scanAll(0, 0, 0);
    EXPECT(again.filesUnchanged == 2 && again.filesHashed == 0,
           "a rescan did not match the stored non-ASCII paths to the files");
    lines->append("non-ASCII names: folder and 2 books stored as on disk, rescan matched them");
    return QString();
}

/** Runs the non-ASCII scenario on its own scratch database and root. */
QString runNonAsciiPart(QStringList *lines)
{
    const QString root = StoragePaths::defaultRoot() + "/selftest-scan-utf8";
    ImportJob::removeTree(root);
    QString error;
    {
        Database db(kConnection);
        QString openError;
        error = db.open(StoragePaths(root).databaseFile(), &openError) ? runNonAsciiScenario(root, lines)
                                                                        : "scratch database: " + openError;
    }
    ImportJob::removeTree(root);
    return error;
}

/** Part B: the real SD card, when present. Logs the volume kind and the scan times. */
QString runSdPart(QStringList *lines)
{
    const LibraryVolumes real;
    const QString sd = real.primarySdRoot();
    if (sd.isEmpty() || !QFileInfo(sd).isDir()) {
        lines->append("SD part skipped: no SD card mounted at " + sd);
        return QString();
    }
    const QString root = StoragePaths::defaultRoot() + "/selftest-scan-sd";
    const QString folder = sd + "/BerryReader-scantest";
    ImportJob::removeTree(root);
    ImportJob::removeTree(folder);
    if (!writeFile(folder + "/sd1.txt", text("sd one")) || !writeFile(folder + "/Sub/sd2.txt", text("sd two"))) {
        lines->append("SD part skipped: the card is not writable");
        return QString();
    }
    QString result;
    {
        Database db("selftest-scan-sd");
        QString error;
        if (!db.open(StoragePaths(root).databaseFile(), &error)) {
            result = "SD scratch database: " + error;
        } else {
            const StoragePaths paths(root);
            LibrarySourceManager manager(paths, "selftest-scan-sd", real);
            const AddFolderOutcome add = manager.addFolder(folder);
            LibraryScanner scanner(paths, "selftest-scan-sd");
            if (add.status != kSourceAdded) {
                result = "the SD folder was refused";
            } else {
                const ScanSummary scan = scanner.scanAll(0, 0, 0);
                const ScanSummary again = scanner.scanAll(0, 0, 0);
                QSqlQuery q(QSqlDatabase::database("selftest-scan-sd", false));
                q.exec("SELECT volume_kind FROM library_folders");
                const QString kind = q.next() ? q.value(0).toString() : QString();
                lines->append("SD card: folder kind " + kind + "; scan " + say(scan));
                lines->append("SD card rescan, nothing changed: " + say(again));
                if (kind != "sd" || scan.booksRegistered != 2 || again.filesHashed != 0) {
                    result = "the SD card scan did not register 2 books on an 'sd' folder or the rescan hashed";
                }
            }
        }
    }
    ImportJob::removeTree(root);
    ImportJob::removeTree(folder);
    return result;
}

class LibraryScanCase : public SelfTestCase
{
public:
    QString id() const { return "library-scan"; }
    QString englishName() const { return "Library folders: scan in place, identity, relink, remove"; }
    QString title() const { return "Library scan"; }
    QString hint() const
    {
        return "Scans scratch library folders (device and SD stand-ins) and, when an SD card is mounted, "
               "a folder on the card: registration without copying, one level of subfolders, "
               "duplicates, rename relink, Choose book, vanished files and folders, folder removal. "
               "Logs the rescan time for the S9 comparison.";
    }
    int timeoutMs() const { return 180000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-scan";
        ImportJob::removeTree(root);
        QStringList lines;
        QString error;
        {
            Database db(kConnection);
            if (!db.open(StoragePaths(root).databaseFile(), &error)) {
                error = "scratch database: " + error;
            } else {
                error = runScenario(root, &lines);
            }
        }
        ImportJob::removeTree(root);
        if (error.isEmpty()) {
            error = runNonAsciiPart(&lines);
        }
        if (error.isEmpty()) {
            error = runSdPart(&lines);
        }
        if (!error.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, lines.join("; ") + "; FAILED: " + error);
        }
        return SelfTestOutcome(berryreader::core::kStatusPass, lines.join("; "));
    }
};

} // namespace

SelfTestCase *createLibraryScanSelfTest()
{
    return new LibraryScanCase;
}

QList<SelfTestCase *> createLibrarySelfTests()
{
    QList<SelfTestCase *> tests;
    tests << createLibraryScanSelfTest() << createBbifUntrustedSelfTest();
    return tests;
}
