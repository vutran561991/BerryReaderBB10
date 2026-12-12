#ifndef BERRYREADER_PLATFORM_ICUTEXTANALYZER_H
#define BERRYREADER_PLATFORM_ICUTEXTANALYZER_H

#include <cstddef>

#include "core/textshaping.h"

struct UBreakIterator;

/**
 * Longest paragraph the ICU analysers accept, in UTF-8 bytes. BBIF splits blocks well below
 * this (64 KiB chunks); a longer input is refused instead of allocating unbounded UTF-16 and
 * bidi tables for it.
 */
const std::size_t kMaxAnalyzedParagraphBytes = 1024 * 1024;

/**
 * Bidi and script runs through the SDK's ICU 49.1.2 (`ubidi.h`, `uscript.h`).
 * Runs are split where the bidi level or the script changes; characters of the Common and
 * Inherited scripts (spaces, punctuation, combining marks) join the run around them, so a
 * Vietnamese word with its stacked marks stays one Latin run.
 *
 * Not thread-safe: use one instance per worker thread (ICU objects are created per call).
 */
class IcuBidiAnalyzer : public berryreader::core::IBidiAnalyzer
{
public:
    /**
     * @return false for text above kMaxAnalyzedParagraphBytes or when ICU reports an error;
     *         empty text gives true and no runs
     */
    bool analyze(const std::string &utf8, berryreader::core::TextDirection base,
                 std::vector<berryreader::core::ScriptRun> *runs);
};

/**
 * Line break opportunities through ICU 49.1.2 (`ubrk.h`, UAX #14 line rules, root locale).
 * The break iterator is opened on first use and kept for the life of the object, because
 * opening one loads the rule data.
 *
 * Not thread-safe: use one instance per worker thread.
 */
class IcuLineBreakAnalyzer : public berryreader::core::ILineBreakAnalyzer
{
public:
    IcuLineBreakAnalyzer();
    ~IcuLineBreakAnalyzer();

    /**
     * @return false for text above kMaxAnalyzedParagraphBytes or when ICU reports an error;
     *         empty text gives true and no breaks
     */
    bool findBreaks(const std::string &utf8, std::vector<berryreader::core::LineBreak> *breaks);

private:
    IcuLineBreakAnalyzer(const IcuLineBreakAnalyzer &);
    IcuLineBreakAnalyzer &operator=(const IcuLineBreakAnalyzer &);

    UBreakIterator *m_iterator;
};

#endif
