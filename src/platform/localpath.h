#ifndef BERRYREADER_PLATFORM_LOCALPATH_H
#define BERRYREADER_PLATFORM_LOCALPATH_H

#include <QtCore/QString>

/**
 * Turns a file chosen in a FilePicker (or sent by another app) into a plain file system path.
 * The SDK documents FilePicker::selectedFiles as absolute paths, but a picker or an invocation
 * may also hand over a "file:///accounts/..." URL, so
 * a `file://` URL (any letter case) is converted with QUrl::toLocalFile (percent-decoded). Any
 * other text, including an empty string, is returned unchanged; the caller still validates it.
 *
 * @param value the picker value: a path or a file:// URL
 * @return the local path
 */
QString localPathFromPickerValue(const QString &value);

#endif
