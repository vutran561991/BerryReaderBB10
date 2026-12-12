#include "doctest.h"

#include <string>
#include <vector>

#include "core/fontcatalog.h"
#include "core/fontface.h"

using namespace berryreader::core;

namespace {

const char *const kBase = "file:///apps/com.berryreader.app/native/assets/fonts/";
const char *const kCustom = "custom-0123456789abcdef0123456789abcdef";

std::vector<std::string> ids(const char *a, const char *b = 0)
{
    std::vector<std::string> out;
    out.push_back(a);
    if (b) {
        out.push_back(b);
    }
    return out;
}

} // namespace

TEST_CASE("three built-in fonts with four faces each; Literata is the default")
{
    REQUIRE(builtInFontCount() == 3);
    CHECK(std::string(kDefaultFontId) == "literata");
    CHECK(std::string(kSystemFontId) == "system");
    CHECK(std::string(builtInFontAt(0).id) == "literata");
    CHECK(std::string(builtInFontAt(1).id) == "noto-serif");
    CHECK(std::string(builtInFontAt(2).id) == "noto-sans");
    CHECK(std::string(builtInFontAt(99).id) == "literata");
    CHECK(std::string(builtInFontAt(2).generic) == "sans-serif");
    CHECK(std::string(builtInFontAt(1).boldItalic) == "NotoSerif-BoldItalic.ttf");
    REQUIRE(findBuiltInFont("noto-sans") != 0);
    CHECK(std::string(findBuiltInFont("noto-sans")->name) == "Noto Sans");
    CHECK(findBuiltInFont("system") == 0);
    CHECK(findBuiltInFont("Literata") == 0);
    CHECK(findBuiltInFont("") == 0);
}

TEST_CASE("custom font ids are 'custom-' plus 32 lower-case hex digits")
{
    CHECK(isCustomFontId(kCustom));
    CHECK_FALSE(isCustomFontId("custom-0123456789ABCDEF0123456789abcdef"));
    CHECK_FALSE(isCustomFontId("custom-0123456789abcdef0123456789abcde"));
    CHECK_FALSE(isCustomFontId("custom-0123456789abcdef0123456789abcdef0"));
    CHECK_FALSE(isCustomFontId("custom-../../../../etc/passwd/xxxxxxxxxxxxxx"));
    CHECK_FALSE(isCustomFontId("font-0123456789abcdef0123456789abcdef00"));
    CHECK_FALSE(isCustomFontId(""));
    CHECK(isKnownFontId("system"));
    CHECK(isKnownFontId("noto-serif"));
    CHECK(isKnownFontId(kCustom));
    CHECK_FALSE(isKnownFontId("comic-sans"));
}

TEST_CASE("customFontIdFromUuid accepts QUuid text and refuses anything else")
{
    CHECK(customFontIdFromUuid("{01234567-89AB-CDEF-0123-456789ABCDEF}") == kCustom);
    CHECK(customFontIdFromUuid("0123456789abcdef0123456789abcdef") == kCustom);
    CHECK(customFontIdFromUuid("{01234567-89AB-CDEF-0123-456789ABCDE}").empty());
    CHECK(customFontIdFromUuid("{01234567-89AB-CDEF-0123-456789ABCDEF0}").empty());
    CHECK(customFontIdFromUuid("{0123456G-89AB-CDEF-0123-456789ABCDEF}").empty());
    CHECK(customFontIdFromUuid("").empty());
}

TEST_CASE("resolveFontId follows custom -> Literata -> system")
{
    const std::vector<std::string> all = ids("literata", kCustom);
    CHECK(resolveFontId(kCustom, all) == kCustom);
    CHECK(resolveFontId("noto-sans", ids("literata", "noto-sans")) == "noto-sans");
    CHECK(resolveFontId("system", std::vector<std::string>()) == "system");
    // A removed or damaged custom font, a missing built-in, an unknown or empty id.
    CHECK(resolveFontId(kCustom, ids("literata")) == "literata");
    CHECK(resolveFontId("noto-serif", ids("literata")) == "literata");
    CHECK(resolveFontId("comic-sans", ids("literata", "comic-sans")) == "literata");
    CHECK(resolveFontId("", ids("literata")) == "literata");
    // Literata itself missing: the system font.
    CHECK(resolveFontId(kCustom, std::vector<std::string>()) == "system");
    CHECK(resolveFontId("literata", ids("noto-sans")) == "system");
}

TEST_CASE("font file kinds and stored names")
{
    CHECK(fontFileKind("My Font.ttf") == kFontFileTtf);
    CHECK(fontFileKind("X.TTF") == kFontFileTtf);
    CHECK(fontFileKind("x.OtF") == kFontFileOtf);
    CHECK(fontFileKind("x.ttc") == kFontFileNone);
    CHECK(fontFileKind("x.woff") == kFontFileNone);
    CHECK(fontFileKind("ttf") == kFontFileNone);
    CHECK(fontFileKind("") == kFontFileNone);
    CHECK(customFontFileName(kFontFileTtf) == "font.ttf");
    CHECK(customFontFileName(kFontFileOtf) == "font.otf");
    CHECK(customFontFileName(kFontFileNone).empty());
}

TEST_CASE("fontNameFromFileName makes a clean, bounded display name")
{
    CHECK(fontNameFromFileName("/accounts/1000/shared/documents/Be_Vietnam-Pro.ttf") == "Be Vietnam Pro");
    CHECK(fontNameFromFileName("C:\\fonts\\My  Font.OTF") == "My Font");
    CHECK(fontNameFromFileName("noext") == "noext");
    CHECK(fontNameFromFileName("a\tb\nc.ttf") == "a b c");
    CHECK(fontNameFromFileName(".ttf").empty());
    CHECK(fontNameFromFileName("___.ttf").empty());
    const std::string longName = std::string(70, 'x') + ".ttf";
    CHECK(fontNameFromFileName(longName).size() == kMaxFontNameBytes);
    // 63 ASCII bytes then a 2-byte letter: the cut never splits it.
    const std::string vietnamese = std::string(63, 'a') + "\xC4\x91" + "b.ttf";
    CHECK(fontNameFromFileName(vietnamese) == std::string(63, 'a'));
}

TEST_CASE("font URLs: file:/// with a plain alphabet only")
{
    CHECK(isSafeFontUrl("file:///apps/x/native/assets/fonts/literata/Literata-Regular.ttf"));
    CHECK(isSafeFontUrl("file:///accounts/1000/appdata/com.berryreader.app.testDev_x/data/fonts/custom-1/font.ttf"));
    CHECK_FALSE(isSafeFontUrl("file:///"));
    CHECK_FALSE(isSafeFontUrl("http://evil/x.ttf"));
    CHECK_FALSE(isSafeFontUrl("local:///assets/x.ttf"));
    CHECK_FALSE(isSafeFontUrl("file:///a/../b.ttf"));
    CHECK_FALSE(isSafeFontUrl("file:///a/b\").ttf"));
    CHECK_FALSE(isSafeFontUrl("file:///a b.ttf"));
    CHECK_FALSE(isSafeFontUrl("file:///a/b.ttf);}</style><script>"));
    CHECK_FALSE(isSafeFontUrl("file:///" + std::string(600, 'a')));
}

TEST_CASE("built-in selection: four safe faces with their style")
{
    const FontSelection literata = builtInFontSelection(*findBuiltInFont("literata"), kBase);
    REQUIRE(literata.faces.size() == 4);
    CHECK(literata.fontId == "literata");
    CHECK(literata.generic == "serif");
    CHECK(literata.faces[0].url == std::string(kBase) + "literata/Literata-Regular.ttf");
    CHECK_FALSE(literata.faces[0].bold);
    CHECK_FALSE(literata.faces[0].italic);
    CHECK(literata.faces[3].bold);
    CHECK(literata.faces[3].italic);
    CHECK(safeFontSelection(literata).faces.size() == 4);
    CHECK(builtInFontSelection(*findBuiltInFont("noto-sans"), kBase).generic == "sans-serif");
}

TEST_CASE("custom selection: one face")
{
    const std::string url = "file:///data/fonts/" + std::string(kCustom) + "/font.ttf";
    const FontSelection custom = customFontSelection(kCustom, url);
    REQUIRE(custom.faces.size() == 1);
    CHECK(custom.faces[0].url == url);
    CHECK(custom.generic == "serif");
    CHECK(safeFontSelection(custom).fontId == kCustom);
}

TEST_CASE("the system font and anything unsafe become the system font")
{
    CHECK(safeFontSelection(FontSelection()).fontId == "system");
    CHECK(safeFontSelection(customFontSelection(kCustom, "file:///x/\"};alert(1);//.ttf")).fontId == "system");
    CHECK(safeFontSelection(customFontSelection("custom-\"evil", "file:///x/font.ttf")).fontId == "system");
    FontSelection bad = builtInFontSelection(*findBuiltInFont("literata"), kBase);
    bad.generic = "fantasy;color:red";
    CHECK(safeFontSelection(bad).fontId == "system");
    CHECK(safeFontSelection(builtInFontSelection(*findBuiltInFont("literata"), "http://evil/")).fontId == "system");
    FontSelection noFaces;
    noFaces.fontId = "literata";
    noFaces.generic = "serif";
    CHECK(safeFontSelection(noFaces).fontId == "system");
}
