#include "epubsamples.h"

#include <QtCore/QBuffer>
#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtGui/QImage>

#include "core/zipfixture.h"

using namespace berryreader::core;

/** A gradient image encoded as `format` ("PNG" or "JPEG"); empty when the encoder is missing. */
std::string drawnImage(const char *format, int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < width; ++x) {
            line[x] = qRgb((x * 255) / width, (y * 255) / height, 128);
        }
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, format)) {
        return std::string();
    }
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

namespace {

const char *const kXhtmlType = "application/xhtml+xml";

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

/** Text characters of a UTF-8 string, as the self-test expects TextCounter to count them. */
unsigned long characters(const std::string &text)
{
    return static_cast<unsigned long>(QString::fromUtf8(text.c_str()).length());
}


ZipFixtureEntry stored(const std::string &name, const std::string &content)
{
    ZipFixtureEntry entry(name, content);
    entry.deflate = false;
    return entry;
}

std::string container(const std::string &opfPath)
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
           "<rootfiles><rootfile full-path=\"" + opfPath +
           "\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>\n";
}

/** A chapter whose counted text is exactly the heading plus the body text. */
std::string chapter(const std::string &heading, const std::string &body)
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>" + heading +
           "</title></head><body><h1>" + heading + "</h1>" + body + "</body></html>\n";
}

std::string opf(const std::string &version, const std::string &metadata,
                const std::string &manifest, const std::string &spine,
                const std::string &tail = std::string())
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"" + version +
           "\" unique-identifier=\"id\"><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\""
           " xmlns:opf=\"http://www.idpf.org/2007/opf\">" + metadata + "</metadata><manifest>" +
           manifest + "</manifest>" + spine + tail + "</package>\n";
}

std::string item(const std::string &id, const std::string &href, const std::string &type,
                 const std::string &properties = std::string())
{
    return "<item id=\"" + id + "\" href=\"" + href + "\" media-type=\"" + type + "\"" +
           (properties.empty() ? std::string() : " properties=\"" + properties + "\"") + "/>";
}

std::string ncx(const std::string &points)
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<!DOCTYPE ncx PUBLIC \"-//NISO//DTD ncx 2005-1//EN\" "
           "\"http://www.daisy.org/z3986/2005/ncx-2005-1.dtd\">\n"
           "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">"
           "<head/><docTitle><text>t</text></docTitle><navMap>" + points + "</navMap></ncx>\n";
}

std::string navPoint(int order, const std::string &label, const std::string &src,
                     const std::string &children = std::string())
{
    const std::string n = QString::number(order).toLatin1().constData();
    return "<navPoint id=\"n" + n + "\" playOrder=\"" + n + "\"><navLabel><text>" + label +
           "</text></navLabel><content src=\"" + src + "\"/>" + children + "</navPoint>";
}

/** 1. EPUB 2 with a nested NCX, two authors, an ISBN, a PNG cover and counted text. */
EpubSample epub2Ncx()
{
    EpubSample s;
    s.name = "epub2-ncx";
    s.title = "Sample One";
    s.author = "First Author, Second Author";
    s.language = "en";
    s.isbn = "9780306406157";
    s.spine = 3;
    s.toc = 3;
    s.firstTocTitle = "Part One";
    s.hasCover = true;
    const std::string a(100, 'a');
    const std::string b(50, 'b');
    s.charCounts.push_back(11 + 100);
    s.charCounts.push_back(11 + 50);
    s.charCounts.push_back(13 + 7 + 3);
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("OEBPS/content.opf")));
    files.push_back(ZipFixtureEntry("OEBPS/content.opf", opf("2.0",
        "<dc:title>Sample One</dc:title><dc:creator opf:role=\"aut\">First Author</dc:creator>"
        "<dc:creator>Second Author</dc:creator><dc:language>en</dc:language>"
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000011</dc:identifier>"
        "<dc:identifier opf:scheme=\"ISBN\">urn:isbn:978-0-306-40615-7</dc:identifier>"
        "<meta name=\"cover\" content=\"cover\"/>",
        item("ncx", "toc.ncx", "application/x-dtbncx+xml") + item("c1", "c1.xhtml", kXhtmlType) +
        item("c2", "c2.xhtml", kXhtmlType) + item("c3", "c3.xhtml", kXhtmlType) +
        item("cover", "images/cover.png", "image/png"),
        "<spine toc=\"ncx\"><itemref idref=\"c1\"/><itemref idref=\"c2\"/><itemref idref=\"c3\"/></spine>")));
    files.push_back(ZipFixtureEntry("OEBPS/toc.ncx", ncx(
        navPoint(1, "Part One", "c1.xhtml", navPoint(2, "Chapter Two", "c2.xhtml")) +
        navPoint(3, "Chapter Three", "c3.xhtml#end"))));
    files.push_back(ZipFixtureEntry("OEBPS/c1.xhtml", chapter("Chapter One", "<p>" + a + "</p>")));
    files.push_back(ZipFixtureEntry("OEBPS/c2.xhtml", chapter("Chapter Two", "<p>" + b + "</p>")));
    files.push_back(ZipFixtureEntry("OEBPS/c3.xhtml", chapter("Chapter Three",
        "<p>one&nbsp;two</p><script>var q = '<p>zzz</p>';</script><!-- hidden --><p id=\"end\">end</p>")));
    files.push_back(ZipFixtureEntry("OEBPS/images/cover.png", drawnImage("PNG", 300, 450)));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 2. EPUB 3 with Vietnamese text, nested nav (and a landmarks nav), a large JPEG cover. */
EpubSample epub3Vietnamese()
{
    EpubSample s;
    s.name = "epub3-vi";
    s.title = utf8(QString::fromUtf8("Truyện thử nghiệm"));
    s.author = utf8(QString::fromUtf8("Nguyễn Văn Thử"));
    s.language = "vi";
    s.isbn = "9780306406157";
    s.spine = 2;
    s.toc = 3;
    s.firstTocTitle = utf8(QString::fromUtf8("Chương một"));
    s.hasCover = true;
    s.maxCoverEdge = 1024;
    const std::string body1 = utf8(QString::fromUtf8("<p>Đoạn văn thử viết riêng cho BerryReader: tiếng Việt có dấu.</p>"));
    const std::string text1 = utf8(QString::fromUtf8("Đoạn văn thử viết riêng cho BerryReader: tiếng Việt có dấu."));
    const std::string head1 = utf8(QString::fromUtf8("Chương một"));
    const std::string head2 = utf8(QString::fromUtf8("Chương hai"));
    s.charCounts.push_back(characters(head1) + characters(text1));
    s.charCounts.push_back(characters(head2) + 3);
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("EPUB/package.opf")));
    files.push_back(ZipFixtureEntry("EPUB/package.opf", opf("3.0",
        "<dc:identifier id=\"id\">urn:uuid:00000000-0000-4000-8000-000000000012</dc:identifier>"
        "<dc:identifier>978-0-306-40615-7</dc:identifier>" +
        utf8(QString::fromUtf8("<dc:title>Truyện thử nghiệm</dc:title><dc:creator>Nguyễn Văn Thử</dc:creator>")) +
        "<dc:language>vi</dc:language><meta property=\"dcterms:modified\">2026-11-30T00:00:00Z</meta>",
        item("nav", "nav.xhtml", kXhtmlType, "nav") + item("c1", "text/c1.xhtml", kXhtmlType) +
        item("c2", "text/c2.xhtml", kXhtmlType) +
        item("cover", "images/cover.jpg", "image/jpeg", "cover-image"),
        "<spine><itemref idref=\"c1\"/><itemref idref=\"c2\"/></spine>")));
    files.push_back(ZipFixtureEntry("EPUB/nav.xhtml", utf8(QString::fromUtf8(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<html xmlns=\"http://www.w3.org/1999/xhtml\" "
        "xmlns:epub=\"http://www.idpf.org/2007/ops\"><head><title>Nav</title></head><body>"
        "<nav epub:type=\"toc\"><ol><li><a href=\"text/c1.xhtml\">Chương một</a><ol>"
        "<li><a href=\"text/c1.xhtml#m1\">Mục 1.1</a></li></ol></li>"
        "<li><a href=\"text/c2.xhtml\"><span>Chương</span> hai</a></li></ol></nav>"
        "<nav epub:type=\"landmarks\"><ol><li><a href=\"text/c1.xhtml\">Start</a></li></ol></nav>"
        "</body></html>\n"))));
    files.push_back(ZipFixtureEntry("EPUB/text/c1.xhtml", chapter(head1, body1)));
    files.push_back(ZipFixtureEntry("EPUB/text/c2.xhtml", chapter(head2, "<p>abc</p>")));
    files.push_back(ZipFixtureEntry("EPUB/images/cover.jpg", drawnImage("JPEG", 1600, 2400)));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 3. EPUB 2 without NCX or nav: the book is readable, the table of contents is empty. */
EpubSample noToc()
{
    EpubSample s;
    s.name = "no-toc";
    s.title = "No Table Of Contents";
    s.author = "Test Author";
    s.language = "en";
    s.spine = 2;
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("content.opf")));
    files.push_back(ZipFixtureEntry("content.opf", opf("2.0",
        "<dc:title>No Table Of Contents</dc:title><dc:creator>Test Author</dc:creator>"
        "<dc:language>en</dc:language>",
        item("c1", "a.xhtml", kXhtmlType) + item("c2", "b.xhtml", kXhtmlType),
        "<spine><itemref idref=\"c1\"/><itemref idref=\"c2\"/></spine>")));
    files.push_back(ZipFixtureEntry("a.xhtml", chapter("A", "<p>first</p>")));
    files.push_back(ZipFixtureEntry("b.xhtml", chapter("B", "<p>second</p>")));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 4. No title, author or language: the title falls back to the file name. */
EpubSample bareMetadata()
{
    EpubSample s;
    s.name = "bare_metadata";
    s.title = "bare metadata";
    s.spine = 1;
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("content.opf")));
    files.push_back(ZipFixtureEntry("content.opf", opf("2.0", "",
        item("c1", "only.xhtml", kXhtmlType), "<spine><itemref idref=\"c1\"/></spine>")));
    files.push_back(ZipFixtureEntry("only.xhtml", chapter("Only", "<p>text</p>")));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 5. Percent-encoded links, a space and Vietnamese letters in file names, "../" in the nav. */
EpubSample percentNames()
{
    EpubSample s;
    s.name = "percent-names";
    s.title = "Links And Names";
    s.language = "en";
    s.spine = 2;
    s.toc = 2;
    s.firstTocTitle = "One Two";
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("OEBPS/content.opf")));
    files.push_back(ZipFixtureEntry("OEBPS/content.opf", opf("3.0",
        "<dc:title>Links And Names</dc:title><dc:language>en</dc:language>",
        item("nav", "text/nav.xhtml", kXhtmlType, "nav") +
        item("c1", "ch/One%20Two.xhtml", kXhtmlType) +
        item("c2", "ch/%C4%90%E1%BA%A7u.xhtml", kXhtmlType),
        "<spine><itemref idref=\"c1\"/><itemref idref=\"c2\"/></spine>")));
    files.push_back(ZipFixtureEntry("OEBPS/text/nav.xhtml",
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<html xmlns=\"http://www.w3.org/1999/xhtml\" "
        "xmlns:epub=\"http://www.idpf.org/2007/ops\"><head><title>n</title></head><body>"
        "<nav epub:type=\"toc\"><ol><li><a href=\"../ch/One%20Two.xhtml\">One Two</a></li>"
        "<li><a href=\"../ch/%C4%90%E1%BA%A7u.xhtml\">Second</a></li></ol></nav></body></html>\n"));
    files.push_back(ZipFixtureEntry("OEBPS/ch/One Two.xhtml", chapter("One", "<p>1</p>")));
    files.push_back(ZipFixtureEntry(utf8(QString::fromUtf8("OEBPS/ch/Đầu.xhtml")),
                                    chapter("Two", "<p>2</p>")));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 6. Missing file, image, remote link and unknown id in the spine; remote cover. */
EpubSample brokenLinks()
{
    EpubSample s;
    s.name = "broken-links";
    s.title = "Broken Links";
    s.spine = 1;
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("content.opf")));
    files.push_back(ZipFixtureEntry("content.opf", opf("3.0",
        "<dc:title>Broken Links</dc:title>",
        item("gone", "missing.xhtml", kXhtmlType) + item("img", "a.png", "image/png") +
        item("web", "http://example.com/x.xhtml", kXhtmlType) +
        item("up", "../../outside.xhtml", kXhtmlType) +
        item("cov", "http://example.com/cover.jpg", "image/jpeg", "cover-image") +
        item("c1", "good.xhtml", kXhtmlType),
        "<spine><itemref idref=\"gone\"/><itemref idref=\"img\"/><itemref idref=\"web\"/>"
        "<itemref idref=\"up\"/><itemref idref=\"ghost\"/><itemref idref=\"c1\"/></spine>")));
    files.push_back(ZipFixtureEntry("a.png", drawnImage("PNG", 8, 8)));
    files.push_back(ZipFixtureEntry("good.xhtml", chapter("Good", "<p>fine</p>")));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 7. The declared cover is not an image: the book still imports without a cover. */
EpubSample badCover()
{
    EpubSample s;
    s.name = "bad-cover";
    s.title = "Bad Cover";
    s.spine = 1;
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("content.opf")));
    files.push_back(ZipFixtureEntry("content.opf", opf("2.0",
        "<dc:title>Bad Cover</dc:title><meta name=\"cover\" content=\"cov\"/>",
        item("c1", "c.xhtml", kXhtmlType) + item("cov", "cover.jpg", "image/jpeg"),
        "<spine><itemref idref=\"c1\"/></spine>")));
    files.push_back(ZipFixtureEntry("c.xhtml", chapter("C", "<p>text</p>")));
    files.push_back(ZipFixtureEntry("cover.jpg", "this is not an image"));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 8. An OPF whose DOCTYPE declares nested entities ("billion laughs"): refused, not expanded. */
EpubSample entityBomb()
{
    EpubSample s;
    s.name = "entity-bomb";
    s.expectedError = kParseErrorInvalid;
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("content.opf")));
    files.push_back(ZipFixtureEntry("content.opf",
        "<?xml version=\"1.0\"?>\n<!DOCTYPE package [<!ENTITY a \"aaaaaaaaaa\">"
        "<!ENTITY b \"&a;&a;&a;&a;&a;&a;&a;&a;&a;&a;\"><!ENTITY c \"&b;&b;&b;&b;&b;&b;&b;&b;\">]>\n"
        "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\"><metadata "
        "xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>&c;</dc:title></metadata>"
        "<manifest><item id=\"c1\" href=\"c.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
        "<spine><itemref idref=\"c1\"/></spine></package>\n"));
    files.push_back(ZipFixtureEntry("c.xhtml", chapter("C", "<p>x</p>")));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 9. A valid package whose reading order is empty: no readable content. */
EpubSample emptySpine()
{
    EpubSample s;
    s.name = "empty-spine";
    s.expectedError = kParseErrorNoContent;
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("content.opf")));
    files.push_back(ZipFixtureEntry("content.opf", opf("2.0", "<dc:title>Empty</dc:title>",
        item("c1", "c.xhtml", kXhtmlType), "<spine></spine>")));
    files.push_back(ZipFixtureEntry("c.xhtml", chapter("C", "<p>x</p>")));
    s.bytes = buildZipFixture(files);
    return s;
}

/** 10. An unescaped '&' after the spine (a common real-world slip): what was read is kept. */
EpubSample lateXmlError()
{
    EpubSample s;
    s.name = "late-xml-error";
    s.title = "Late Error";
    s.spine = 1;
    std::vector<ZipFixtureEntry> files;
    files.push_back(stored("mimetype", "application/epub+zip"));
    files.push_back(ZipFixtureEntry("META-INF/container.xml", container("content.opf")));
    files.push_back(ZipFixtureEntry("content.opf", opf("2.0", "<dc:title>Late Error</dc:title>",
        item("c1", "c.xhtml", kXhtmlType), "<spine><itemref idref=\"c1\"/></spine>",
        "<guide><reference type=\"text\" title=\"Tom & Jerry\" href=\"c.xhtml\"/></guide>")));
    files.push_back(ZipFixtureEntry("c.xhtml", chapter("C", "<p>text</p>")));
    s.bytes = buildZipFixture(files);
    return s;
}

} // namespace

std::vector<EpubSample> epubSamples()
{
    std::vector<EpubSample> samples;
    samples.push_back(epub2Ncx());
    samples.push_back(epub3Vietnamese());
    samples.push_back(noToc());
    samples.push_back(bareMetadata());
    samples.push_back(percentNames());
    samples.push_back(brokenLinks());
    samples.push_back(badCover());
    samples.push_back(entityBomb());
    samples.push_back(emptySpine());
    samples.push_back(lateXmlError());
    return samples;
}
