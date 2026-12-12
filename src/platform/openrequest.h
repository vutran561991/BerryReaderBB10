#ifndef BERRYREADER_PLATFORM_OPENREQUEST_H
#define BERRYREADER_PLATFORM_OPENREQUEST_H

#include <QtCore/QObject>

namespace bb { namespace system { class InvokeManager; class InvokeRequest; } }

/**
 * Receives "open this file" requests from other apps. The invoke target declared in
 * bar-descriptor.xml makes BerryReader a candidate for opening book files. The app
 * never copies a book and never imports a file it was handed: "Open with" only brings the app to
 * the library and the request is ignored (the library finds books by scanning its folders). This
 * class only logs that a request arrived, never the file. UI thread only.
 */
class OpenRequestHandler : public QObject
{
    Q_OBJECT

public:
    /** Connects to the system's invocation service so that a launch request is consumed. */
    explicit OpenRequestHandler(QObject *parent = 0);

private Q_SLOTS:
    void onInvoked(const bb::system::InvokeRequest &request);

private:
    bb::system::InvokeManager *m_manager;
};

#endif
