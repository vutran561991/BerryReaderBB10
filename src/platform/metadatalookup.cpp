#include "metadatalookup.h"

#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QUrl>

#include "core/metadatamerge.h"
#include "openlibraryworker.h"
#include "preferencerepository.h"

using namespace berryreader::core;

namespace {

const char *const kPreferenceKey = "metadata.openlibrary";
const char *const kOn = "on";
const char *const kOff = "off";

} // namespace

MetadataLookup::MetadataLookup(const QString &storageRoot, QObject *parent)
    : QObject(parent)
    , m_worker(new OpenLibraryWorker(storageRoot))
    , m_preferences(0)
    , m_enabled(false)
    , m_busy(false)
    , m_searching(false)
    , m_token(0)
    , m_previewReady(false)
{
    m_worker->moveToThread(&m_thread);
    // Different thread affinity, so these connections are queued.
    connect(m_worker, SIGNAL(lookupFinished(int, int, QVariantList, int)),
            this, SLOT(onLookupFinished(int, int, QVariantList, int)));
    connect(m_worker, SIGNAL(previewReady(int, int, QVariantList, QString, int)),
            this, SLOT(onPreviewReady(int, int, QVariantList, QString, int)));
    connect(m_worker, SIGNAL(applied(int, int, int, int, QString)),
            this, SLOT(onApplied(int, int, int, int, QString)));
}

MetadataLookup::~MetadataLookup()
{
    // A thread that never started has nothing to stop (a blocking call into it would wait forever).
    if (m_thread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
    delete m_worker;
}

void MetadataLookup::initialize(PreferenceRepository *preferences)
{
    m_preferences = preferences;
    QString stored;
    // Missing, unreadable or anything but "on" means off: the safe default.
    m_enabled = m_preferences && m_preferences->get(kPreferenceKey, &stored) &&
                stored == QLatin1String(kOn);
    qDebug() << "[metadata] Open Library lookups" << (m_enabled ? "on" : "off");
}

void MetadataLookup::ensureThread()
{
    if (!m_thread.isRunning()) {
        m_thread.start(QThread::LowPriority);
    }
}

bool MetadataLookup::enabled() const { return m_enabled; }
bool MetadataLookup::busy() const { return m_busy; }
QString MetadataLookup::message() const { return m_message; }
QVariantList MetadataLookup::candidates() const { return m_candidates; }
bool MetadataLookup::previewReady() const { return m_previewReady; }
QVariantList MetadataLookup::proposals() const { return m_proposals; }
QString MetadataLookup::coverNote() const { return m_coverNote; }

QString MetadataLookup::coverPreviewUrl() const
{
    return m_coverPreview.isEmpty() ? QString() : QUrl::fromLocalFile(m_coverPreview).toString();
}

void MetadataLookup::setEnabled(bool enabled)
{
    if (enabled == m_enabled) {
        return;
    }
    if (enabled && !m_preferences) {
        qWarning() << "[metadata] no database: the setting cannot be stored, it stays off";
        emit settingChanged();
        return;
    }
    if (m_preferences && !m_preferences->set(kPreferenceKey, enabled ? kOn : kOff) && enabled) {
        emit settingChanged();
        return;   // not stored: stays off
    }
    m_enabled = enabled;
    qDebug() << "[metadata] Open Library lookups turned" << (enabled ? "on" : "off");
    if (!enabled) {
        cancel();
    }
    emit settingChanged();
}

void MetadataLookup::setBusy(bool busy, const QString &message)
{
    m_busy = busy;
    m_message = message;
    emit stateChanged();
}

void MetadataLookup::clearPreview()
{
    m_previewReady = false;
    m_proposals.clear();
    m_coverPreview.clear();
    m_coverNote.clear();
    emit previewChanged();
}

void MetadataLookup::lookup(const QString &bookId)
{
    if (!m_enabled || m_busy || bookId.isEmpty()) {
        return;
    }
    ensureThread();
    ++m_token;
    m_searching = true;
    m_bookId = bookId;
    m_candidates.clear();
    emit candidatesChanged();
    clearPreview();
    setBusy(true, tr("Searching Open Library..."));
    QMetaObject::invokeMethod(m_worker, "lookup", Qt::QueuedConnection, Q_ARG(int, m_token),
                              Q_ARG(QString, bookId), Q_ARG(bool, m_enabled));
}

void MetadataLookup::choose(int index)
{
    if (!m_enabled || m_searching || index < 0 || index >= m_candidates.size()) {
        return;
    }
    ++m_token;   // a preview of another candidate that is still loading is ignored
    clearPreview();
    setBusy(true, tr("Loading the details..."));
    QMetaObject::invokeMethod(m_worker, "preview", Qt::QueuedConnection, Q_ARG(int, m_token),
                              Q_ARG(int, index));
}

void MetadataLookup::apply(bool title, bool author, bool isbn, bool language, bool cover)
{
    if (!m_enabled || m_busy || !m_previewReady) {
        return;
    }
    unsigned mask = 0;
    mask |= title ? fieldBit(kMetadataTitle) : 0u;
    mask |= author ? fieldBit(kMetadataAuthor) : 0u;
    mask |= isbn ? fieldBit(kMetadataIsbn) : 0u;
    mask |= language ? fieldBit(kMetadataLanguage) : 0u;
    const bool useCover = cover && !m_coverPreview.isEmpty();
    if (mask == 0 && !useCover) {
        setBusy(false, tr("Nothing was chosen, so nothing was changed."));
        return;
    }
    ++m_token;
    setBusy(true, tr("Saving..."));
    QMetaObject::invokeMethod(m_worker, "apply", Qt::QueuedConnection, Q_ARG(int, m_token),
                              Q_ARG(int, static_cast<int>(mask)), Q_ARG(bool, useCover));
}

void MetadataLookup::cancel()
{
    ++m_token;   // an answer to an older request is ignored from now on
    m_searching = false;
    if (m_thread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, "cancel", Qt::QueuedConnection);
    }
    m_candidates.clear();
    emit candidatesChanged();
    clearPreview();
    setBusy(false, QString());
}

QString MetadataLookup::textFor(int result, int waitSeconds)
{
    switch (static_cast<OpenLibraryWorker::Result>(result)) {
    case OpenLibraryWorker::kOk:
        return QString();
    case OpenLibraryWorker::kDisabled:
        return tr("Open Library lookups are off. Turn them on in Settings.");
    case OpenLibraryWorker::kNoBook:
        return tr("This book is not in the library, or it is being processed.");
    case OpenLibraryWorker::kNothingToFind:
        return tr("The book has no title or ISBN to search for. Enter one on the edit page first.");
    case OpenLibraryWorker::kNoResults:
        return tr("Open Library has no match for this book.");
    case OpenLibraryWorker::kOffline:
        return tr("Open Library could not be reached. Check the network connection and try again.");
    case OpenLibraryWorker::kTimeout:
        return tr("Open Library did not answer in time. Try again later.");
    case OpenLibraryWorker::kTls:
        return tr("A secure connection to Open Library could not be made, so nothing was loaded. The device may not trust the site's certificate. Your book details were not changed.");
    case OpenLibraryWorker::kBusy:
        return waitSeconds > 0
            ? tr("Open Library is busy. Try again in %1 seconds.").arg(waitSeconds)
            : tr("Open Library is busy. Try again in a few minutes.");
    case OpenLibraryWorker::kBadAnswer:
        return tr("Open Library sent an answer that cannot be used.");
    case OpenLibraryWorker::kServerError:
        return tr("Open Library reported an error. Try again later.");
    case OpenLibraryWorker::kDatabase:
        return tr("The library database could not be read or updated.");
    case OpenLibraryWorker::kRefusedField:
        return tr("A chosen value is not valid, so nothing was changed.");
    }
    return tr("The lookup failed.");
}

void MetadataLookup::onLookupFinished(int token, int result, const QVariantList &candidates,
                                      int waitSeconds)
{
    if (token != m_token) {
        return;
    }
    m_searching = false;
    m_candidates = candidates;
    emit candidatesChanged();
    QString text = textFor(result, waitSeconds);
    if (result == OpenLibraryWorker::kOk) {
        text = tr("Choose the matching book. You can check every change before it is saved.");
    }
    setBusy(false, text);
}

void MetadataLookup::onPreviewReady(int token, int result, const QVariantList &proposals,
                                    const QString &coverPreview, int coverResult)
{
    if (token != m_token) {
        return;
    }
    if (result != OpenLibraryWorker::kOk) {
        setBusy(false, textFor(result, 0));
        return;
    }
    m_proposals = proposals;
    m_coverPreview = coverPreview;
    m_coverNote.clear();
    if (coverPreview.isEmpty() && coverResult != OpenLibraryWorker::kNoResults) {
        m_coverNote = tr("The cover could not be loaded: %1").arg(textFor(coverResult, 0));
    }
    m_previewReady = true;
    emit previewChanged();
    setBusy(false, tr("Tick the changes to keep. Nothing is saved until you confirm."));
}

void MetadataLookup::onApplied(int token, int result, int coverResult, int editResult,
                               const QString &bookId)
{
    // The refused step's code is logged by the worker; the user gets the translated text.
    Q_UNUSED(editResult);
    // The fields were written whatever the page did since (a cancel or a new lookup only drops
    // the message below), so the edit page and the library must reload them.
    if (result == OpenLibraryWorker::kOk) {
        emit bookUpdated(bookId);
    }
    if (token != m_token) {
        return;
    }
    const bool ok = result == OpenLibraryWorker::kOk && coverResult == OpenLibraryWorker::kOk;
    QString text;
    if (ok) {
        text = tr("The chosen details were saved.");
    } else if (result == OpenLibraryWorker::kOk) {
        text = tr("The details were saved, but the cover could not be stored.");
    } else {
        text = textFor(result, 0);
    }
    // The downloaded cover was used or removed by the worker either way.
    clearPreview();
    setBusy(false, text);
    emit applyFinished(bookId, ok);
}
