#include "importtext.h"

#include <QtCore/QCoreApplication>

#include "core/importpolicy.h"
#include "core/staterror.h"

using namespace berryreader::core;

QString ImportText::errorText(int error)
{
    switch (static_cast<ImportError>(error)) {
    case kImportErrorSourceUnreadable:
        return QCoreApplication::translate("Importer", "The file cannot be read.");
    case kImportErrorSourceEmpty:
        return QCoreApplication::translate("Importer", "The file is empty.");
    case kImportErrorUnsupportedFormat:
        return QCoreApplication::translate("Importer", "This file type is not supported.");
    case kImportErrorNoSpace:
        return QCoreApplication::translate("Importer", "There is not enough free space to import this book.");
    case kImportErrorCopy:
        return QCoreApplication::translate("Importer", "The book could not be copied into the library.");
    case kImportErrorDatabase:
        return QCoreApplication::translate("Importer", "The library database could not be updated.");
    case kImportErrorMove:
        return QCoreApplication::translate("Importer", "The book could not be stored in the library.");
    case kImportErrorProtected:
        return QCoreApplication::translate("Importer", "This book is protected (DRM or a password) and cannot be opened.");
    case kImportErrorTooLarge:
        return QCoreApplication::translate("Importer", "This book is too large to be opened safely.");
    case kImportErrorInvalidBook:
        return QCoreApplication::translate("Importer", "This book file is damaged or not a valid book.");
    case kImportErrorUnpack:
        return QCoreApplication::translate("Importer", "The book could not be unpacked into the library.");
    case kImportErrorNoSuchBook:
        return QCoreApplication::translate("Importer", "This book is not in the library.");
    case kImportErrorNoOriginal:
        return QCoreApplication::translate("Importer", "The original file of this book is missing, so it cannot be rebuilt.");
    case kImportErrorNone:
        break;
    }
    return QCoreApplication::translate("Importer", "The import failed.");
}

QString ImportText::stateErrorText(const QString &code)
{
    const StateError kind = parseStateError(code.toUtf8().constData());
    switch (kind) {
    case kStateErrorNone:
        return QString();
    case kStateErrorInterrupted:
        return QCoreApplication::translate("Importer", "The import was interrupted before it finished. Rebuild the book or import it again.");
    case kStateErrorCancelled:
        return QCoreApplication::translate("Importer", "The import was cancelled.");
    case kStateErrorInvalidBook:
    case kStateErrorProtected:
    case kStateErrorTooLarge:
    case kStateErrorUnpack:
    case kStateErrorDatabase:
    case kStateErrorMove:
        return errorText(importErrorForStateError(kind));
    case kStateErrorUnknown:
        break;
    }
    return QCoreApplication::translate("Importer", "The import failed.");
}
