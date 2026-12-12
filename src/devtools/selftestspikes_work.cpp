// Device spike S5: longest non-interruptible sections of the build steps.
// Debug builds only (BR_DEVTOOLS), throwaway.
//
// Measured with the existing build code: libmobi load + parse (core::unpackMobi), one large image
// decode (ImageDecoder::decodeScaled) and ZIP entry inflate (core::ZipArchive). The gap between two
// cancel/yield opportunities is the figure that matters, so the MOBI sink records the time between
// consecutive callbacks and the ZIP loop records the time of each 64 KB read.
// Inputs: generated fixtures, plus optional files the dev puts in `<shared>/spike-input/`
// (large.mobi, large.azw3, large.epub, large.jpg, large.png). A missing file logs "no input".
// Input files are only read, never changed or deleted, and their real names are never logged.

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtGui/QImage>
#include <QtGui/QImageReader>

#include <string>
#include <vector>

#include "core/mobifixture.h"
#include "core/mobiunpack.h"
#include "core/ziparchive.h"
#include "core/zipfixture.h"
#include "platform/imagedecoder.h"
#include "selftestspikes_cases.h"
#include "selftestspikes_common.h"

using namespace spike;
using namespace berryreader::core;

namespace {

/** Counts sink callbacks and the longest wall time between two of them. */
class TimingSink : public MobiSink
{
public:
    TimingSink() : files(0), calls(0), bytes(0), firstUs(-1), maxGapUs(0), m_start(monoUs()), m_last(m_start) {}
    bool writeFile(const std::string &, const unsigned char *, std::size_t size)
    {
        ++files;
        bytes += static_cast<long long>(size);
        tick();
        return true;
    }
    bool cancelled() const
    {
        const_cast<TimingSink *>(this)->tick();
        return false;
    }
    void tick()
    {
        const long long now = monoUs();
        if (firstUs < 0) {
            firstUs = now - m_start;
        }
        if (now - m_last > maxGapUs) {
            maxGapUs = now - m_last;
        }
        m_last = now;
        ++calls;
    }
    /** Time from the last callback to now (the tail after the final callback). */
    long long tailUs() const { return monoUs() - m_last; }
    int files;
    int calls;
    long long bytes;
    long long firstUs;
    long long maxGapUs;

private:
    long long m_start;
    long long m_last;
};

struct MobiFixture {
    const char *name;
    std::string data;
};

QString inputPath(const QString &shared, const char *name)
{
    return shared + "/spike-input/" + name;
}

QByteArray smallJpeg()
{
    QImage image(64, 64, QImage::Format_RGB32);
    image.fill(0x336699);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG", 80);
    return bytes;
}

void runMobi(Log *log, const QString &label, const QString &path)
{
    TimingSink sink;
    const long long cpu0 = threadCpuUs();
    const long long t0 = monoUs();
    const MobiUnpackResult r = unpackMobi(std::string(QFile::encodeName(path).constData()), &sink);
    const long long total = monoUs() - t0;
    const long long cpu = cpu0 < 0 ? -1 : threadCpuUs() - cpu0;
    log->add(QString("mobi[%1] size=%2 error=%3 flavour=%4 files=%5 bytes=%6 sink_calls=%7 total_us=%8 cpu_us=%9 first_callback_us=%10 max_gap_us=%11 tail_after_last_us=%12 (first_callback = load+parse before any cancel check)")
        .arg(label).arg(QFileInfo(path).size()).arg(static_cast<int>(r.error)).arg(static_cast<int>(r.flavour))
        .arg(sink.files).arg(sink.bytes).arg(sink.calls).arg(total).arg(cpu).arg(sink.firstUs).arg(sink.maxGapUs)
        .arg(sink.tailUs()));
}

void runImage(Log *log, const QString &label, const QString &path)
{
    QImageReader reader(path);
    const QSize size = reader.size();
    QImage image;
    QString error;
    const long long cpu0 = threadCpuUs();
    const long long t0 = monoUs();
    const bool ok = ImageDecoder::decodeScaled(path, 1024, 768, 16LL * 1024 * 1024, 0, 0, &image, &error);
    const long long total = monoUs() - t0;
    const long long cpu = cpu0 < 0 ? -1 : threadCpuUs() - cpu0;
    log->add(QString("image[%1] file_bytes=%2 source=%3x%4 ok=%5 out=%6x%7 total_us=%8 cpu_us=%9 reason=%10 (one call, no yield inside)")
        .arg(label).arg(QFileInfo(path).size()).arg(size.width()).arg(size.height()).arg(ok).arg(image.width())
        .arg(image.height()).arg(total).arg(cpu).arg(error));
}

/** A large synthetic picture: gradient plus noise, so the codec has real work. */
QImage syntheticPicture(int w, int h)
{
    QImage image(w, h, QImage::Format_RGB32);
    unsigned seed = 7;
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < w; ++x) {
            seed = seed * 1664525u + 1013904223u;
            const int n = (seed >> 24) & 0x1F;
            line[x] = qRgb((x * 255 / w + n) & 0xFF, (y * 255 / h + n) & 0xFF, ((x + y) * 255 / (w + h) + n) & 0xFF);
        }
    }
    return image;
}

/** Reads every entry of the archive in 64 KB steps; logs the slowest single read and the slowest entry. */
void runZipFile(Log *log, const QString &label, const QString &path)
{
    ZipArchive zip;
    if (!zip.open(std::string(QFile::encodeName(path).constData()))) {
        log->add(QString("zip[%1] open failed").arg(label));
        return;
    }
    QByteArray buffer(64 * 1024, 0);
    int entries = 0;
    long long maxRead = 0, maxEntry = 0, maxEntryBytes = 0, total = 0, bytes = 0;
    const long long t0 = monoUs();
    ZipArchive::Step step = zip.first();
    while (step == ZipArchive::kStepEntry && entries < 5000) {
        ZipEntryHeader header;
        if (zip.header(&header) && zip.openEntry()) {
            const long long e0 = monoUs();
            long long entryBytes = 0;
            for (;;) {
                const long long r0 = monoUs();
                const long n = zip.read(buffer.data(), static_cast<unsigned>(buffer.size()));
                const long long r = monoUs() - r0;
                if (r > maxRead) {
                    maxRead = r;
                }
                if (n <= 0) {
                    break;
                }
                entryBytes += n;
            }
            zip.closeEntry();
            const long long e = monoUs() - e0;
            if (e > maxEntry) {
                maxEntry = e;
                maxEntryBytes = entryBytes;
            }
            bytes += entryBytes;
            ++entries;
        }
        step = zip.next();
    }
    total = monoUs() - t0;
    log->add(QString("zip[%1] size=%2 entries=%3 inflated_bytes=%4 total_us=%5 max_64KB_read_us=%6 slowest_entry_us=%7 slowest_entry_bytes=%8")
        .arg(label).arg(QFileInfo(path).size()).arg(entries).arg(bytes).arg(total).arg(maxRead).arg(maxEntry)
        .arg(maxEntryBytes));
}

/** One 8 MB deflated entry read whole in a single call (the worst case if a caller did not chunk). */
void runZipWhole(Log *log, const QString &path, int entryBytes)
{
    ZipArchive zip;
    if (!zip.open(std::string(QFile::encodeName(path).constData())) || zip.first() != ZipArchive::kStepEntry
        || !zip.openEntry()) {
        log->add("zip[generated whole] open failed");
        return;
    }
    QByteArray big(entryBytes + 1, 0);
    const long long cpu0 = threadCpuUs();
    const long long t0 = monoUs();
    const long n = zip.read(big.data(), static_cast<unsigned>(big.size()));
    const long long total = monoUs() - t0;
    const long long cpu = cpu0 < 0 ? -1 : threadCpuUs() - cpu0;
    zip.closeEntry();
    log->add(QString("zip[generated whole entry in ONE read] bytes=%1 total_us=%2 cpu_us=%3").arg(n).arg(total).arg(cpu));
}

class S5Case : public SelfTestCase
{
public:
    explicit S5Case(const QString &shared) : m_shared(shared) {}
    QString id() const { return "spike-s5"; }
    QString englishName() const { return "Spike S5: longest non-interruptible sections"; }
    QString title() const { return "Spike S5: non-interruptible"; }
    QString hint() const
    {
        return "Times libmobi load+parse, a big image decode and ZIP inflate on generated fixtures and on optional files in documents/BerryReader/spike-input.";
    }
    int timeoutMs() const { return 240000; }

    SelfTestOutcome execute()
    {
        Log log("S5");
        if (m_shared.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, "no shared folder (access_shared?)");
        }
        log.add("API: core::unpackMobi (libmobi), ImageDecoder::decodeScaled, core::ZipArchive::read (64 KB steps); wall = CLOCK_MONOTONIC, cpu = CLOCK_THREAD_CPUTIME_ID");
        const QString work = m_shared + "/spike/spike-s5";
        removeTree(work);
        QDir().mkpath(work);

        const QByteArray jpeg = smallJpeg();
        const std::string image(jpeg.constData(), jpeg.size());
        MobiFixture fixtures[3];
        fixtures[0].name = "mobi6-fixture";
        fixtures[0].data = mobi6Fixture(image);
        fixtures[1].name = "kf8-fixture";
        fixtures[1].data = kf8Fixture(image);
        fixtures[2].name = "mobi6-200-images-fixture";
        fixtures[2].data = manyImagesFixture(200);
        for (int i = 0; i < 3; ++i) {
            const QString path = work + QString("/f%1.mobi").arg(i);
            QFile f(path);
            if (f.open(QIODevice::WriteOnly) && f.write(fixtures[i].data.data(), fixtures[i].data.size()) >= 0) {
                f.close();
                runMobi(&log, fixtures[i].name, path);
            }
        }
        log.add("generated MOBI fixtures are tiny: the maxima that matter come from spike-input/large.mobi and large.azw3");
        logInput(&log, "mobi", "large.mobi", 0);
        logInput(&log, "azw3", "large.azw3", 0);

        // Images: 12 Mpx JPEG (decoded at reduced size by the codec) and 4 Mpx PNG (full decode).
        const QString jpg = work + "/big.jpg";
        const QString png = work + "/big.png";
        if (syntheticPicture(4000, 3000).save(jpg, "JPEG", 85)) {
            runImage(&log, "generated 4000x3000 JPEG", jpg);
        } else {
            log.add("image[generated JPEG] could not be written");
        }
        if (syntheticPicture(2000, 2000).save(png, "PNG")) {
            runImage(&log, "generated 2000x2000 PNG", png);
        } else {
            log.add("image[generated PNG] could not be written");
        }
        logInput(&log, "jpg", "large.jpg", 1);
        logInput(&log, "png", "large.png", 1);

        // ZIP: an 8 MB deflated entry, chunked and whole.
        const int entryBytes = 8 * 1024 * 1024;
        std::string text;
        text.reserve(entryBytes);
        unsigned seed = 99;
        while (static_cast<int>(text.size()) < entryBytes) {
            seed = seed * 1103515245u + 12345u;
            text += static_cast<char>('a' + ((seed >> 16) % 26));
            if (((seed >> 8) & 7) == 0) {
                text += ' ';
            }
        }
        text.resize(entryBytes);
        std::vector<ZipFixtureEntry> entries;
        entries.push_back(ZipFixtureEntry("big.txt", text));
        const std::string zipData = buildZipFixture(entries);
        const QString zipPath = work + "/big.zip";
        QFile zf(zipPath);
        if (zf.open(QIODevice::WriteOnly) && zf.write(zipData.data(), zipData.size()) == static_cast<qint64>(zipData.size())) {
            zf.close();
            runZipFile(&log, "generated 8 MB entry", zipPath);
            runZipWhole(&log, zipPath, entryBytes);
        } else {
            log.add("zip[generated] could not be written");
        }
        logInput(&log, "epub", "large.epub", 2);

        log.add(QString("cleanup removeTree=%1").arg(removeTree(work)));
        QDir().rmdir(m_shared + "/spike");
        return manual(log);
    }

private:
    /** kind: 0 = MOBI, 1 = image, 2 = ZIP. Logs "no input" when the file is absent. */
    void logInput(Log *log, const char *what, const char *file, int kind) const
    {
        const QString path = inputPath(m_shared, file);
        if (!QFileInfo(path).isFile()) {
            log->add(QString("%1 input: no input (place %2 in documents/BerryReader/spike-input/)").arg(what, file));
            return;
        }
        const QString label = QString("input %1").arg(file);
        if (kind == 0) {
            runMobi(log, label, path);
        } else if (kind == 1) {
            runImage(log, label, path);
        } else {
            runZipFile(log, label, path);
        }
    }

    QString m_shared;
};

} // namespace

SelfTestCase *createSpikeS5(const QString &sharedFolder)
{
    return new S5Case(sharedFolder);
}
