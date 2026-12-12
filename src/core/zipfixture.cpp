#include "zipfixture.h"

#include <cstring>

#include "zlib.h"

namespace berryreader {
namespace core {

namespace {

const unsigned long kUnixRegular0644 = 0100644UL << 16;
const unsigned long kUnixDirectory0755 = 0040755UL << 16;
const unsigned long kUnixSymlink0777 = 0120777UL << 16;
/** Version made by: Unix host (3), spec 3.0 (30). */
const unsigned long kMadeByUnix = (3UL << 8) | 30;
const unsigned long kVersionNeeded = 20;
/** 1980-01-01 in MS-DOS date format. */
const unsigned long kDosDate = (0UL << 9) | (1UL << 5) | 1UL;
const unsigned long kGenerateChunk = 64 * 1024;

void put16(std::string *out, unsigned long value)
{
    out->push_back(static_cast<char>(value & 0xFF));
    out->push_back(static_cast<char>((value >> 8) & 0xFF));
}

void put32(std::string *out, unsigned long value)
{
    put16(out, value & 0xFFFF);
    put16(out, (value >> 16) & 0xFFFF);
}

/** Raw deflate (no zlib header, as ZIP stores it) of the entry's content. */
std::string deflateEntry(const ZipFixtureEntry &entry, unsigned long *crc, unsigned long *size)
{
    z_stream stream;
    std::memset(&stream, 0, sizeof(stream));
    deflateInit2(&stream, Z_BEST_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    std::string out;
    std::vector<unsigned char> input;
    std::vector<unsigned char> output(kGenerateChunk);
    unsigned long remaining = entry.zeroBytes > 0 ? entry.zeroBytes
                                                  : static_cast<unsigned long>(entry.content.size());
    unsigned long offset = 0;
    *crc = crc32(0L, Z_NULL, 0);
    *size = remaining;
    int flush = Z_NO_FLUSH;
    do {
        const unsigned long take = remaining < kGenerateChunk ? remaining : kGenerateChunk;
        if (entry.zeroBytes > 0) {
            input.assign(take, 0);
        } else {
            input.assign(entry.content.begin() + offset, entry.content.begin() + offset + take);
        }
        offset += take;
        remaining -= take;
        flush = remaining == 0 ? Z_FINISH : Z_NO_FLUSH;
        stream.next_in = input.empty() ? Z_NULL : &input[0];
        stream.avail_in = static_cast<uInt>(take);
        if (take > 0) {
            *crc = crc32(*crc, &input[0], static_cast<uInt>(take));
        }
        do {
            stream.next_out = &output[0];
            stream.avail_out = static_cast<uInt>(output.size());
            deflate(&stream, flush);
            out.append(reinterpret_cast<const char *>(&output[0]),
                       output.size() - stream.avail_out);
        } while (stream.avail_out == 0);
    } while (flush != Z_FINISH);
    deflateEnd(&stream);
    return out;
}

ZipFixtureEntry stored(const std::string &name, const std::string &content)
{
    ZipFixtureEntry entry(name, content);
    entry.deflate = false;
    return entry;
}

const char *const kContainerXml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">\n"
    "  <rootfiles>\n"
    "    <rootfile full-path=\"%OPF%\" media-type=\"application/oebps-package+xml\"/>\n"
    "  </rootfiles>\n"
    "</container>\n";

std::string containerXml(const std::string &opfPath)
{
    std::string xml(kContainerXml);
    const std::string marker("%OPF%");
    xml.replace(xml.find(marker), marker.size(), opfPath);
    return xml;
}

std::string chapter(const std::string &title, const std::string &body)
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>" + title +
           "</title><link rel=\"stylesheet\" href=\"style.css\" type=\"text/css\"/></head>\n"
           "<body><h1>" + title + "</h1><p>" + body + "</p></body></html>\n";
}

std::vector<ZipFixtureEntry> epub2Entries()
{
    std::vector<ZipFixtureEntry> entries;
    entries.push_back(stored("mimetype", "application/epub+zip"));
    entries.push_back(ZipFixtureEntry("META-INF/container.xml", containerXml("OEBPS/content.opf")));
    entries.push_back(ZipFixtureEntry("OEBPS/content.opf",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\" unique-identifier=\"id\">\n"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
        "<dc:title>Fixture Two</dc:title><dc:language>en</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000002</dc:identifier>"
        "</metadata>\n"
        "<manifest><item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>"
        "<item id=\"c1\" href=\"chapter1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"css\" href=\"style.css\" media-type=\"text/css\"/></manifest>\n"
        "<spine toc=\"ncx\"><itemref idref=\"c1\"/></spine>\n</package>\n"));
    entries.push_back(ZipFixtureEntry("OEBPS/toc.ncx",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\"><navMap>"
        "<navPoint id=\"n1\" playOrder=\"1\"><navLabel><text>One</text></navLabel>"
        "<content src=\"chapter1.xhtml\"/></navPoint></navMap></ncx>\n"));
    entries.push_back(ZipFixtureEntry("OEBPS/chapter1.xhtml",
        chapter("One", "A short test paragraph written for the BerryReader fixtures.")));
    entries.push_back(ZipFixtureEntry("OEBPS/style.css", "p { margin: 0; text-indent: 1em; }\n"));
    return entries;
}

std::vector<ZipFixtureEntry> epub3Entries()
{
    std::vector<ZipFixtureEntry> entries;
    entries.push_back(stored("mimetype", "application/epub+zip"));
    ZipFixtureEntry metaInf("META-INF/", "");
    metaInf.externalAttributes = kUnixDirectory0755;
    entries.push_back(metaInf);
    entries.push_back(ZipFixtureEntry("META-INF/container.xml", containerXml("EPUB/package.opf")));
    entries.push_back(ZipFixtureEntry("EPUB/package.opf",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">\n"
        "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
        "<dc:title>Fixture Three</dc:title><dc:language>vi</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000003</dc:identifier>"
        "<meta property=\"dcterms:modified\">2026-11-30T00:00:00Z</meta></metadata>\n"
        "<manifest><item id=\"nav\" href=\"nav.xhtml\" properties=\"nav\" "
        "media-type=\"application/xhtml+xml\"/>"
        "<item id=\"c1\" href=\"text/ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
        "<item id=\"css\" href=\"text/style.css\" media-type=\"text/css\"/></manifest>\n"
        "<spine><itemref idref=\"c1\"/></spine>\n</package>\n"));
    entries.push_back(ZipFixtureEntry("EPUB/nav.xhtml",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\">"
        "<head><title>Nav</title></head><body><nav epub:type=\"toc\"><ol>"
        "<li><a href=\"text/ch1.xhtml\">Một</a></li></ol></nav></body></html>\n"));
    entries.push_back(ZipFixtureEntry("EPUB/text/ch1.xhtml",
        chapter("Một", "Đoạn văn thử viết riêng cho BerryReader: tiếng Việt có dấu.")));
    entries.push_back(ZipFixtureEntry("EPUB/text/style.css", "body { line-height: 1.4; }\n"));
    return entries;
}

} // namespace

ZipFixtureEntry::ZipFixtureEntry(const std::string &entryName, const std::string &entryContent)
    : name(entryName)
    , content(entryContent)
    , zeroBytes(0)
    , deflate(true)
    , lieAboutSize(false)
    , declaredSize(0)
    , corruptCrc(false)
    , versionMadeBy(kMadeByUnix)
    , externalAttributes(kUnixRegular0644)
    , flags(0)
{
}

std::string buildZipFixture(const std::vector<ZipFixtureEntry> &entries)
{
    std::string archive;
    std::string central;
    for (std::vector<ZipFixtureEntry>::size_type i = 0; i < entries.size(); ++i) {
        const ZipFixtureEntry &entry = entries[i];
        unsigned long crc = 0;
        unsigned long size = 0;
        std::string data;
        if (entry.deflate) {
            data = deflateEntry(entry, &crc, &size);
        } else {
            data = entry.content;
            size = static_cast<unsigned long>(data.size());
            crc = crc32(crc32(0L, Z_NULL, 0),
                        reinterpret_cast<const Bytef *>(data.data()), static_cast<uInt>(data.size()));
        }
        if (entry.corruptCrc) {
            crc ^= 0xFFFFFFFFUL;
        }
        const unsigned long declared = entry.lieAboutSize ? entry.declaredSize : size;
        const unsigned long method = entry.deflate ? 8 : 0;
        const unsigned long offset = static_cast<unsigned long>(archive.size());
        const unsigned long nameLength = static_cast<unsigned long>(entry.name.size());

        put32(&archive, 0x04034b50UL);
        put16(&archive, kVersionNeeded);
        put16(&archive, entry.flags);
        put16(&archive, method);
        put16(&archive, 0);
        put16(&archive, kDosDate);
        put32(&archive, crc);
        put32(&archive, static_cast<unsigned long>(data.size()));
        put32(&archive, declared);
        put16(&archive, nameLength);
        put16(&archive, 0);
        archive += entry.name;
        archive += data;

        put32(&central, 0x02014b50UL);
        put16(&central, entry.versionMadeBy);
        put16(&central, kVersionNeeded);
        put16(&central, entry.flags);
        put16(&central, method);
        put16(&central, 0);
        put16(&central, kDosDate);
        put32(&central, crc);
        put32(&central, static_cast<unsigned long>(data.size()));
        put32(&central, declared);
        put16(&central, nameLength);
        put16(&central, 0);
        put16(&central, 0);
        put16(&central, 0);
        put16(&central, 0);
        put32(&central, entry.externalAttributes);
        put32(&central, offset);
        central += entry.name;
    }
    const unsigned long centralOffset = static_cast<unsigned long>(archive.size());
    archive += central;
    put32(&archive, 0x06054b50UL);
    put16(&archive, 0);
    put16(&archive, 0);
    put16(&archive, static_cast<unsigned long>(entries.size()));
    put16(&archive, static_cast<unsigned long>(entries.size()));
    put32(&archive, static_cast<unsigned long>(central.size()));
    put32(&archive, centralOffset);
    put16(&archive, 0);
    return archive;
}

unsigned long zipSymlinkAttributes()
{
    return kUnixSymlink0777;
}

std::string epub2Fixture()
{
    return buildZipFixture(epub2Entries());
}

std::string epub3Fixture()
{
    return buildZipFixture(epub3Entries());
}

std::string fontObfuscatedEpubFixture()
{
    std::vector<ZipFixtureEntry> entries = epub3Entries();
    entries.push_back(ZipFixtureEntry("META-INF/encryption.xml",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<encryption xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\" "
        "xmlns:enc=\"http://www.w3.org/2001/04/xmlenc#\">\n"
        "<!-- font obfuscation only -->\n"
        "<enc:EncryptedData><enc:EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\"/>"
        "<enc:CipherData><enc:CipherReference URI=\"EPUB/fonts/a.otf\"/></enc:CipherData>"
        "</enc:EncryptedData>\n"
        "<enc:EncryptedData><enc:EncryptionMethod Algorithm='http://ns.adobe.com/pdf/enc#RC'/>"
        "<enc:CipherData><enc:CipherReference URI=\"EPUB/fonts/b.otf\"/></enc:CipherData>"
        "</enc:EncryptedData>\n</encryption>\n"));
    entries.push_back(ZipFixtureEntry("EPUB/fonts/a.otf", std::string(256, '\x5a')));
    entries.push_back(ZipFixtureEntry("EPUB/fonts/b.otf", std::string(256, '\x3c')));
    return buildZipFixture(entries);
}

std::string drmEpubFixture()
{
    std::vector<ZipFixtureEntry> entries = epub2Entries();
    entries.push_back(ZipFixtureEntry("META-INF/encryption.xml",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<encryption xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">\n"
        "<EncryptedData xmlns=\"http://www.w3.org/2001/04/xmlenc#\">"
        "<EncryptionMethod Algorithm=\"http://www.w3.org/2001/04/xmlenc#aes128-cbc\"/>"
        "<KeyInfo xmlns=\"http://www.w3.org/2000/09/xmldsig#\"><resource/></KeyInfo>"
        "<CipherData><CipherReference URI=\"OEBPS/chapter1.xhtml\"/></CipherData>"
        "</EncryptedData>\n</encryption>\n"));
    return buildZipFixture(entries);
}

std::string zipSlipFixture()
{
    std::vector<ZipFixtureEntry> entries;
    entries.push_back(ZipFixtureEntry("OEBPS/ok.xhtml", chapter("Ok", "Fine.")));
    entries.push_back(ZipFixtureEntry("../evil.txt", "escaped"));
    return buildZipFixture(entries);
}

std::string absolutePathFixture()
{
    std::vector<ZipFixtureEntry> entries;
    entries.push_back(ZipFixtureEntry("OEBPS/ok.xhtml", chapter("Ok", "Fine.")));
    entries.push_back(ZipFixtureEntry("/tmp/evil.txt", "escaped"));
    return buildZipFixture(entries);
}

std::string zipBombFixture()
{
    std::vector<ZipFixtureEntry> entries;
    ZipFixtureEntry bomb("bomb.bin", "");
    bomb.zeroBytes = 10UL * 1024 * 1024;
    entries.push_back(bomb);
    return buildZipFixture(entries);
}

std::string hugeEntryFixture()
{
    std::vector<ZipFixtureEntry> entries;
    ZipFixtureEntry huge("huge.bin", "");
    huge.zeroBytes = 21UL * 1024 * 1024;
    entries.push_back(huge);
    return buildZipFixture(entries);
}

std::string lyingHeaderFixture()
{
    std::vector<ZipFixtureEntry> entries;
    ZipFixtureEntry liar("small.txt", "");
    liar.zeroBytes = 21UL * 1024 * 1024;
    liar.lieAboutSize = true;
    liar.declaredSize = 1000;
    entries.push_back(liar);
    return buildZipFixture(entries);
}

std::string corruptSecondEntryFixture()
{
    std::vector<ZipFixtureEntry> entries;
    entries.push_back(ZipFixtureEntry("OEBPS/first.xhtml", chapter("First", "Written first.")));
    ZipFixtureEntry broken("OEBPS/second.xhtml", chapter("Second", "Its CRC is wrong."));
    broken.corruptCrc = true;
    entries.push_back(broken);
    return buildZipFixture(entries);
}

} // namespace core
} // namespace berryreader
