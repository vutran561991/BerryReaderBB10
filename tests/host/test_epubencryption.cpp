#include "doctest.h"

#include <string>

#include "core/epubencryption.h"

using namespace berryreader::core;

namespace {

std::string document(const std::string &body)
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<encryption xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\" "
           "xmlns:enc=\"http://www.w3.org/2001/04/xmlenc#\">\n" + body + "</encryption>\n";
}

std::string data(const std::string &algorithm, const std::string &uri)
{
    return "<enc:EncryptedData><enc:EncryptionMethod Algorithm=\"" + algorithm + "\"/>"
           "<enc:CipherData><enc:CipherReference URI=\"" + uri + "\"/></enc:CipherData>"
           "</enc:EncryptedData>\n";
}

} // namespace

TEST_CASE("font obfuscation algorithms are recognised exactly")
{
    CHECK(isFontObfuscationAlgorithm("http://www.idpf.org/2008/embedding"));
    CHECK(isFontObfuscationAlgorithm("http://ns.adobe.com/pdf/enc#RC"));
    CHECK_FALSE(isFontObfuscationAlgorithm("http://www.idpf.org/2008/embedding "));
    CHECK_FALSE(isFontObfuscationAlgorithm("HTTP://www.idpf.org/2008/embedding"));
    CHECK_FALSE(isFontObfuscationAlgorithm("http://www.w3.org/2001/04/xmlenc#aes128-cbc"));
    CHECK(std::string(kEpubEncryptionPath) == "META-INF/encryption.xml");
}

TEST_CASE("an encryption file without encrypted data means no encryption")
{
    CHECK(classifyEncryptionXml(document("")) == kEncryptionNone);
    CHECK(classifyEncryptionXml("<encryption/>") == kEncryptionNone);
}

TEST_CASE("only font obfuscation is accepted")
{
    const std::string fonts = document(
        data("http://www.idpf.org/2008/embedding", "OEBPS/fonts/a.otf") +
        "<!-- a comment with 'quotes' and > signs -->\n" +
        data("http://ns.adobe.com/pdf/enc#RC", "OEBPS/fonts/b.ttf"));
    CHECK(classifyEncryptionXml(fonts) == kEncryptionFontsOnly);
    // Default namespace instead of a prefix, single quotes, spaces around '='.
    const std::string plain =
        "<encryption><EncryptedData><EncryptionMethod Algorithm = 'http://www.idpf.org/2008/embedding' />"
        "<CipherData><CipherReference URI='f.otf'/></CipherData></EncryptedData></encryption>";
    CHECK(classifyEncryptionXml(plain) == kEncryptionFontsOnly);
}

TEST_CASE("any other algorithm, a missing method or an encrypted key is DRM")
{
    CHECK(classifyEncryptionXml(document(
              data("http://www.idpf.org/2008/embedding", "f.otf") +
              data("http://www.w3.org/2001/04/xmlenc#aes128-cbc", "OEBPS/ch1.xhtml"))) ==
          kEncryptionDrm);
    CHECK(classifyEncryptionXml(document(
              "<enc:EncryptedData><enc:CipherData/></enc:EncryptedData>")) == kEncryptionDrm);
    CHECK(classifyEncryptionXml(document("<enc:EncryptedData/>")) == kEncryptionDrm);
    CHECK(classifyEncryptionXml(document(
              "<enc:EncryptedData><enc:EncryptionMethod/></enc:EncryptedData>")) == kEncryptionDrm);
    CHECK(classifyEncryptionXml(document(
              "<enc:EncryptedKey><enc:EncryptionMethod "
              "Algorithm=\"http://www.idpf.org/2008/embedding\"/></enc:EncryptedKey>")) ==
          kEncryptionDrm);
    // An entity-encoded font URI is not guessed: it counts as another algorithm.
    CHECK(classifyEncryptionXml(document(
              data("http://www.idpf.org/2008/embedding&#x20;", "f.otf"))) == kEncryptionDrm);
}

TEST_CASE("markup the scanner does not understand is malformed")
{
    CHECK(classifyEncryptionXml("") == kEncryptionMalformed);
    CHECK(classifyEncryptionXml("not xml at all") == kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<container/>") == kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<!DOCTYPE encryption [<!ENTITY a 'b'>]><encryption/>") ==
          kEncryptionMalformed);
    CHECK(classifyEncryptionXml(std::string("<\0e\0n\0c", 7)) == kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<encryption><EncryptedData") == kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<encryption><EncryptedData>") == kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<encryption></EncryptedData></encryption>") ==
          kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<encryption><EncryptedData><EncryptedData>") ==
          kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<encryption></></encryption>") == kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<encryption><!-- never closed") == kEncryptionMalformed);
    CHECK(classifyEncryptionXml(document(
              "<enc:EncryptedData><enc:EncryptionMethod Algorithm=\"http://www.idpf.org/2008/embedding\" "
              "Algorithm=\"x\"/></enc:EncryptedData>")) == kEncryptionMalformed);
    CHECK(classifyEncryptionXml(document(
              "<enc:EncryptedData><enc:EncryptionMethod Algorithm/></enc:EncryptedData>")) ==
          kEncryptionMalformed);
    CHECK(classifyEncryptionXml(document(
              "<enc:EncryptedData><enc:EncryptionMethod Algorithm=x/></enc:EncryptedData>")) ==
          kEncryptionMalformed);
    CHECK(classifyEncryptionXml(document(
              "<enc:EncryptedData><enc:EncryptionMethod Algorithm=\"x/></enc:EncryptedData>")) ==
          kEncryptionMalformed);
    CHECK(classifyEncryptionXml("<encryption a=\"" + std::string(9000, 'x') + "\"/>") ==
          kEncryptionMalformed);
}

TEST_CASE("CDATA and processing instructions are skipped")
{
    const std::string xml = document(
        "<![CDATA[ <EncryptedKey> is only text here ]]>\n<?pi data?>\n" +
        data("http://www.idpf.org/2008/embedding", "f.otf"));
    CHECK(classifyEncryptionXml(xml) == kEncryptionFontsOnly);
}

TEST_CASE("the scanner works across chunk boundaries and stops early")
{
    const std::string xml = document(
        data("http://www.idpf.org/2008/embedding", "f.otf") +
        data("http://ns.adobe.com/pdf/enc#RC", "g.otf"));
    EncryptionScanner scanner;
    for (std::string::size_type i = 0; i < xml.size(); ++i) {
        REQUIRE(scanner.feed(xml.data() + i, 1));
    }
    CHECK(scanner.finish() == kEncryptionFontsOnly);

    EncryptionScanner drm;
    const std::string bad = document(data("urn:x-drm", "a.xhtml"));
    CHECK_FALSE(drm.feed(bad.data(), bad.size()));
    CHECK(drm.finish() == kEncryptionDrm);
}

TEST_CASE("a file over the size cap is malformed")
{
    EncryptionScanner scanner;
    const std::string head = "<encryption>";
    REQUIRE(scanner.feed(head.data(), head.size()));
    const std::string filler(64 * 1024, ' ');
    bool accepted = true;
    for (int i = 0; i < 17 && accepted; ++i) {
        accepted = scanner.feed(filler.data(), filler.size());
    }
    CHECK_FALSE(accepted);
    CHECK(scanner.finish() == kEncryptionMalformed);
}
