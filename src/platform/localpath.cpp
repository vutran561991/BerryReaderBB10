#include "localpath.h"

#include <QtCore/QUrl>

QString localPathFromPickerValue(const QString &value)
{
    return value.startsWith(QLatin1String("file://"), Qt::CaseInsensitive) ? QUrl(value).toLocalFile()
                                                                            : value;
}
