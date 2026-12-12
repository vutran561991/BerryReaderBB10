#include "readingsession.h"

#include <string>

#include "core/readingplan.h"
#include "governorcontrol.h"

namespace core = berryreader::core;

// The open state of ReadingSession: the preparing flag and the user-facing open errors. Split out of
// readingsession.cpp to keep that file under the size limit.

bool ReadingSession::preparing() const
{
    return m_opening || m_firstFramePending;
}

void ReadingSession::updatePreparing()
{
    const bool now = preparing();
    if (now != m_preparingShown) {
        m_preparingShown = now;
        // Opening a book pauses the processing queue's governor.
        GovernorControl::instance().setBookOpening(now);
        emit preparingChanged();
    }
}

QString ReadingSession::errorText(int error)
{
    switch (static_cast<core::ReadingError>(error)) {
    case core::kReadingNoSuchBook:
        return tr("This book is not in the library.");
    case core::kReadingNotReady:
        return tr("This book is not ready to read yet.");
    case core::kReadingNoChapters:
        return tr("This book has no readable chapter.");
    case core::kReadingChapterUnreadable:
        return tr("This chapter cannot be read. Rebuilding the book may fix it.");
    case core::kReadingDatabase:
        return tr("The library database could not be read.");
    case core::kReadingNoReadableText:
        return tr("This book has no readable text.");
    case core::kReadingLayoutFailed:
        return tr("This chapter cannot be displayed.");
    case core::kReadingFilesMissing:
        return tr("The book file is not available. Check the SD card or the folder.");
    case core::kReadingBuilding:
        return tr("This book is being prepared. It opens when it is ready.");
    case core::kReadingBuildFailed:
        return tr("This book could not be prepared. Try again from the library.");
    case core::kReadingUnavailable:
        return tr("The book file is not available. Check the SD card or the folder.");
    case core::kReadingOk:
        break;
    }
    return tr("The book could not be opened.");
}

void ReadingSession::onNativeError(const QString &reason)
{
    if (!m_active) {
        // The built-in sample or a book that was closed meanwhile: not this session's notice.
        return;
    }
    // The page will not come: stop the "preparing" state.
    m_firstFramePending = false;
    updatePreparing();
    const QByteArray bytes = reason.toUtf8();
    const core::ReadingError error =
        core::readingErrorForOpenFail(std::string(bytes.constData(),
                                                  static_cast<std::size_t>(bytes.size())));
    emit failed(errorText(error), core::readingErrorOffersRebuild(error), false);
}
