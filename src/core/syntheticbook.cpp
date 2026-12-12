#include "syntheticbook.h"

#include <sstream>

#include "textshaping.h"

namespace berryreader {
namespace core {

namespace {

const std::size_t kMaxHugeParagraphBytes = 16UL * 1024UL * 1024UL;
const std::size_t kParagraphTargetBytes = 900;

/*
 * Word lists are UTF-8 byte escapes (the source stays ASCII). Each escape run is closed by a
 * separate string literal where the next character could be read as another hex digit.
 */
const char *const kEnglishWords[] = {
    "reading", "page", "chapter", "native", "layout", "stress", "test", "synthetic", "book",
    "quiet", "river", "window", "paper", "memory", "scroll", "margin", "line", "glyph"
};

const char *const kVietnameseWords[] = {
    "Vi\xE1\xBB\x87" "t",                       // Viet, e-circumflex with dot below
    "Nam",
    "Nguy\xE1\xBB\x85" "n",                     // Nguyen with tilde
    "th\xC6\xB0\xC6\xA1" "ng",                  // thuong: u-horn, o-horn
    "ng\xC6\xB0\xE1\xBB\x9D" "i",               // nguoi: u-horn, o-horn with grave
    "\xC4\x91\xC6\xB0\xE1\xBB\x9D" "ng",        // duong: d-stroke, u-horn, o-horn with grave
    "l\xE1\xBA\xB7" "ng",                       // lang: a-breve with dot below
    "m\xE1\xBB\x9B" "i",                        // moi: o-horn with acute
    "nh\xE1\xBB\xAF" "ng",                      // nhung: u-horn with tilde
    "xuy\xC3\xAA" "n",                          // xuyen: e-circumflex
    "c\xC6\xB0\xE1\xBB\xA3" "ng",               // cuong: u-horn, o-horn with dot below
    "t\xE1\xBA\xA5" "t",                        // tat: a-circumflex with acute
    "\xE1\xBB\x93" "n",                         // on: o-circumflex with grave
    "s\xE1\xBB\xB1",                            // su: u-horn with dot below
    "\xE1\xBB\x9E" "ng",                        // capital O-horn with hook above
    "\xE1\xBB\xAE" "ng",                        // capital U-horn with tilde
    // The same marks as base letters followed by combining characters (decomposed).
    "Vie\xCC\x82\xCC\xA3" "t",
    "tie\xCC\x82\xCC\x81" "ng",
    "ho\xCC\x9B\xCC\x89" "n",
    "a\xCC\x86\xCC\xA3" "n"
};

const char *const kHebrewWords[] = {
    "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D",          // shalom
    "\xD7\x91\xD7\xA7\xD7\xA9\xD7\x94",          // request
    "\xD7\xA1\xD7\xA4\xD7\xA8"                   // book
};

const char *const kArabicWords[] = {
    "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7",  // marhaba
    "\xD9\x83\xD8\xAA\xD8\xA7\xD8\xA8",          // book
    "\xD9\x82\xD8\xB1\xD8\xA7\xD8\xA1\xD8\xA9"   // reading
};

const char *const kNumbers[] = { "2026", "3.14", "10,000", "1/2" };

template <typename T, std::size_t N>
const char *pick(SyntheticRng *rng, T (&list)[N])
{
    return list[rng->below(static_cast<unsigned long>(N))];
}

void appendWord(std::string *out, const char *word)
{
    if (!out->empty() && (*out)[out->size() - 1] != ' ') {
        out->push_back(' ');
    }
    out->append(word);
}

std::string numberText(unsigned long value)
{
    std::ostringstream out;
    out << value;
    return out.str();
}

void addBlock(std::vector<BbifBlockData> *chapter, BbifBlockType type, const std::string &text,
              SyntheticBook *book)
{
    BbifBlockData b;
    b.type = type;
    b.text = text;
    chapter->push_back(b);
    book->totalBytes += static_cast<unsigned long>(text.size());
    book->totalCodepoints += static_cast<unsigned long>(codepointCount(text));
}

} // namespace

unsigned long SyntheticRng::next()
{
    m_state = (m_state * 1664525UL + 1013904223UL) & 0xFFFFFFFFUL;
    return m_state >> 8;  // the low bits of an LCG are the weakest
}

unsigned long SyntheticRng::below(unsigned long n)
{
    return n == 0 ? 0UL : next() % n;
}

std::string syntheticSentence(SyntheticRng *rng, SyntheticText kind)
{
    std::string out;
    const unsigned long words = 6 + rng->below(9);
    unsigned long i = 0;
    while (i < words) {
        if (kind == kSynthVietnamese) {
            appendWord(&out, pick(rng, kVietnameseWords));
            ++i;
        } else if (kind == kSynthMixedBidi) {
            // Runs of 1-3 words of one script keep the bidi runs realistic.
            const unsigned long script = rng->below(4);
            const unsigned long run = 1 + rng->below(3);
            for (unsigned long r = 0; r < run && i < words; ++r, ++i) {
                switch (script) {
                case 0: appendWord(&out, pick(rng, kHebrewWords)); break;
                case 1: appendWord(&out, pick(rng, kArabicWords)); break;
                case 2: appendWord(&out, pick(rng, kNumbers)); break;
                default: appendWord(&out, pick(rng, kEnglishWords)); break;
                }
            }
        } else {
            appendWord(&out, pick(rng, kEnglishWords));
            ++i;
        }
    }
    out += ". ";
    return out;
}

std::string syntheticParagraph(SyntheticRng *rng, SyntheticText kind, std::size_t targetBytes)
{
    std::string out;
    while (out.size() < targetBytes) {
        out += syntheticSentence(rng, kind);
    }
    return out;
}

unsigned long SyntheticBook::pageEquivalents() const
{
    return (totalCodepoints + kSyntheticCharsPerPage - 1) / kSyntheticCharsPerPage;
}

unsigned long SyntheticBook::blockCount() const
{
    unsigned long n = 0;
    for (std::size_t i = 0; i < chapters.size(); ++i) {
        n += static_cast<unsigned long>(chapters[i].size());
    }
    return n;
}

bool makePagesBook(unsigned long pages, unsigned long chapters, unsigned long seed,
                   SyntheticBook *out)
{
    // The cap keeps chapterPages * kSyntheticCharsPerPage inside a 32-bit unsigned long (ARM).
    if (pages == 0 || pages > kMaxSyntheticPages || chapters == 0 || chapters > pages ||
        chapters > kMaxBbifChapters) {
        return false;
    }
    *out = SyntheticBook();
    SyntheticRng rng(seed);
    const unsigned long perChapter = pages / chapters;
    for (unsigned long c = 0; c < chapters; ++c) {
        // The last chapter takes the remainder so the total is exactly `pages` pages.
        const unsigned long chapterPages = (c + 1 == chapters) ? pages - perChapter * c : perChapter;
        const unsigned long wanted = chapterPages * kSyntheticCharsPerPage;
        std::vector<BbifBlockData> chapter;
        addBlock(&chapter, kBbifBlockHeading1, "Chapter " + numberText(c + 1), out);
        unsigned long have = 0;
        while (have < wanted) {
            const SyntheticText kind = rng.below(3) == 0 ? kSynthVietnamese : kSynthEnglish;
            const std::string text = syntheticParagraph(&rng, kind, kParagraphTargetBytes);
            addBlock(&chapter, kBbifBlockParagraph, text, out);
            have += static_cast<unsigned long>(codepointCount(text));
        }
        out->chapters.push_back(chapter);
    }
    return true;
}

bool makeHugeParagraphBook(std::size_t paragraphBytes, unsigned long seed, SyntheticBook *out)
{
    if (paragraphBytes == 0 || paragraphBytes > kMaxHugeParagraphBytes) {
        return false;
    }
    *out = SyntheticBook();
    SyntheticRng rng(seed);
    std::vector<BbifBlockData> chapter;
    addBlock(&chapter, kBbifBlockHeading1, "One very long paragraph", out);
    // Mixed text, so the split points land next to multi-byte sequences as well.
    std::string text;
    while (text.size() < paragraphBytes) {
        text += syntheticSentence(&rng, rng.below(2) == 0 ? kSynthVietnamese : kSynthEnglish);
    }
    addBlock(&chapter, kBbifBlockParagraph, text, out);
    addBlock(&chapter, kBbifBlockParagraph, "The end.", out);
    out->chapters.push_back(chapter);
    return true;
}

void makeVietnameseBidiBook(unsigned long seed, SyntheticBook *out)
{
    *out = SyntheticBook();
    SyntheticRng rng(seed);

    std::vector<BbifBlockData> vietnamese;
    addBlock(&vietnamese, kBbifBlockHeading1, "Vi\xE1\xBB\x87" "t", out);
    // Every word of the list once, so each stacked form is present at least once.
    std::string all;
    for (std::size_t i = 0; i < sizeof(kVietnameseWords) / sizeof(kVietnameseWords[0]); ++i) {
        appendWord(&all, kVietnameseWords[i]);
    }
    addBlock(&vietnamese, kBbifBlockParagraph, all + ". ", out);
    for (int i = 0; i < 6; ++i) {
        addBlock(&vietnamese, kBbifBlockParagraph,
                 syntheticParagraph(&rng, kSynthVietnamese, 400), out);
    }
    out->chapters.push_back(vietnamese);

    std::vector<BbifBlockData> bidi;
    addBlock(&bidi, kBbifBlockHeading1, "Bidi", out);
    // Pure right-to-left lines, then Latin with embedded runs and digits.
    std::string hebrew;
    std::string arabic;
    for (int i = 0; i < 3; ++i) {
        appendWord(&hebrew, kHebrewWords[i]);
        appendWord(&arabic, kArabicWords[i]);
    }
    addBlock(&bidi, kBbifBlockParagraph, hebrew + ". ", out);
    addBlock(&bidi, kBbifBlockParagraph, arabic + ". ", out);
    for (int i = 0; i < 6; ++i) {
        addBlock(&bidi, kBbifBlockParagraph, syntheticParagraph(&rng, kSynthMixedBidi, 400), out);
    }
    out->chapters.push_back(bidi);
}

void makeChunkBoundaryBook(unsigned long seed, SyntheticBook *out)
{
    *out = SyntheticBook();
    SyntheticRng rng(seed);
    std::vector<BbifBlockData> chapter;
    addBlock(&chapter, kBbifBlockHeading1, "Chunk boundary", out);
    // A 30,000-byte paragraph fills half a chunk. The next one (40,000 bytes) is cut at the 32 KiB
    // block cap: its first slice still fits, its remainder does not, so that continuation slice
    // starts a new 64 KiB chunk in the middle of the paragraph.
    unsigned long sentence = 1;
    for (int p = 0; p < 6; ++p) {
        std::string text;
        const std::size_t target = (p == 0) ? 30000 : 40000;
        while (text.size() < target) {
            text += "Sentence " + numberText(sentence++) + " " +
                    syntheticSentence(&rng, p % 2 == 0 ? kSynthEnglish : kSynthVietnamese);
        }
        addBlock(&chapter, kBbifBlockParagraph, text, out);
    }
    out->chapters.push_back(chapter);
}

bool makeImageHeavyBook(unsigned long images, unsigned long seed, SyntheticBook *out,
                        std::vector<SyntheticImageSize> *sizes)
{
    if (images == 0 || images > kMaxBbifResources) {
        return false;
    }
    *out = SyntheticBook();
    if (sizes) {
        sizes->clear();
    }
    SyntheticRng rng(seed);
    std::vector<BbifBlockData> chapter;
    for (unsigned long i = 0; i < images; ++i) {
        addBlock(&chapter, kBbifBlockParagraph, syntheticParagraph(&rng, kSynthEnglish, 120), out);
        BbifBlockData img;
        img.type = kBbifBlockImage;
        img.resourceId = i;
        img.text = "Figure " + numberText(i + 1);
        chapter.push_back(img);
        out->totalBytes += static_cast<unsigned long>(img.text.size());
        if (sizes) {
            SyntheticImageSize s;
            s.resourceId = i;
            const bool oversized = (i % 4) == 3;
            s.width = oversized ? 8000 : 600 + static_cast<int>(rng.below(400));
            s.height = oversized ? 6000 : 400 + static_cast<int>(rng.below(400));
            sizes->push_back(s);
        }
    }
    out->chapters.push_back(chapter);
    return true;
}

bool writeSyntheticBook(const SyntheticBook &book, BbifMemorySink *sink,
                        SyntheticWriteStats *stats)
{
    BbifWriter writer(sink);
    if (!writer.begin()) {
        return false;
    }
    BbifStyleEntry plain;
    const unsigned long style = writer.addStyle(plain);
    for (std::size_t c = 0; c < book.chapters.size(); ++c) {
        if (!writer.beginChapter(static_cast<unsigned long>(c))) {
            return false;
        }
        for (std::size_t b = 0; b < book.chapters[c].size(); ++b) {
            BbifBlockData block = book.chapters[c][b];
            block.styleId = style;
            if (!writer.addBlock(block)) {
                return false;
            }
        }
    }
    if (!writer.finish()) {
        return false;
    }
    if (stats) {
        stats->blocks = writer.totalBlocks();
        stats->chunks = writer.chunkCount();
        stats->chapters = writer.chapterCount();
    }
    return true;
}

bool corruptBbif(BbifMemorySink *sink, SyntheticCorruption kind)
{
    const std::size_t payloadStart = kBbifHeaderBytes + kBbifChunkHeaderBytes;
    switch (kind) {
    case kCorruptContentByte:
        if (sink->contentBin.size() < payloadStart + 16) {
            return false;
        }
        sink->contentBin[payloadStart + 8] ^= 0x5A;
        return true;
    case kCorruptIndexByte:
        if (sink->contentIdx.size() < kBbifIndexHeaderBytes + kBbifIndexRecordBytes) {
            return false;
        }
        sink->contentIdx[kBbifIndexHeaderBytes + 8] ^= 0x5A;
        return true;
    case kCorruptContentMagic:
        if (sink->contentBin.empty()) {
            return false;
        }
        sink->contentBin[0] ^= 0xFF;
        return true;
    case kCorruptContentTruncate:
        if (sink->contentBin.size() < 2) {
            return false;
        }
        sink->contentBin.resize(sink->contentBin.size() / 2);
        return true;
    }
    return false;
}

} // namespace core
} // namespace berryreader
