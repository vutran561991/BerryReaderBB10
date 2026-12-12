#include "openlibraryworker.h"

#include <QtCore/QDebug>
#include <QtCore/QFileInfo>

#include <string>

#include "bookeditworker.h"
#include "bookrepository.h"
#include "core/importpolicy.h"
#include "core/jsonvalue.h"
#include "core/metadatamerge.h"
#include "core/requestpacing.h"
#include "importjob.h"
#include "metadatapreview.h"
#include "openlibraryclient.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "metadata";

std::string bytes(const QByteArray &data)
{
    return std::string(data.constData(), static_cast<std::size_t>(data.size()));
}

std::string utf8(const QString &text)
{
    return bytes(text.toUtf8());
}

} // namespace

OpenLibraryWorker::OpenLibraryWorker(const QString &storageRoot)
    : QObject(0)
    , m_paths(storageRoot)
    , m_database(kConnection)
    , m_client(0)
    , m_phase(kIdle)
    , m_token(0)
    , m_step(0)
    , m_searchResults(0)
    , m_stepError(kOk)
    , m_waitSeconds(0)
    , m_previewIndex(-1)
{
}

const char *OpenLibraryWorker::resultName(Result result)
{
    switch (result) {
    case kOk: return "ok";
    case kDisabled: return "disabled";
    case kNoBook: return "no_book";
    case kNothingToFind: return "nothing_to_find";
    case kNoResults: return "no_results";
    case kOffline: return "offline";
    case kTimeout: return "timeout";
    case kTls: return "tls";
    case kBusy: return "busy";
    case kBadAnswer: return "bad_answer";
    case kServerError: return "server_error";
    case kDatabase: return "database";
    case kRefusedField: return "refused_field";
    }
    return "unknown";
}

bool OpenLibraryWorker::ensureDatabase()
{
    QString error;
    if (m_database.isOpen() || m_database.open(m_paths.databaseFile(), &error)) {
        return true;
    }
    qWarning() << "[metadata] cannot open the database:" << error;
    return false;
}

void OpenLibraryWorker::ensureClient()
{
    if (!m_client) {
        m_client = new OpenLibraryClient(this);
        m_client->setCacheConnection(m_database.connectionName());
        connect(m_client, SIGNAL(done()), this, SLOT(onClientDone()));
    }
}

bool OpenLibraryWorker::readStored(EditableFields *stored, QString *locked)
{
    BookRecord record;
    bool found = false;
    QString error;
    if (!isValidBookId(utf8(m_bookId)) ||
        !BookRepository(m_database.connectionName()).findById(m_bookId, &found, &record, &error) ||
        !found || !isBookEditable(record.state)) {
        if (!error.isEmpty()) {
            qWarning() << "[metadata] cannot read the book:" << error;
        }
        return false;
    }
    stored->title = utf8(record.title);
    stored->author = utf8(record.author);
    stored->isbn = utf8(record.isbn);
    stored->language = utf8(record.language);
    *locked = record.metadataLockedFields;
    return true;
}

void OpenLibraryWorker::lookup(int token, const QString &bookId, bool networkAllowed)
{
    cancel();
    m_token = token;
    m_bookId = bookId;
    m_candidates.clear();
    m_previewIndex = -1;
    if (!networkAllowed) {
        // Defence in depth: the UI never asks while the setting is off.
        emit lookupFinished(token, kDisabled, QVariantList(), 0);
        return;
    }
    if (!ensureDatabase()) {
        emit lookupFinished(token, kDatabase, QVariantList(), 0);
        return;
    }
    QString locked;
    if (!readStored(&m_stored, &locked)) {
        emit lookupFinished(token, kNoBook, QVariantList(), 0);
        return;
    }
    m_steps = planLookup(m_stored);
    if (m_steps.empty()) {
        emit lookupFinished(token, kNothingToFind, QVariantList(), 0);
        return;
    }
    ensureClient();
    m_step = -1;
    m_searchResults = 0;
    m_stepError = kOk;
    m_waitSeconds = 0;
    m_phase = kLookingUp;
    qDebug() << "[metadata] lookup" << bookId.left(8) << "steps" << static_cast<int>(m_steps.size());
    nextStep();
}

void OpenLibraryWorker::nextStep()
{
    ++m_step;
    while (m_step < static_cast<int>(m_steps.size()) &&
           skipLookupStep(m_steps[m_step].kind, m_searchResults)) {
        ++m_step;
    }
    if (m_step >= static_cast<int>(m_steps.size())) {
        finishLookup(m_candidates.empty() ? (m_stepError != kOk ? m_stepError : kNoResults) : kOk,
                     m_waitSeconds);
        return;
    }
    m_client->get(QString::fromLatin1(m_steps[m_step].url.c_str()), kMaxJsonResponseBytes, true);
}

OpenLibraryWorker::Result OpenLibraryWorker::resultForOutcome(int outcome)
{
    switch (static_cast<OpenLibraryClient::Outcome>(outcome)) {
    case OpenLibraryClient::kOk:
    case OpenLibraryClient::kNotFound:
    case OpenLibraryClient::kCancelled:
        return kOk;
    case OpenLibraryClient::kBusy:
        return kBusy;
    case OpenLibraryClient::kTimeout:
        return kTimeout;
    case OpenLibraryClient::kTls:
        return kTls;
    case OpenLibraryClient::kNetwork:
        return kOffline;
    case OpenLibraryClient::kTooLarge:
    case OpenLibraryClient::kRefused:
        return kBadAnswer;
    case OpenLibraryClient::kHttpError:
        return kServerError;
    }
    return kServerError;
}

void OpenLibraryWorker::onClientDone()
{
    if (m_phase == kLookingUp) {
        handleLookupAnswer();
    } else if (m_phase == kFetchingCover) {
        handleCoverAnswer();
    }
}

void OpenLibraryWorker::handleLookupAnswer()
{
    const LookupStep &step = m_steps[m_step];
    const OpenLibraryClient::Outcome outcome = m_client->outcome();
    qDebug() << "[metadata] step" << m_step << "outcome" << OpenLibraryClient::outcomeName(outcome)
             << "status" << m_client->status() << "cached" << m_client->fromCache()
             << "requests" << m_client->requestsSent() << "detail" << m_client->detail();
    if (outcome == OpenLibraryClient::kOk) {
        const QByteArray body = m_client->body();
        JsonValue root;
        JsonLimits limits;
        limits.maxBytes = static_cast<std::size_t>(kMaxJsonResponseBytes);
        const JsonError parsed = parseJson(bytes(body), limits, &root);
        if (parsed != kJsonOk) {
            qWarning() << "[metadata] answer is not usable JSON:" << jsonErrorName(parsed);
            m_stepError = kBadAnswer;
        } else {
            if (!m_client->fromCache()) {
                m_client->remember(QString::fromLatin1(step.url.c_str()), body);
            }
            if (step.kind == kStepIsbn) {
                MetadataCandidate candidate;
                if (mapEditionRecord(root, m_stored.isbn, &candidate)) {
                    m_candidates.push_back(candidate);
                }
            } else {
                m_searchResults += mapSearchResults(root, kMaxLookupCandidates, &m_candidates);
            }
        }
        nextStep();
        return;
    }
    if (outcome == OpenLibraryClient::kNotFound) {
        nextStep();
        return;
    }
    // A network, TLS, timeout or busy answer would repeat for the next step: stop here.
    m_waitSeconds = static_cast<int>(m_client->waitSeconds());
    finishLookup(m_candidates.empty() ? resultForOutcome(outcome) : kOk, m_waitSeconds);
}

void OpenLibraryWorker::finishLookup(Result result, int waitSeconds)
{
    m_phase = kIdle;
    rankCandidates(m_stored, &m_candidates);
    QVariantList list;
    for (std::size_t i = 0; i < m_candidates.size(); ++i) {
        list << metadatapreview::candidateMap(m_candidates[i]);
    }
    qDebug() << "[metadata] lookup ended:" << resultName(result) << "candidates" << list.size();
    emit lookupFinished(m_token, result, list, waitSeconds);
}

void OpenLibraryWorker::preview(int token, int index)
{
    if (token < m_token || m_phase == kLookingUp || index < 0 ||
        index >= static_cast<int>(m_candidates.size())) {
        return;
    }
    m_token = token;
    if (m_phase == kFetchingCover) {
        m_client->cancel();   // another candidate was chosen while the cover was loading
        m_phase = kIdle;
    }
    clearStaging();
    m_previewIndex = index;
    EditableFields stored;
    QString locked;
    if (!ensureDatabase() || !readStored(&stored, &locked)) {
        emit previewReady(token, kNoBook, QVariantList(), QString(), kNoBook);
        return;
    }
    // Compared with the values stored now, not those of the lookup: the book may have changed.
    m_stored = stored;
    FieldProposal rows[kMetadataFieldCount];
    proposeFields(stored, utf8(locked), m_candidates[index].fields, rows);
    m_proposals = metadatapreview::proposalList(rows);
    const std::string url = coverImageUrl(m_candidates[index].coverId);
    if (url.empty()) {
        sendPreview(kNoResults);
        return;
    }
    ensureClient();
    m_phase = kFetchingCover;
    m_client->get(QString::fromLatin1(url.c_str()), kMaxCoverResponseBytes, false);
}

void OpenLibraryWorker::handleCoverAnswer()
{
    m_phase = kIdle;
    const OpenLibraryClient::Outcome outcome = m_client->outcome();
    qDebug() << "[metadata] cover outcome" << OpenLibraryClient::outcomeName(outcome)
             << "status" << m_client->status() << "detail" << m_client->detail();
    if (outcome != OpenLibraryClient::kOk) {
        sendPreview(outcome == OpenLibraryClient::kNotFound ? kNoResults : resultForOutcome(outcome));
        return;
    }
    // The image is untrusted: stored in staging, then checked and decoded with the limits of a
    // user cover (size, JPEG/PNG/GIF by content, CoverWriter's pixel cap).
    QString file;
    QString thumb;
    QString error;
    bool writeFailed = false;
    if (!metadatapreview::storeCoverPreview(m_paths, m_bookId, m_client->body(), &file, &thumb,
                                            &writeFailed, &error)) {
        qWarning() << "[metadata] cover image refused:" << error;
        sendPreview(writeFailed ? kDatabase : kBadAnswer);
        return;
    }
    m_coverFile = file;
    m_coverPreview = thumb;
    sendPreview(kOk);
}

void OpenLibraryWorker::sendPreview(Result coverResult)
{
    emit previewReady(m_token, kOk, m_proposals, m_coverPreview, coverResult);
}

void OpenLibraryWorker::apply(int token, int fieldMask, bool useCover)
{
    if (token < m_token || m_phase != kIdle || m_previewIndex < 0 ||
        m_previewIndex >= static_cast<int>(m_candidates.size())) {
        return;
    }
    m_token = token;
    QString error;
    BookEditResult edit = kEditOk;
    Result result = kOk;
    Result coverResult = kOk;
    if (!ensureDatabase()) {
        result = kDatabase;
    } else {
        edit = BookEditWorker::applyFetchedDetails(m_database.connectionName(), m_bookId,
                                                   m_candidates[m_previewIndex].fields,
                                                   static_cast<unsigned>(fieldMask), &error);
        if (edit == kEditNoSuchBook || edit == kEditBookBusy) {
            result = kNoBook;
        } else if (edit == kEditDatabase) {
            result = kDatabase;
        } else if (edit != kEditOk) {
            result = kRefusedField;
        }
        if (result == kOk && useCover && !m_coverFile.isEmpty()) {
            const BookEditResult cover = BookEditWorker::setUserCover(
                m_paths, m_database.connectionName(), m_bookId, m_coverFile, &error, "openlibrary");
            if (cover != kEditOk) {
                coverResult = cover == kEditDatabase ? kDatabase : kBadAnswer;
                edit = cover;
            }
        }
    }
    if (result != kOk || coverResult != kOk) {
        qWarning() << "[metadata] apply:" << resultName(result) << resultName(coverResult)
                   << bookEditResultName(edit) << error;
    }
    clearStaging();
    emit applied(token, result, coverResult, edit, m_bookId);
}

void OpenLibraryWorker::cancel()
{
    if (m_client) {
        m_client->cancel();
    }
    m_phase = kIdle;
    clearStaging();
}

void OpenLibraryWorker::clearStaging()
{
    m_coverFile.clear();
    m_coverPreview.clear();
    const QString staging = m_paths.metadataStagingDirectory(m_bookId);
    if (!staging.isEmpty() && QFileInfo(staging).exists()) {
        ImportJob::removeTree(staging);
    }
}

void OpenLibraryWorker::shutdown()
{
    cancel();
    delete m_client;
    m_client = 0;
    m_database.close();
}
