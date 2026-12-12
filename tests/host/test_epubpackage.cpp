#include "doctest.h"

#include <set>
#include <string>

#include "core/bookmodel.h"
#include "core/epubpackage.h"
#include "core/zippolicy.h"

using namespace berryreader::core;

namespace {

OpfItem item(const std::string &id, const std::string &href, const std::string &type,
             const std::string &properties = std::string())
{
    OpfItem value;
    value.id = id;
    value.href = href;
    value.mediaType = type;
    value.properties = properties;
    return value;
}

const char *const kXhtml = "application/xhtml+xml";

/** A small valid EPUB 2 style package with two chapters. */
PackageInput basicInput()
{
    PackageInput input;
    input.opfPath = "OEBPS/content.opf";
    input.fileName = "Some_Book.epub";
    input.opf.titles.push_back("The Title");
    input.opf.creators.push_back("An Author");
    input.opf.languages.push_back("en");
    input.opf.manifest.push_back(item("c1", "ch1.xhtml", kXhtml));
    input.opf.manifest.push_back(item("c2", "text/ch2.xhtml", kXhtml));
    input.opf.spineIdrefs.push_back("c1");
    input.opf.spineIdrefs.push_back("c2");
    return input;
}

NavEntry nav(int level, const std::string &title, const std::string &href)
{
    NavEntry entry;
    entry.level = level;
    entry.title = title;
    entry.href = href;
    return entry;
}

} // namespace

TEST_CASE("resolveHref resolves relative links against the document folder")
{
    std::string path, fragment;
    CHECK(resolveHref("OEBPS/content.opf", "ch1.xhtml", &path, &fragment));
    CHECK(path == "OEBPS/ch1.xhtml");
    CHECK(fragment.empty());
    CHECK(resolveHref("content.opf", "ch1.xhtml", &path, 0));
    CHECK(path == "ch1.xhtml");
    CHECK(resolveHref("OEBPS/text/nav.xhtml", "../images/a.png", &path, 0));
    CHECK(path == "OEBPS/images/a.png");
    CHECK(resolveHref("OEBPS/a.opf", "./x//y/./z.xhtml", &path, 0));
    CHECK(path == "OEBPS/x/y/z.xhtml");
}

TEST_CASE("resolveHref decodes percent escapes and splits the fragment and query")
{
    std::string path, fragment;
    CHECK(resolveHref("a/b.opf", "Ch%201%C3%A9.xhtml?x=1#sec%202", &path, &fragment));
    CHECK(path == "a/Ch 1\xC3\xA9.xhtml");
    CHECK(fragment == "sec 2");
    // A '%' without two hex digits stays literal.
    CHECK(resolveHref("a.opf", "100%.xhtml", &path, 0));
    CHECK(path == "100%.xhtml");
    CHECK(resolveHref("a.opf", "x.xhtml#", &path, &fragment));
    CHECK(fragment.empty());
}

TEST_CASE("resolveHref refuses unsafe, remote and empty links")
{
    std::string path;
    CHECK_FALSE(resolveHref("a/b.opf", "", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "#only-a-fragment", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "../../evil.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "x/../../../evil.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "..%2F..%2Fevil.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "/etc/passwd", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "//host/x.png", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "http://example.com/x.png", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "HTTPS://example.com/x.png", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "file:///etc/passwd", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "javascript:alert(1)", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "C:/x.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "x\\y.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "x%5Cy.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "x%00y.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", "folder/", &path, 0));
    CHECK_FALSE(resolveHref("a/b.opf", ".", &path, 0));
}

TEST_CASE("resolveHref refuses schemes and unsafe bytes hidden by percent escapes")
{
    std::string path, fragment;
    // An escaped ':' climbs back to the package root and would be a scheme there.
    CHECK_FALSE(resolveHref("OEBPS/text/ch1.xhtml", "../..%2Fjavascript%3Aalert(1)", &path, 0));
    CHECK_FALSE(resolveHref("OEBPS/text/ch1.xhtml", "..%2F..%2Fjavascript%3Aalert(1)", &path, 0));
    CHECK_FALSE(resolveHref("OEBPS/text/ch1.xhtml", "../../javascript%3aalert(1)", &path, 0));
    CHECK_FALSE(resolveHref("OEBPS/text/ch1.xhtml", "../../JaVaScRiPt%3Aalert(1)", &path, 0));
    CHECK_FALSE(resolveHref("OEBPS/text/ch1.xhtml", "../..%2Ffile%3A%2F%2F%2Fetc%2Fpasswd", &path, 0));
    CHECK_FALSE(resolveHref("OEBPS/text/ch1.xhtml", "../../local%3A%2F%2F%2Fx", &path, 0));
    CHECK_FALSE(resolveHref("OEBPS/text/ch1.xhtml", "../../data%3Atext%2Fhtml,x", &path, 0));
    CHECK_FALSE(resolveHref("a.opf", "javascript%3Aalert(1)", &path, 0));
    // A ':' deeper in the path is refused too (never a valid archive name).
    CHECK_FALSE(resolveHref("a.opf", "x/javascript%3Aalert(1)", &path, 0));
    // Control characters (a tab or a new line inside a scheme name) and backslashes.
    CHECK_FALSE(resolveHref("a.opf", "java%09script%3Aalert(1)", &path, 0));
    CHECK_FALSE(resolveHref("a.opf", "x%09y.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a.opf", "x%0Ay.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a.opf", "x%7Fy.xhtml", &path, 0));
    CHECK_FALSE(resolveHref("a.opf", "..%5C..%5Cx.xhtml", &path, 0));
    // Decoded once only: "%253A" becomes the three literal characters "%3A", which no URL
    // parser reads as a ':' again, so the result is an ordinary (missing) file name.
    CHECK(resolveHref("OEBPS/text/ch1.xhtml", "../../javascript%253Aalert(1)", &path, &fragment));
    CHECK(path == "javascript%3Aalert(1)");
    CHECK(path.find(':') == std::string::npos);
}

TEST_CASE("folderOf returns the folder part")
{
    CHECK(folderOf("a/b/c.opf") == "a/b");
    CHECK(folderOf("c.opf") == "");
    CHECK(folderOf("") == "");
}

TEST_CASE("cleanText removes control characters, collapses space and cuts on a character boundary")
{
    CHECK(cleanText("  Hello \t\n  World \r\n", 100) == "Hello World");
    CHECK(cleanText(std::string("a\0b", 3), 100) == "a b");
    CHECK(cleanText("", 10).empty());
    CHECK(cleanText(" \n ", 10).empty());
    CHECK(cleanText("abcdef", 3) == "abc");
    // "Việt" in UTF-8: the cut at 3 bytes would split U+1EC7 (3 bytes starting at byte 2).
    const std::string viet = "Vi\xE1\xBB\x87t";
    CHECK(cleanText(viet, 4) == "Vi");
    CHECK(cleanText(viet, 5) == "Vi\xE1\xBB\x87");
    CHECK(cleanText("ab cd", 3) == "ab");
}

TEST_CASE("normalizeIsbn accepts valid ISBN-10 and ISBN-13 in common spellings")
{
    CHECK(normalizeIsbn("urn:isbn:978-0-306-40615-7") == "9780306406157");
    CHECK(normalizeIsbn("ISBN 0306406152") == "0306406152");
    CHECK(normalizeIsbn("isbn:0-306-40615-2") == "0306406152");
    CHECK(normalizeIsbn("0-8044-2957-X") == "080442957X");
    CHECK(normalizeIsbn("0-8044-2957-x") == "080442957X");
    CHECK(normalizeIsbn("9791090636071") == "9791090636071");
}

TEST_CASE("normalizeIsbn refuses bad check digits, other identifiers and odd lengths")
{
    CHECK(normalizeIsbn("978-0-306-40615-8").empty());
    CHECK(normalizeIsbn("0306406153").empty());
    CHECK(normalizeIsbn("urn:uuid:00000000-0000-4000-8000-000000000002").empty());
    CHECK(normalizeIsbn("1234567890123").empty());          // 13 digits, no 978/979 prefix
    CHECK(normalizeIsbn("12345").empty());
    CHECK(normalizeIsbn("").empty());
    CHECK(normalizeIsbn("03064X6152").empty());              // X inside an ISBN-10
    CHECK(normalizeIsbn("97803064A6157").empty());           // letter inside an ISBN-13
}

TEST_CASE("language tags are checked loosely")
{
    CHECK(isValidLanguageTag("vi"));
    CHECK(isValidLanguageTag("en-US"));
    CHECK(isValidLanguageTag("zh-Hant-TW"));
    CHECK_FALSE(isValidLanguageTag(""));
    CHECK_FALSE(isValidLanguageTag("1en"));
    CHECK_FALSE(isValidLanguageTag("en_US"));
    CHECK_FALSE(isValidLanguageTag("en us"));
    CHECK_FALSE(isValidLanguageTag(std::string(36, 'a')));
}

TEST_CASE("a title can be made from a file name")
{
    CHECK(titleFromFileName("Some_Book.epub") == "Some Book");
    CHECK(titleFromFileName("Truyen Kieu.EPUB") == "Truyen Kieu");
    CHECK(titleFromFileName("noextension") == "noextension");
    CHECK(titleFromFileName(".epub") == ".epub");
    CHECK(titleFromFileName("").empty());
}

TEST_CASE("document and cover media types")
{
    CHECK(isDocumentItem("application/xhtml+xml", "a.xhtml"));
    CHECK(isDocumentItem("TEXT/HTML", "a.html"));
    CHECK(isDocumentItem("text/x-oeb1-document", "a.html"));
    CHECK(isDocumentItem("", "a.XHTML"));
    CHECK(isDocumentItem("", "a.htm"));
    CHECK_FALSE(isDocumentItem("", "a.png"));
    CHECK_FALSE(isDocumentItem("", "noextension"));
    CHECK_FALSE(isDocumentItem("image/svg+xml", "a.svg"));

    CHECK(coverMediaType("image/jpeg", "c.jpg") == "image/jpeg");
    CHECK(coverMediaType("image/jpg", "c.jpg") == "image/jpeg");
    CHECK(coverMediaType("IMAGE/PNG", "c.png") == "image/png");
    CHECK(coverMediaType("image/gif", "c.gif") == "image/gif");
    CHECK(coverMediaType("", "dir.v2/c.JPEG") == "image/jpeg");
    CHECK(coverMediaType("", "c.png") == "image/png");
    CHECK(coverMediaType("", "c.gif") == "image/gif");
    CHECK(coverMediaType("", "dir.v2/cover").empty());
    CHECK(coverMediaType("image/svg+xml", "c.svg").empty());
    CHECK(coverMediaType("", "c.bmp").empty());
}

TEST_CASE("navigation document and NCX paths come from the manifest")
{
    OpfPackage opf;
    opf.manifest.push_back(item("ncx", "toc.ncx", "application/x-dtbncx+xml"));
    opf.manifest.push_back(item("nav", "nav%20doc.xhtml", kXhtml, "scripted nav"));
    CHECK(navDocumentPath(opf, "OEBPS/c.opf") == "OEBPS/nav doc.xhtml");
    CHECK(ncxDocumentPath(opf, "OEBPS/c.opf") == "OEBPS/toc.ncx");

    opf.spineTocId = "ncx2";
    opf.manifest.push_back(item("ncx2", "other.ncx", "text/xml"));
    CHECK(ncxDocumentPath(opf, "OEBPS/c.opf") == "OEBPS/other.ncx");

    OpfPackage empty;
    CHECK(navDocumentPath(empty, "c.opf").empty());
    CHECK(ncxDocumentPath(empty, "c.opf").empty());

    OpfPackage unsafe;
    unsafe.manifest.push_back(item("nav", "../../x.xhtml", kXhtml, "nav"));
    unsafe.manifest.push_back(item("n", "http://x/t.ncx", "application/x-dtbncx+xml"));
    CHECK(navDocumentPath(unsafe, "c.opf").empty());
    CHECK(ncxDocumentPath(unsafe, "c.opf").empty());
}

TEST_CASE("a complete package gives metadata, spine, toc and cover")
{
    PackageInput input = basicInput();
    input.opf.creators.push_back("Second Author");
    input.opf.identifiers.push_back("urn:uuid:00000000-0000-4000-8000-000000000002");
    input.opf.identifiers.push_back("urn:isbn:9780306406157");
    input.opf.manifest.push_back(item("cov", "images/cover.png", "image/png", "cover-image"));
    input.tocPath = "OEBPS/nav.xhtml";
    input.toc.push_back(nav(0, "Chapter One", "ch1.xhtml"));
    input.toc.push_back(nav(1, "Section", "ch1.xhtml#s1"));
    input.toc.push_back(nav(0, "Chapter Two", "text/ch2.xhtml"));

    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    CHECK(model.metadata.title == "The Title");
    CHECK(model.metadata.author == "An Author, Second Author");
    CHECK(model.metadata.language == "en");
    CHECK(model.metadata.isbn == "9780306406157");
    REQUIRE(model.spine.size() == 2);
    CHECK(model.spine[0].href == "OEBPS/ch1.xhtml");
    CHECK(model.spine[0].title == "Chapter One");
    CHECK(model.spine[0].charCount == 0);
    CHECK(model.spine[1].href == "OEBPS/text/ch2.xhtml");
    CHECK(model.spine[1].title == "Chapter Two");
    REQUIRE(model.toc.size() == 3);
    CHECK(model.toc[1].level == 1);
    CHECK(model.toc[1].href == "OEBPS/ch1.xhtml");
    CHECK(model.toc[1].fragment == "s1");
    CHECK(model.cover.href == "OEBPS/images/cover.png");
    CHECK(model.cover.mediaType == "image/png");
}

TEST_CASE("missing fields degrade instead of failing")
{
    PackageInput input;
    input.opfPath = "content.opf";
    input.fileName = "My_Old_Book.epub";
    input.opf.manifest.push_back(item("c1", "a.xhtml", kXhtml));
    input.opf.spineIdrefs.push_back("c1");

    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    CHECK(model.metadata.title == "My Old Book");
    CHECK(model.metadata.author.empty());
    CHECK(model.metadata.language.empty());
    CHECK(model.metadata.isbn.empty());
    CHECK(model.toc.empty());
    CHECK(model.cover.href.empty());
    CHECK(model.spine.size() == 1);
    CHECK_FALSE(model.warnings.empty());

    // No title and no usable file name: the title stays empty, the book is still readable.
    input.fileName.clear();
    CHECK(buildBookModel(input, &model) == kParseOk);
    CHECK(model.metadata.title.empty());
}

TEST_CASE("blank and invalid metadata values are skipped in favour of the next one")
{
    PackageInput input = basicInput();
    input.opf.titles.clear();
    input.opf.titles.push_back("   ");
    input.opf.titles.push_back("Second Title");
    input.opf.creators.clear();
    input.opf.creators.push_back("");
    input.opf.creators.push_back("  Real\n Author ");
    input.opf.languages.clear();
    input.opf.languages.push_back("not a tag");
    input.opf.languages.push_back("vi");

    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    CHECK(model.metadata.title == "Second Title");
    CHECK(model.metadata.author == "Real Author");
    CHECK(model.metadata.language == "vi");
}

TEST_CASE("metadata is bounded")
{
    PackageInput input = basicInput();
    input.opf.titles.clear();
    input.opf.titles.push_back(std::string(10000, 't'));
    input.opf.creators.clear();
    for (int i = 0; i < 100; ++i) {
        input.opf.creators.push_back(std::string(100, 'a'));
    }
    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    CHECK(model.metadata.title.size() == kMaxTitleBytes);
    CHECK(model.metadata.author.size() <= kMaxAuthorBytes);
    CHECK_FALSE(model.metadata.author.empty());
}

TEST_CASE("spine items that cannot be read are skipped")
{
    PackageInput input = basicInput();
    input.opf.manifest.push_back(item("img", "a.png", "image/png"));
    input.opf.manifest.push_back(item("bad", "../../etc/x.xhtml", kXhtml));
    input.opf.manifest.push_back(item("web", "http://example.com/x.xhtml", kXhtml));
    input.opf.spineIdrefs.clear();
    input.opf.spineIdrefs.push_back("missing-id");
    input.opf.spineIdrefs.push_back("img");
    input.opf.spineIdrefs.push_back("bad");
    input.opf.spineIdrefs.push_back("web");
    input.opf.spineIdrefs.push_back("c1");
    input.opf.spineIdrefs.push_back("c1");   // listed twice: kept once
    input.opf.spineIdrefs.push_back("c2");

    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    REQUIRE(model.spine.size() == 2);
    CHECK(model.spine[0].href == "OEBPS/ch1.xhtml");
    CHECK(model.spine[1].href == "OEBPS/text/ch2.xhtml");
    CHECK(model.warnings.size() >= 4);
}

TEST_CASE("spine items whose file is not in the unpacked book are dropped")
{
    PackageInput input = basicInput();
    std::set<std::string> files;
    files.insert("OEBPS/text/ch2.xhtml");
    input.files = &files;
    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    REQUIRE(model.spine.size() == 1);
    CHECK(model.spine[0].href == "OEBPS/text/ch2.xhtml");

    files.clear();
    CHECK(buildBookModel(input, &model) == kParseErrorNoContent);
    CHECK(model.spine.empty());
}

TEST_CASE("an empty spine is a package without content")
{
    PackageInput input = basicInput();
    input.opf.spineIdrefs.clear();
    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseErrorNoContent);
    CHECK_FALSE(model.warnings.empty());
}

TEST_CASE("table of contents: unusable entries skipped, levels bounded, titles filled")
{
    PackageInput input = basicInput();
    input.tocPath = "OEBPS/toc.ncx";
    input.toc.push_back(nav(3, "Deep first", "ch1.xhtml"));          // level 3 -> 0 (nothing before)
    input.toc.push_back(nav(5, "Jump", "ch1.xhtml#a"));              // 5 -> 1
    input.toc.push_back(nav(0, "Remote", "http://example.com/x"));   // skipped
    input.toc.push_back(nav(0, "Escapes", "../../x.xhtml"));         // skipped
    input.toc.push_back(nav(-4, "", "text/ch2.xhtml"));              // level 0, title from the file name
    input.toc.push_back(nav(100, "Capped", "text/ch2.xhtml#z"));     // 100 -> 1

    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    REQUIRE(model.toc.size() == 4);
    CHECK(model.toc[0].level == 0);
    CHECK(model.toc[1].level == 1);
    CHECK(model.toc[2].level == 0);
    CHECK(model.toc[2].title == "ch2");
    CHECK(model.toc[3].level == 1);
    CHECK(model.spine[0].title == "Deep first");
    CHECK(model.spine[1].title == "ch2");
}

TEST_CASE("table of contents depth never exceeds the maximum")
{
    PackageInput input = basicInput();
    input.tocPath = "OEBPS/toc.ncx";
    for (int level = 0; level < 12; ++level) {
        input.toc.push_back(nav(level, "L", "ch1.xhtml"));
    }
    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    REQUIRE(model.toc.size() == 12);
    CHECK(model.toc[11].level == kMaxTocLevel);
}

TEST_CASE("table of contents entries pointing at missing files are skipped")
{
    PackageInput input = basicInput();
    input.tocPath = "OEBPS/toc.ncx";
    input.toc.push_back(nav(0, "Here", "ch1.xhtml"));
    input.toc.push_back(nav(0, "Gone", "gone.xhtml"));
    std::set<std::string> files;
    files.insert("OEBPS/ch1.xhtml");
    input.files = &files;
    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    REQUIRE(model.toc.size() == 1);
    CHECK(model.toc[0].title == "Here");
}

TEST_CASE("cover: EPUB 3 property, EPUB 2 meta, and unusable covers")
{
    PackageInput input = basicInput();
    input.opf.manifest.push_back(item("cov", "cover.jpg", "image/jpeg"));
    input.opf.coverMetaId = "cov";
    BookModel model;
    CHECK(buildBookModel(input, &model) == kParseOk);
    CHECK(model.cover.href == "OEBPS/cover.jpg");
    CHECK(model.cover.mediaType == "image/jpeg");

    // The EPUB 3 property wins over the EPUB 2 meta.
    input.opf.manifest.push_back(item("cov3", "c3.png", "image/png", "cover-image"));
    CHECK(buildBookModel(input, &model) == kParseOk);
    CHECK(model.cover.href == "OEBPS/c3.png");

    // A declared cover that is an SVG, a remote URL or a missing file gives no cover.
    PackageInput bad = basicInput();
    bad.opf.manifest.push_back(item("cov", "cover.svg", "image/svg+xml", "cover-image"));
    CHECK(buildBookModel(bad, &model) == kParseOk);
    CHECK(model.cover.href.empty());

    PackageInput remote = basicInput();
    remote.opf.manifest.push_back(item("cov", "http://example.com/c.jpg", "image/jpeg", "cover-image"));
    CHECK(buildBookModel(remote, &model) == kParseOk);
    CHECK(model.cover.href.empty());

    PackageInput missing = basicInput();
    missing.opf.manifest.push_back(item("cov", "cover.jpg", "image/jpeg", "cover-image"));
    std::set<std::string> files;
    files.insert("OEBPS/ch1.xhtml");
    missing.files = &files;
    CHECK(buildBookModel(missing, &model) == kParseOk);
    CHECK(model.cover.href.empty());

    // A meta pointing at an id that does not exist.
    PackageInput dangling = basicInput();
    dangling.opf.coverMetaId = "nope";
    CHECK(buildBookModel(dangling, &model) == kParseOk);
    CHECK(model.cover.href.empty());
}

TEST_CASE("parse error names are stable")
{
    CHECK(std::string(parseErrorName(kParseOk)) == "ok");
    CHECK(std::string(parseErrorName(kParseErrorInvalid)) == "invalid_book");
    CHECK(std::string(parseErrorName(kParseErrorNoContent)) == "no_content");
    CHECK(std::string(parseErrorName(kParseErrorDrm)) == "drm");
    CHECK(std::string(parseErrorName(kParseErrorPassword)) == "password");
    CHECK(std::string(parseErrorName(kParseErrorTooLarge)) == "too_large");
    CHECK(std::string(parseErrorName(kParseErrorUnpack)) == "unpack_failed");
    CHECK(std::string(parseErrorName(kParseErrorCancelled)) == "cancelled");
    CHECK(std::string(parseErrorName(kParseErrorThread)) == "ui_thread");
}

TEST_CASE("ZIP errors map to parse errors")
{
    CHECK(parseErrorForZip(kZipOk) == kParseOk);
    CHECK(parseErrorForZip(kZipErrorDrm) == kParseErrorDrm);
    CHECK(parseErrorForZip(kZipErrorEncrypted) == kParseErrorPassword);
    CHECK(parseErrorForZip(kZipErrorTooManyEntries) == kParseErrorTooLarge);
    CHECK(parseErrorForZip(kZipErrorTotalTooLarge) == kParseErrorTooLarge);
    CHECK(parseErrorForZip(kZipErrorEntryTooLarge) == kParseErrorTooLarge);
    CHECK(parseErrorForZip(kZipErrorRatio) == kParseErrorTooLarge);
    CHECK(parseErrorForZip(kZipErrorOpen) == kParseErrorInvalid);
    CHECK(parseErrorForZip(kZipErrorUnsafePath) == kParseErrorInvalid);
    CHECK(parseErrorForZip(kZipErrorDuplicate) == kParseErrorInvalid);
    CHECK(parseErrorForZip(kZipErrorSpecialFile) == kParseErrorInvalid);
    CHECK(parseErrorForZip(kZipErrorUnsupportedMethod) == kParseErrorInvalid);
    CHECK(parseErrorForZip(kZipErrorCorrupt) == kParseErrorInvalid);
    CHECK(parseErrorForZip(kZipErrorWrite) == kParseErrorUnpack);
    CHECK(parseErrorForZip(kZipErrorCancelled) == kParseErrorCancelled);
    CHECK(parseErrorForZip(kZipErrorThread) == kParseErrorThread);
    CHECK(parseErrorForZip(static_cast<ZipError>(99)) == kParseErrorInvalid);
}
