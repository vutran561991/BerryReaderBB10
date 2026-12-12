#include "doctest.h"

#include <string>

#include "core/sanitizepolicy.h"

using namespace berryreader::core;

TEST_CASE("tag actions: whitelist, drop list and unwrap")
{
    CHECK(tagAction("p") == kTagKeep);
    CHECK(tagAction("P") == kTagKeep);
    CHECK(tagAction("table") == kTagKeep);
    CHECK(tagAction("script") == kTagDrop);
    CHECK(tagAction("SCRIPT") == kTagDrop);
    CHECK(tagAction("iframe") == kTagDrop);
    CHECK(tagAction("object") == kTagDrop);
    CHECK(tagAction("embed") == kTagDrop);
    CHECK(tagAction("svg") == kTagDrop);
    CHECK(tagAction("math") == kTagDrop);
    CHECK(tagAction("input") == kTagDrop);
    CHECK(tagAction("link") == kTagDrop);
    CHECK(tagAction("meta") == kTagDrop);
    CHECK(tagAction("base") == kTagDrop);
    CHECK(tagAction("head") == kTagDrop);
    CHECK(tagAction("body") == kTagUnwrap);
    CHECK(tagAction("html") == kTagUnwrap);
    CHECK(tagAction("font") == kTagUnwrap);
    CHECK(tagAction("form") == kTagUnwrap);
    CHECK(tagAction("my-custom-element") == kTagUnwrap);
}

TEST_CASE("void tags")
{
    CHECK(isVoidTag("br"));
    CHECK(isVoidTag("IMG"));
    CHECK(isVoidTag("hr"));
    CHECK(isVoidTag("wbr"));
    CHECK(isVoidTag("col"));
    CHECK_FALSE(isVoidTag("p"));
    CHECK_FALSE(isVoidTag("a"));
}

TEST_CASE("attribute kinds: event handlers and unknown attributes are dropped")
{
    CHECK(attributeKind("p", "onclick") == kAttrDrop);
    CHECK(attributeKind("img", "onerror") == kAttrDrop);
    CHECK(attributeKind("body", "onload") == kAttrDrop);
    CHECK(attributeKind("img", "srcset") == kAttrDrop);
    CHECK(attributeKind("a", "xlink:href") == kAttrDrop);
    CHECK(attributeKind("p", "data-x") == kAttrDrop);
    CHECK(attributeKind("p", "href") == kAttrDrop);
    CHECK(attributeKind("div", "src") == kAttrDrop);
    CHECK(attributeKind("p", "formaction") == kAttrDrop);
}

TEST_CASE("attribute kinds: whitelisted attributes")
{
    CHECK(attributeKind("p", "id") == kAttrId);
    CHECK(attributeKind("a", "name") == kAttrId);
    CHECK(attributeKind("p", "name") == kAttrDrop);
    CHECK(attributeKind("p", "class") == kAttrClass);
    CHECK(attributeKind("p", "lang") == kAttrLang);
    CHECK(attributeKind("p", "xml:lang") == kAttrLang);
    CHECK(attributeKind("p", "dir") == kAttrDir);
    CHECK(attributeKind("p", "title") == kAttrTitle);
    CHECK(attributeKind("p", "style") == kAttrStyle);
    CHECK(attributeKind("a", "href") == kAttrHref);
    CHECK(attributeKind("img", "src") == kAttrSrc);
    CHECK(attributeKind("img", "alt") == kAttrAlt);
    CHECK(attributeKind("img", "width") == kAttrLength);
    CHECK(attributeKind("img", "height") == kAttrLength);
    CHECK(attributeKind("td", "colspan") == kAttrSpan);
    CHECK(attributeKind("th", "rowspan") == kAttrSpan);
    CHECK(attributeKind("col", "span") == kAttrSpan);
    CHECK(attributeKind("colgroup", "span") == kAttrSpan);
    CHECK(attributeKind("ol", "start") == kAttrCount);
    CHECK(attributeKind("li", "value") == kAttrCount);
    CHECK(attributeKind("p", "align") == kAttrAlign);
    CHECK(attributeKind("h3", "align") == kAttrAlign);
    CHECK(attributeKind("span", "align") == kAttrDrop);
}

TEST_CASE("identifiers and class lists")
{
    CHECK(isSafeIdentifier("chap-1.2_a:b"));
    CHECK(isSafeIdentifier("ch\xC6\xB0\xC6\xA1ng1"));  // UTF-8 letters
    CHECK_FALSE(isSafeIdentifier(""));
    CHECK_FALSE(isSafeIdentifier("a b"));
    CHECK_FALSE(isSafeIdentifier("a\"b"));
    CHECK_FALSE(isSafeIdentifier("a<b"));
    CHECK_FALSE(isSafeIdentifier(std::string(kMaxIdBytes + 1, 'a')));
    CHECK(isSafeIdentifier(std::string(kMaxIdBytes, 'a')));

    CHECK(cleanClassList("  a   b\tc ") == "a b c");
    CHECK(cleanClassList("ok bad\"quote also<bad fine") == "ok fine");
    CHECK(cleanClassList("") == "");
    std::string many;
    for (int i = 0; i < 30; ++i) {
        many += "c" + std::string(1, static_cast<char>('a' + i % 26)) + " ";
    }
    // At most 20 tokens: 19 separators.
    const std::string kept = cleanClassList(many);
    int spaces = 0;
    for (std::size_t i = 0; i < kept.size(); ++i) {
        spaces += kept[i] == ' ' ? 1 : 0;
    }
    CHECK(spaces == 19);
}

TEST_CASE("attribute values are cleaned per kind")
{
    CHECK(cleanAttributeValue(kAttrId, "x1") == "x1");
    CHECK(cleanAttributeValue(kAttrId, "x 1") == "");
    CHECK(cleanAttributeValue(kAttrLang, "vi") == "vi");
    CHECK(cleanAttributeValue(kAttrLang, "en-US") == "en-US");
    CHECK(cleanAttributeValue(kAttrLang, "1bad") == "");
    CHECK(cleanAttributeValue(kAttrDir, "RTL") == "rtl");
    CHECK(cleanAttributeValue(kAttrDir, "ltr") == "ltr");
    CHECK(cleanAttributeValue(kAttrDir, "sideways") == "");
    CHECK(cleanAttributeValue(kAttrTitle, "  A  title\n") == "A title");
    CHECK(cleanAttributeValue(kAttrAlt, "a\x01 b") == "a b");
    CHECK(cleanAttributeValue(kAttrTitle, std::string(1000, 'x')).size() == kMaxTitleAttributeBytes);
    CHECK(cleanAttributeValue(kAttrLength, "120") == "120");
    CHECK(cleanAttributeValue(kAttrLength, "50%") == "50%");
    CHECK(cleanAttributeValue(kAttrLength, "50px") == "");
    CHECK(cleanAttributeValue(kAttrLength, "%") == "");
    CHECK(cleanAttributeValue(kAttrLength, "123456") == "");
    CHECK(cleanAttributeValue(kAttrSpan, "2") == "2");
    CHECK(cleanAttributeValue(kAttrSpan, "100") == "100");
    CHECK(cleanAttributeValue(kAttrSpan, "101") == "");
    CHECK(cleanAttributeValue(kAttrSpan, "0") == "");
    CHECK(cleanAttributeValue(kAttrSpan, "-1") == "");
    CHECK(cleanAttributeValue(kAttrCount, "1990") == "1990");
    CHECK(cleanAttributeValue(kAttrCount, "12345") == "");
    CHECK(cleanAttributeValue(kAttrCount, "x") == "");
    CHECK(cleanAttributeValue(kAttrAlign, "Center") == "center");
    CHECK(cleanAttributeValue(kAttrAlign, "justify") == "justify");
    CHECK(cleanAttributeValue(kAttrAlign, "top") == "");
    // Kinds that need more context are never cleaned here.
    CHECK(cleanAttributeValue(kAttrHref, "a.html") == "");
    CHECK(cleanAttributeValue(kAttrSrc, "a.png") == "");
    CHECK(cleanAttributeValue(kAttrStyle, "margin:0") == "");
    CHECK(cleanAttributeValue(kAttrDrop, "x") == "");
}

TEST_CASE("escaping")
{
    CHECK(escapeText("a & b < c > d \"q\"") == "a &amp; b &lt; c &gt; d \"q\"");
    CHECK(escapeText(std::string("a\0b\x01\x7f" "c\td\ne", 10)) == "abc\td\ne");
    CHECK(escapeAttribute("a\"b&c<d>e") == "a&quot;b&amp;c&lt;d&gt;e");
    CHECK(escapeAttribute("x\x02y") == "xy");
    CHECK(escapeText("") == "");
}

TEST_CASE("fitWithin never upscales and keeps the ratio")
{
    int w = 0;
    int h = 0;
    CHECK_FALSE(fitWithin(800, 600, 2048, &w, &h));
    CHECK(w == 800);
    CHECK(h == 600);
    CHECK_FALSE(fitWithin(2048, 2048, 2048, &w, &h));
    CHECK(fitWithin(4096, 2048, 2048, &w, &h));
    CHECK(w == 2048);
    CHECK(h == 1024);
    CHECK(fitWithin(1000, 4000, 2000, &w, &h));
    CHECK(w == 500);
    CHECK(h == 2000);
    CHECK(fitWithin(100000, 10, 2048, &w, &h));
    CHECK(w == 2048);
    CHECK(h == 1);                                        // at least one pixel
    CHECK(fitWithin(10, 100000, 2048, &w, &h));
    CHECK(w == 1);
    CHECK(h == 2048);
    CHECK_FALSE(fitWithin(0, 5, 2048, &w, &h));           // unknown size: unchanged
    CHECK_FALSE(fitWithin(5000, 5000, 0, &w, &h));        // no limit given: unchanged
}

TEST_CASE("content file names")
{
    CHECK(chapterFileName(0) == "chapters/0000.html");
    CHECK(chapterFileName(7) == "chapters/0007.html");
    CHECK(chapterFileName(4999) == "chapters/4999.html");
    CHECK(chapterFileName(12345) == "chapters/12345.html");
    CHECK(imageFileName(3, "jpg") == "images/i0003.jpg");
    CHECK(stylesheetFileName(2) == "css/s0002.css");
    CHECK(kContentFormatVersion >= 1);
}
