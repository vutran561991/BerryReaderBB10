#include "openrequest.h"

#include <QtCore/QDebug>
#include <QtCore/QUrl>
#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>

OpenRequestHandler::OpenRequestHandler(QObject *parent)
    : QObject(parent)
    , m_manager(new bb::system::InvokeManager(this))
{
    connect(m_manager, SIGNAL(invoked(const bb::system::InvokeRequest&)),
            this, SLOT(onInvoked(const bb::system::InvokeRequest&)));
}

void OpenRequestHandler::onInvoked(const bb::system::InvokeRequest &request)
{
    // Log the action and type, never the URL: it can name a private folder or file.
    qDebug() << "[open] request ignored: the app opens on the library" << request.action()
             << "mime" << request.mimeType() << "scheme" << request.uri().scheme();
}
