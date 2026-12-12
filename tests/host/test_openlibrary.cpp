#include "doctest.h"

#include <string>
#include <vector>

#include "core/jsonvalue.h"
#include "core/openlibrary.h"

using namespace berryreader::core;

namespace {

JsonValue json(const std::string &text)
{
    JsonValue v;
    REQUIRE(parseJson(text, JsonLimits(), &v) == kJsonOk);
    return v;
}

EditableFields stored(const char *title, const char *author, const char *isbn)
{
    EditableFields f;
    f.title = title;
    f.author = author;
    f.isbn = isbn;
    return f;
}

MetadataCandidate candidate(const char *key, const char *title, const char *author, long long cover)
{
    MetadataCandidate c;
    c.key = key;
    c.fields.title = title;
    c.fields.author = author;
    c.coverId = cover;
    return c;
}

} // namespace

TEST_CASE("openlibrary: only HTTPS to the two Open Library hosts")
{
    CHECK(isAllowedOpenLibraryUrl("https://openlibrary.org/search.json?title=x"));
    CHECK(isAllowedOpenLibraryUrl("https://OpenLibrary.org/isbn/1.json"));
    CHECK(isAllowedOpenLibraryUrl("https://openlibrary.org:443/books/OL1M.json"));
    CHECK(isAllowedOpenLibraryUrl("https://covers.openlibrary.org/b/id/1-M.jpg?default=false"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("http://openlibrary.org/search.json"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://openlibrary.org"));          // no path
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://openlibrary.org:8443/x"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://evil.org/x"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://openlibrary.org.evil.org/x"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://evilopenlibrary.org/x"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://user@openlibrary.org/x"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://ia800.us.archive.org/x.jpg"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://openlibrary.org/a b"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://openlibrary.org/a\\b"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://openlibrary.org/a\x01"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("https://openlibrary.org/\xc3\xa9"));
    CHECK_FALSE(isAllowedOpenLibraryUrl("file:///etc/passwd"));
    CHECK_FALSE(isAllowedOpenLibraryUrl(""));
}

TEST_CASE("openlibrary: redirects stay on the allowed hosts")
{
    const std::string base = "https://openlibrary.org/isbn/9780140328721.json";
    CHECK(resolveRedirect(base, "https://openlibrary.org/books/OL7353617M.json") ==
          "https://openlibrary.org/books/OL7353617M.json");
    CHECK(resolveRedirect(base, "/books/OL7353617M.json") ==
          "https://openlibrary.org/books/OL7353617M.json");
    CHECK(resolveRedirect("https://covers.openlibrary.org/b/id/1-M.jpg", "/b/id/2-M.jpg") ==
          "https://covers.openlibrary.org/b/id/2-M.jpg");
    CHECK(resolveRedirect(base, "https://archive.org/x").empty());
    CHECK(resolveRedirect(base, "http://openlibrary.org/books/OL1M.json").empty());
    CHECK(resolveRedirect(base, "//evil.org/x").empty());
    CHECK(resolveRedirect(base, "books/OL1M.json").empty());
    CHECK(resolveRedirect(base, "").empty());
    CHECK(resolveRedirect("not a url", "/books/OL1M.json").empty());
    CHECK(resolveRedirect(base, "/a b").empty());
}

TEST_CASE("openlibrary: query encoding and URLs")
{
    CHECK(percentEncode("Az09-._~") == "Az09-._~");
    CHECK(percentEncode("a b&c=d/?#") == "a%20b%26c%3Dd%2F%3F%23");
    CHECK(percentEncode("Vi\xe1\xbb\x87t") == "Vi%E1%BB%87t");
    CHECK(isbnLookupUrl("978-0-14-032872-1") == "https://openlibrary.org/isbn/9780140328721.json");
    CHECK(isbnLookupUrl("0140328726") == "https://openlibrary.org/isbn/0140328726.json");
    CHECK(isbnLookupUrl("9780140328722").empty());   // bad check digit
    CHECK(isbnLookupUrl("").empty());
    CHECK(searchUrl("Fantastic Mr Fox", "Dahl") ==
          "https://openlibrary.org/search.json?title=Fantastic%20Mr%20Fox&author=Dahl"
          "&fields=key%2Ctitle%2Cauthor_name%2Cfirst_publish_year%2Ccover_i%2Clanguage%2Cedition_count&limit=10");
    CHECK(searchUrl("  \t ", "Dahl").empty());
    const std::string longTitle(500, 'a');
    CHECK(searchUrl(longTitle, "").find(std::string(201, 'a')) == std::string::npos);
    CHECK(searchUrl("x", "").find("&author=") == std::string::npos);
    CHECK(coverImageUrl(6498519) == "https://covers.openlibrary.org/b/id/6498519-M.jpg?default=false");
    CHECK(coverImageUrl(0).empty());
    CHECK(coverImageUrl(-1).empty());
    CHECK(isAllowedOpenLibraryUrl(searchUrl("T\xe1\xbb\x87 x", "A&B")));
    CHECK(isAllowedOpenLibraryUrl(isbnLookupUrl("0140328726")));
    CHECK(isAllowedOpenLibraryUrl(coverImageUrl(1)));
}

TEST_CASE("openlibrary: lookup plan, ISBN first, then title + author, then title")
{
    std::vector<LookupStep> steps = planLookup(stored("Fox", "Dahl", "0140328726"));
    REQUIRE(steps.size() == 3);
    CHECK(steps[0].kind == kStepIsbn);
    CHECK(steps[1].kind == kStepTitleAuthor);
    CHECK(steps[2].kind == kStepTitle);
    CHECK(steps[2].url.find("&author=") == std::string::npos);

    steps = planLookup(stored("Fox", "", "bad"));
    REQUIRE(steps.size() == 1);
    CHECK(steps[0].kind == kStepTitle);

    steps = planLookup(stored("", "Dahl", "0140328726"));
    REQUIRE(steps.size() == 1);
    CHECK(steps[0].kind == kStepIsbn);

    CHECK(planLookup(stored("", "", "")).empty());

    CHECK(skipLookupStep(kStepTitle, 1));
    CHECK_FALSE(skipLookupStep(kStepTitle, 0));
    CHECK_FALSE(skipLookupStep(kStepTitleAuthor, 5));
    CHECK_FALSE(skipLookupStep(kStepIsbn, 5));
}

TEST_CASE("openlibrary: MARC language codes")
{
    CHECK(languageFromMarcCode("eng") == "en");
    CHECK(languageFromMarcCode("VIE") == "vi");
    CHECK(languageFromMarcCode("fre") == "fr");
    CHECK(languageFromMarcCode("fra") == "fr");
    CHECK(languageFromMarcCode("lat") == "la");
    CHECK(languageFromMarcCode("xyz").empty());
    CHECK(languageFromMarcCode("").empty());
}

TEST_CASE("openlibrary: edition record mapping")
{
    MetadataCandidate c;
    REQUIRE(mapEditionRecord(json(
        "{\"title\": \"Fantastic  Mr. Fox\", \"authors\": [{\"key\": \"/authors/OL34184A\"}],"
        " \"publish_date\": \"October 1, 1988\", \"covers\": [-1, 15152634, 8739161],"
        " \"languages\": [{\"key\": \"/languages/eng\"}], \"key\": \"/books/OL7353617M\","
        " \"isbn_10\": [\"0140328726\"], \"isbn_13\": [\"bad\", \"9780140328721\"]}"),
        "0140328726", &c));
    CHECK(c.fields.title == "Fantastic Mr. Fox");
    CHECK(c.fields.author.empty());
    CHECK(c.fields.isbn == "9780140328721");
    CHECK(c.fields.language == "en");
    CHECK(c.coverId == 15152634);
    CHECK(c.year == "October 1, 1988");
    CHECK(c.key == "/books/OL7353617M");
    CHECK(c.fromIsbn);
    CHECK(c.editionCount == 1);
}

TEST_CASE("openlibrary: edition fallbacks and refusals")
{
    MetadataCandidate c;
    REQUIRE(mapEditionRecord(json("{\"title\": \"X\", \"isbn_10\": [\"0140328726\"], \"languages\": [{\"key\": \"zzz\"}]}"), "", &c));
    CHECK(c.fields.isbn == "0140328726");
    CHECK(c.fields.language.empty());
    CHECK(c.coverId == 0);
    REQUIRE(mapEditionRecord(json("{\"title\": \"X\", \"isbn_13\": 5, \"covers\": \"no\"}"), "978-0-14-032872-1", &c));
    CHECK(c.fields.isbn == "9780140328721");   // the requested one, when the record has none
    REQUIRE(mapEditionRecord(json("{\"title\": \"X\"}"), "junk", &c));
    CHECK(c.fields.isbn.empty());
    CHECK_FALSE(mapEditionRecord(json("{\"title\": \"  \"}"), "", &c));
    CHECK_FALSE(mapEditionRecord(json("{\"title\": 5}"), "", &c));
    CHECK_FALSE(mapEditionRecord(json("[]"), "", &c));
}

TEST_CASE("openlibrary: search results mapping")
{
    std::vector<MetadataCandidate> out;
    const std::size_t added = mapSearchResults(json(
        "{\"numFound\": 3, \"docs\": ["
        " {\"author_name\": [\"Roald Dahl\", 7, \"\", \"Quentin Blake\", \"C\", \"D\"], \"cover_i\": 6498519,"
        "  \"edition_count\": 161, \"first_publish_year\": 1970, \"key\": \"/works/OL45804W\","
        "  \"language\": [\"pol\", \"eng\"], \"title\": \"Fantastic Mr Fox\"},"
        " {\"title\": \"\"},"
        " {\"title\": \"Kieu\", \"language\": [\"vie\"], \"first_publish_year\": 99999, \"cover_i\": -3,"
        "  \"edition_count\": \"many\"},"
        " 5"
        "]}"), 10, &out);
    CHECK(added == 2);
    REQUIRE(out.size() == 2);
    CHECK(out[0].fields.title == "Fantastic Mr Fox");
    CHECK(out[0].fields.author == "Roald Dahl, Quentin Blake, C");
    CHECK(out[0].fields.language.empty());   // several languages: none proposed
    CHECK(out[0].fields.isbn.empty());
    CHECK(out[0].coverId == 6498519);
    CHECK(out[0].year == "1970");
    CHECK(out[0].editionCount == 161);
    CHECK(out[0].key == "/works/OL45804W");
    CHECK_FALSE(out[0].fromIsbn);
    CHECK(out[1].fields.title == "Kieu");
    CHECK(out[1].fields.language == "vi");
    CHECK(out[1].year.empty());
    CHECK(out[1].coverId == 0);
    CHECK(out[1].editionCount == 0);

    out.clear();
    CHECK(mapSearchResults(json("{\"docs\": [{\"title\": \"a\"}, {\"title\": \"b\"}]}"), 1, &out) == 1);
    CHECK(mapSearchResults(json("{\"docs\": 5}"), 10, &out) == 0);
    CHECK(mapSearchResults(json("[]"), 10, &out) == 0);
    CHECK(out.size() == 1);
}

TEST_CASE("openlibrary: ranking puts the ISBN match and the closest title first")
{
    std::vector<MetadataCandidate> list;
    list.push_back(candidate("/works/1", "Something else", "Roald Dahl", 0));
    list.push_back(candidate("/works/2", "Fantastic Mr. Fox and Other Stories", "", 0));
    list.push_back(candidate("/works/3", "fantastic mr fox", "Dahl, Roald", 1));
    MetadataCandidate isbn = candidate("/books/4", "Unrelated", "", 0);
    isbn.fromIsbn = true;
    list.push_back(isbn);
    list.push_back(candidate("/works/3", "duplicate key", "", 0));
    list.push_back(candidate("", "no key a", "", 0));
    list.push_back(candidate("", "no key b", "", 0));
    rankCandidates(stored("Fantastic Mr Fox!", "Roald Dahl", ""), &list);
    REQUIRE(list.size() == 6);
    CHECK(list[0].key == "/books/4");
    CHECK(list[0].score == 100);
    CHECK(list[1].key == "/works/3");
    CHECK(list[1].score == 40 + 20 + 5);
    CHECK(list[2].key == "/works/1");   // author word only; first of the two 20s in input order
    CHECK(list[2].score == 20);
    CHECK(list[3].key == "/works/2");   // title contains the stored title
    CHECK(list[3].score == 20);
    CHECK(list[4].fields.title == "no key a");   // equal scores keep their order
    CHECK(list[5].fields.title == "no key b");
}

TEST_CASE("openlibrary: ranking keeps at most the candidate limit")
{
    std::vector<MetadataCandidate> list;
    for (int i = 0; i < 25; ++i) {
        list.push_back(candidate("", "t", "", 0));
    }
    rankCandidates(stored("", "", ""), &list);
    CHECK(list.size() == kMaxLookupCandidates);
    CHECK(list[0].score == 0);
}
