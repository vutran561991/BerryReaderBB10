#include "mobifixture.h"

namespace berryreader {
namespace core {

const char *const kMobiFixtureTitle = "Truy\xE1\xBB\x87n th\xE1\xBB\xAD MOBI";   // Vietnamese: "Truyen thu MOBI"
const char *const kMobiFixtureAuthor = "Nguy\xE1\xBB\x85n V\xC4\x83n A";        // Vietnamese name, with diacritics
const char *const kMobiFixtureIsbn = "9780306406157";
const char *const kMobiFixtureLanguage = "vi";
const char *const kMobiFixtureText = "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t: xin ch\xC3\xA0o.";  // "Tieng Viet: xin chao." with diacritics

namespace {

const unsigned long kNotSet = 0xFFFFFFFFUL;
const std::size_t kTextRecordBytes = 4096;
const std::size_t kMobiHeaderLength = 264;   ///< From "MOBI" to the end of the last known field.

/** EXTH record tags (MOBI format). */
const unsigned long kExthAuthor = 100;
const unsigned long kExthIsbn = 104;
const unsigned long kExthKf8Boundary = 121;
const unsigned long kExthCoverOffset = 201;
const unsigned long kExthUpdatedTitle = 503;
const unsigned long kExthLanguage = 524;

void put16(std::string *out, unsigned long value)
{
    out->push_back(static_cast<char>((value >> 8) & 0xFF));
    out->push_back(static_cast<char>(value & 0xFF));
}

void put32(std::string *out, unsigned long value)
{
    out->push_back(static_cast<char>((value >> 24) & 0xFF));
    out->push_back(static_cast<char>((value >> 16) & 0xFF));
    out->push_back(static_cast<char>((value >> 8) & 0xFF));
    out->push_back(static_cast<char>(value & 0xFF));
}

void set32(std::string *out, std::size_t at, unsigned long value)
{
    std::string bytes;
    put32(&bytes, value);
    out->replace(at, 4, bytes);
}

unsigned long get32(const std::string &in, std::size_t at)
{
    return (static_cast<unsigned long>(static_cast<unsigned char>(in[at])) << 24) |
           (static_cast<unsigned long>(static_cast<unsigned char>(in[at + 1])) << 16) |
           (static_cast<unsigned long>(static_cast<unsigned char>(in[at + 2])) << 8) |
           static_cast<unsigned long>(static_cast<unsigned char>(in[at + 3]));
}

/** `value` as ten decimal digits, the fixed width of a MOBI 6 `filepos`. */
std::string tenDigits(std::size_t value)
{
    std::string digits(10, '0');
    for (std::size_t i = 10; i > 0 && value != 0; --i) {
        digits[i - 1] = static_cast<char>('0' + value % 10);
        value /= 10;
    }
    return digits;
}

std::string exthRecord(unsigned long tag, const std::string &data)
{
    std::string out;
    put32(&out, tag);
    put32(&out, static_cast<unsigned long>(data.size() + 8));
    return out + data;
}

/**
 * EXTH block: title, author, ISBN, language, cover = first image, plus `extra` (whole EXTH records,
 * `extraCount` of them); padded to 4 bytes.
 */
std::string fixtureExth(const std::string &extra = std::string(), unsigned long extraCount = 0)
{
    std::string cover;
    put32(&cover, 0);
    std::string records = exthRecord(kExthUpdatedTitle, kMobiFixtureTitle) +
                          exthRecord(kExthAuthor, kMobiFixtureAuthor) +
                          exthRecord(kExthIsbn, kMobiFixtureIsbn) +
                          exthRecord(kExthLanguage, kMobiFixtureLanguage) +
                          exthRecord(kExthCoverOffset, cover) + extra;
    std::string out("EXTH");
    const std::size_t padding = (4 - records.size() % 4) % 4;
    put32(&out, static_cast<unsigned long>(12 + records.size() + padding));
    put32(&out, 5 + extraCount);
    return out + records + std::string(padding, '\0');
}

/** What differs between the generated MOBI books. */
struct Record0Options {
    Record0Options()
        : version(6), encryption(0), textLength(0), textRecords(1), firstNonText(2), imageIndex(2),
          fdstIndex(kNotSet), fdstCount(1)
    {
    }

    unsigned long version;
    unsigned long encryption;
    unsigned long textLength;
    unsigned long textRecords;
    unsigned long firstNonText;
    unsigned long imageIndex;
    unsigned long fdstIndex;   ///< KF8 only.
    unsigned long fdstCount;
    std::string exth;          ///< Empty: no EXTH header.
};

/** Record 0: PalmDOC header, MOBI header (264 bytes), EXTH, full name. */
std::string record0(const Record0Options &o)
{
    std::string r;
    put16(&r, 1);                 // no compression
    put16(&r, 0);
    put32(&r, o.textLength);
    put16(&r, o.textRecords);
    put16(&r, kTextRecordBytes);
    put16(&r, o.encryption);
    put16(&r, 0);
    r += "MOBI";
    put32(&r, kMobiHeaderLength);
    put32(&r, 2);                 // mobi type: book
    put32(&r, 65001);             // UTF-8
    put32(&r, 0x12345678UL);      // unique id
    put32(&r, o.version);
    for (int i = 0; i < 10; ++i) {
        put32(&r, kNotSet);       // orth, infl, names, keys, extra 0-5
    }
    put32(&r, o.firstNonText);
    const std::size_t fullNameAt = r.size();
    put32(&r, 0);                 // full name offset, set below
    put32(&r, 0);                 // full name length, set below
    put32(&r, 9);                 // locale: English (the EXTH language wins)
    put32(&r, 0);
    put32(&r, 0);
    put32(&r, o.version);         // minimum reader version
    put32(&r, o.imageIndex);
    put32(&r, 0);                 // huffman record, count
    put32(&r, 0);
    put32(&r, 0);                 // DATP record, count
    put32(&r, 0);
    put32(&r, o.exth.empty() ? 0 : 0x40);
    r += std::string(32, '\0');
    put32(&r, kNotSet);           // unknown6
    put32(&r, kNotSet);           // DRM offset
    put32(&r, 0);                 // DRM count, size, flags
    put32(&r, 0);
    put32(&r, 0);
    r += std::string(8, '\0');
    if (o.version >= 8) {
        put32(&r, o.fdstIndex);
    } else {
        put16(&r, 1);             // first text record
        put16(&r, o.textRecords); // last text record
    }
    put32(&r, o.fdstCount);
    put32(&r, kNotSet);           // FCIS index, count
    put32(&r, 0);
    put32(&r, kNotSet);           // FLIS index, count
    put32(&r, 0);
    put32(&r, 0);
    put32(&r, 0);
    put32(&r, kNotSet);           // SRCS index, count
    put32(&r, 0);
    put32(&r, kNotSet);
    put32(&r, kNotSet);
    put16(&r, 0);
    put16(&r, 0);                 // extra flags: no trailing entries in text records
    for (int i = 0; i < 9; ++i) {
        put32(&r, kNotSet);       // NCX, fragment, skeleton, DATP, guide, unknown 17-20
    }
    r += o.exth;
    set32(&r, fullNameAt, static_cast<unsigned long>(r.size()));
    set32(&r, fullNameAt + 4, static_cast<unsigned long>(std::string(kMobiFixtureTitle).size()));
    r += kMobiFixtureTitle;
    r += std::string(4, '\0');
    return r;
}

/** Cuts `text` into 4 KB records. */
std::vector<std::string> textRecords(const std::string &text)
{
    std::vector<std::string> records;
    for (std::size_t at = 0; at < text.size(); at += kTextRecordBytes) {
        records.push_back(text.substr(at, kTextRecordBytes));
    }
    return records;
}

/** HTML of the MOBI 6 book: two chapters, an image, a `filepos` link, hostile markup. */
std::string mobi6Html()
{
    std::string html = std::string("<html><head><guide><reference type=\"toc\" title=\"Contents\" "
                                   "filepos=0000000000 /></guide></head><body>"
                                   "<h1>Ch\xC6\xB0\xC6\xA1ng m\xE1\xBB\x99t</h1><p>") +
                       kMobiFixtureText +
                       "</p><p><img recindex=\"00001\" /></p>"
                       "<p><a filepos=@@@@@@@@@@>Next</a></p>"
                       "<script>alert(1)</script><p><a href=\"javascript:alert(2)\">bad</a></p>"
                       "<mbp:pagebreak /><h2>Ch\xC6\xB0\xC6\xA1ng hai</h2><p>Second chapter.</p>"
                       "</body></html>";
    const std::size_t target = html.find("<h2>");
    html.replace(html.find("@@@@@@@@@@"), 10, tenDigits(target));
    return html;
}

std::string mobi6Book(const std::vector<std::string> &images, const std::string &exth,
                      unsigned long encryption)
{
    const std::string html = mobi6Html();
    const std::vector<std::string> text = textRecords(html);
    Record0Options options;
    options.encryption = encryption;
    options.textLength = static_cast<unsigned long>(html.size());
    options.textRecords = static_cast<unsigned long>(text.size());
    options.firstNonText = options.textRecords + 1;
    options.imageIndex = options.firstNonText;
    options.exth = exth;
    std::vector<std::string> records(1, record0(options));
    records.insert(records.end(), text.begin(), text.end());
    records.insert(records.end(), images.begin(), images.end());
    return buildPalmDatabase("Fixture_MOBI6", "BOOK", "MOBI", records);
}

} // namespace

std::string buildPalmDatabase(const std::string &name, const std::string &type,
                              const std::string &creator, const std::vector<std::string> &records)
{
    std::string out = name.substr(0, 31);
    out.resize(32, '\0');
    put16(&out, 0);               // attributes
    put16(&out, 0);               // version
    for (int i = 0; i < 6; ++i) {
        put32(&out, 0);           // dates, modification number, app info, sort info
    }
    out += (type + "    ").substr(0, 4);
    out += (creator + "    ").substr(0, 4);
    put32(&out, 0);               // unique id seed
    put32(&out, 0);               // next record list
    put16(&out, static_cast<unsigned long>(records.size()));
    unsigned long offset = static_cast<unsigned long>(out.size() + records.size() * 8 + 2);
    for (std::size_t i = 0; i < records.size(); ++i) {
        put32(&out, offset);
        put32(&out, static_cast<unsigned long>(i * 2));   // attributes 0, unique id
        offset += static_cast<unsigned long>(records[i].size());
    }
    put16(&out, 0);               // the customary two-byte gap
    for (std::size_t i = 0; i < records.size(); ++i) {
        out += records[i];
    }
    return out;
}

std::string mobi6Fixture(const std::string &image, bool encrypted)
{
    return mobi6Book(std::vector<std::string>(1, image), fixtureExth(), encrypted ? 2 : 0);
}

/** The KF8 book; `fdstSections` other than 3 makes the FDST record disagree with the header. */
std::string kf8Book(const std::string &image, unsigned long fdstSections)
{
    const std::string html = std::string(
        "<?xml version=\"1.0\" encoding=\"utf-8\"?><html xmlns=\"http://www.w3.org/1999/xhtml\">"
        "<head><title>KF8</title><link href=\"kindle:flow:0001?mime=text/css\" rel=\"stylesheet\" "
        "type=\"text/css\"/></head><body><h1>Ch\xC6\xB0\xC6\xA1ng m\xE1\xBB\x99t</h1><p class=\"t\">") +
        kMobiFixtureText +
        "</p><p><img src=\"kindle:embed:0001?mime=image/jpeg\" alt=\"cover\"/></p>"
        "<script>alert(1)</script><p><a href=\"javascript:alert(2)\">bad</a></p></body></html>";
    const std::string css = "p.t { text-indent: 1em; } h1 { text-align: center; }";
    // A third flow that no link names: libmobi cannot type it, so it is not unpacked.
    const std::string orphan = "<svg xmlns=\"http://www.w3.org/2000/svg\"/>";
    const std::vector<std::string> text = textRecords(html + css + orphan);

    Record0Options options;
    options.version = 8;
    options.textLength = static_cast<unsigned long>(html.size() + css.size() + orphan.size());
    options.textRecords = static_cast<unsigned long>(text.size());
    options.firstNonText = options.textRecords + 1;
    options.imageIndex = options.firstNonText;
    options.fdstIndex = options.imageIndex + 1;
    options.fdstCount = 3;
    options.exth = fixtureExth();

    std::string fdst("FDST");
    put32(&fdst, 12);
    put32(&fdst, fdstSections);
    put32(&fdst, 0);
    put32(&fdst, static_cast<unsigned long>(html.size()));
    put32(&fdst, static_cast<unsigned long>(html.size()));
    put32(&fdst, static_cast<unsigned long>(html.size() + css.size()));
    put32(&fdst, static_cast<unsigned long>(html.size() + css.size()));
    put32(&fdst, static_cast<unsigned long>(html.size() + css.size() + orphan.size()));

    std::vector<std::string> records(1, record0(options));
    records.insert(records.end(), text.begin(), text.end());
    records.push_back(image);
    records.push_back(fdst);
    return buildPalmDatabase("Fixture_KF8", "BOOK", "MOBI", records);
}

std::string kf8Fixture(const std::string &image)
{
    return kf8Book(image, 3);
}

std::string corruptFdstFixture(const std::string &image)
{
    return kf8Book(image, 4);
}

std::string brokenHybridFixture(const std::string &image)
{
    // Records: 0 header, 1 text, 2 image, 3 "BOUNDARY", 4 a one-byte "KF8 record 0". The EXTH
    // value is the boundary record number plus one, so libmobi parses record 4 as the KF8 header.
    std::vector<std::string> records(1, image);
    records.push_back("BOUNDARY");
    records.push_back("x");
    std::string boundary;
    put32(&boundary, 4);
    return mobi6Book(records, fixtureExth(exthRecord(kExthKf8Boundary, boundary), 1), 0);
}

std::string oversizedTextRecordsFixture()
{
    // 600 text records of a declared 65,535 bytes each (about 39 MB of text once decoded),
    // although each record holds one byte and the declared text length is small.
    Record0Options options;
    options.textLength = 600;
    options.textRecords = 600;
    options.firstNonText = 601;
    options.imageIndex = kNotSet;
    std::string r0 = record0(options);
    r0[10] = '\xFF';
    r0[11] = '\xFF';
    std::vector<std::string> records(1, r0);
    records.insert(records.end(), 600, std::string("a"));
    return buildPalmDatabase("Fixture_Oversized", "BOOK", "MOBI", records);
}

std::string palmDocFixture(const std::string &name, const std::string &text)
{
    const std::vector<std::string> chunks = textRecords(text);
    std::string header;
    put16(&header, 1);            // no compression
    put16(&header, 0);
    put32(&header, static_cast<unsigned long>(text.size()));
    put16(&header, static_cast<unsigned long>(chunks.size()));
    put16(&header, kTextRecordBytes);
    put32(&header, 0);            // current position (PalmDOC), no encryption field in use
    std::vector<std::string> records(1, header);
    records.insert(records.end(), chunks.begin(), chunks.end());
    return buildPalmDatabase(name, "TEXt", "REAd", records);
}

std::string nonBookPalmFixture()
{
    std::vector<std::string> records;
    records.push_back("Shopping list\nmilk\n");
    records.push_back("Phone 555-0100\n");
    return buildPalmDatabase("MemoDB", "DATA", "memo", records);
}

std::string truncatedHeaderFixture()
{
    return mobi6Fixture("\xFF\xD8\xFF\xE0 not a real JPEG").substr(0, 60);
}

std::string hugeRecordCountFixture()
{
    std::string book = mobi6Fixture("\xFF\xD8\xFF\xE0 not a real JPEG");
    book[76] = '\xFF';
    book[77] = '\xFF';
    return book;
}

std::string backwardOffsetsFixture()
{
    std::string book = mobi6Fixture("\xFF\xD8\xFF\xE0 not a real JPEG");
    // Record 1 starts one byte before record 0: a backwards step.
    set32(&book, 86, get32(book, 78) - 1);
    return book;
}

std::string badExthLengthFixture(const std::string &image)
{
    std::string exth = fixtureExth();
    set32(&exth, 4, 0x7FFFFFF0UL);
    return mobi6Book(std::vector<std::string>(1, image), exth, 0);
}

std::string badExthRecordFixture(const std::string &image)
{
    std::string exth = fixtureExth();
    set32(&exth, 16, 0xFFFFFFF0UL);   // length of the first record
    return mobi6Book(std::vector<std::string>(1, image), exth, 0);
}

std::string manyImagesFixture(std::size_t count)
{
    std::vector<std::string> images;
    for (std::size_t i = 0; i < count; ++i) {
        images.push_back(std::string("\xFF\xD8\xFF\xE0", 4) + tenDigits(i));
    }
    return mobi6Book(images, fixtureExth(), 0);
}

std::string hugeTextFixture()
{
    std::string book = mobi6Fixture("\xFF\xD8\xFF\xE0 not a real JPEG");
    set32(&book, get32(book, 78) + 4, 1024UL * 1024UL * 1024UL);   // record 0: text length
    return book;
}

} // namespace core
} // namespace berryreader
