#include "readerviewport.h"

#include "nativereaderviewport.h"

namespace core = berryreader::core;

ReaderViewport::ReaderViewport(NativeReaderViewport *nativeViewport, QObject *parent)
    : QObject(parent)
    , m_native(nativeViewport)
    , m_nativeSurface(QString::fromLatin1("cpu"))
{
    if (m_native) {
        // Signal-to-signal: the facade re-emits what the renderer reports, with the same arguments.
        connect(m_native, SIGNAL(ready(int)), this, SIGNAL(ready(int)));
        connect(m_native, SIGNAL(moved(int, int, int, bool, QString)),
                this, SIGNAL(moved(int, int, int, bool, QString)));
        connect(m_native, SIGNAL(progressChanged(int)), this, SIGNAL(progressChanged(int)));
        connect(m_native, SIGNAL(bookMoved(int, int)), this, SIGNAL(bookMoved(int, int)));
        connect(m_native, SIGNAL(anchorReported(int, QString)),
                this, SIGNAL(anchorReported(int, QString)));
        connect(m_native, SIGNAL(openFailed(QString)), this, SIGNAL(nativeError(QString)));
        connect(m_native, SIGNAL(layoutCacheCleared(bool, int)),
                this, SIGNAL(layoutCacheCleared(bool, int)));
        connect(m_native, SIGNAL(lowMemory()), this, SIGNAL(lowMemory()));
        connect(m_native, SIGNAL(stylePreviewRendered(int, QByteArray, int, int)),
                this, SIGNAL(stylePreviewRendered(int, QByteArray, int, int)));
        connect(m_native, SIGNAL(linkActivated(int, qulonglong, qulonglong)),
                this, SIGNAL(linkActivated(int, qulonglong, qulonglong)));
        m_native->setSurfaceBackend(m_nativeSurface);
    }
}

ReaderViewport::~ReaderViewport()
{
    detach();
}

void ReaderViewport::attachNativeControls(QObject *cpuImageView, QObject *gpuForeignWindow)
{
    if (m_native) {
        m_native->attachControls(cpuImageView, gpuForeignWindow);
    }
}

void ReaderViewport::detach()
{
    if (m_native) {
        m_native->detach();
    }
}

void ReaderViewport::loadSample()
{
    if (m_native) {
        m_native->loadSample();
    }
}

bool ReaderViewport::openBbifBook(const QString &bookId, const QString &generation,
                                  const QStringList &chapterHrefs, int spineIndex,
                                  const core::BbifAnchor *restore, bool atEnd,
                                  const QString &fragment)
{
    return m_native && m_native->openBbifBook(bookId, generation, chapterHrefs, spineIndex,
                                              restore, atEnd, fragment);
}

bool ReaderViewport::goToBbifChapter(int spineIndex, const core::BbifAnchor *restore,
                                     bool atEnd, const QString &fragment)
{
    return m_native && m_native->goToBbifChapter(spineIndex, restore, atEnd, fragment);
}

void ReaderViewport::closeBook()
{
    if (m_native) {
        m_native->closeBook();
    }
}

void ReaderViewport::goToFragment(const QString &fragment)
{
    if (m_native) {
        m_native->goToFragment(fragment);
    }
}

bool ReaderViewport::goToAnchor(const core::Anchor &target)
{
    return m_native && m_native->goToAnchor(target);
}

void ReaderViewport::setBookProgress(const std::vector<unsigned long> &chapterCodepoints)
{
    if (m_native) {
        m_native->setBookProgress(chapterCodepoints);
    }
}

bool ReaderViewport::goToBbifAnchor(const core::BbifAnchor &target)
{
    return m_native && m_native->goToBbifAnchor(target);
}

bool ReaderViewport::hasLinkAt(int x, int y) const
{
    return m_native && m_native->hasLinkAt(x, y);
}

bool ReaderViewport::followLinkAt(int x, int y)
{
    return m_native && m_native->followLinkAt(x, y);
}

void ReaderViewport::move(int dir)
{
    if (m_native) {
        m_native->move(dir);
    }
}

void ReaderViewport::scrollBy(int deltaY)
{
    if (m_native) {
        m_native->scrollBy(deltaY);
    }
}

void ReaderViewport::goTo(int offset)
{
    if (m_native) {
        m_native->goTo(offset);
    }
}

void ReaderViewport::requestAnchor()
{
    if (m_native) {
        m_native->requestAnchor();
    }
}

void ReaderViewport::applyStyle(const core::ReaderStyle &style)
{
    if (m_native) {
        m_native->applyStyle(style);
    }
}

void ReaderViewport::setFont(const core::FontSelection &font)
{
    if (m_native) {
        m_native->setFont(font);
    }
}

QString ReaderViewport::fontConfigKey() const
{
    return m_native ? m_native->fontConfigKey() : QString();
}

void ReaderViewport::setMode(bool paged)
{
    if (m_native) {
        m_native->setMode(paged);
    }
}

bool ReaderViewport::pageReady() const
{
    return m_native && m_native->pageReady();
}

void ReaderViewport::relayout()
{
    if (m_native) {
        m_native->relayout();
    }
}

void ReaderViewport::setViewportSize(int width, int height)
{
    if (m_native) {
        m_native->setViewportSize(width, height);
    }
}

void ReaderViewport::renderStylePreview(const core::ReaderStyle &style,
                                        const core::FontSelection &font, int width, int height)
{
    if (m_native) {
        m_native->renderStylePreview(style, font, width, height);
    }
}

void ReaderViewport::cancelStylePreview()
{
    if (m_native) {
        m_native->cancelStylePreview();
    }
}

void ReaderViewport::setNativeSurface(const QString &surface)
{
    const QString norm = (surface == QLatin1String("gpu")) ? "gpu" : "cpu";
    if (norm == m_nativeSurface) {
        return;
    }
    m_nativeSurface = norm;
    if (m_native) {
        m_native->setSurfaceBackend(m_nativeSurface);
    }
    emit nativeSurfaceChanged();
}

void ReaderViewport::setPerformanceProfile(const QString &profile)
{
    if (m_native) {
        m_native->setPerformanceProfile(profile);
    }
}

void ReaderViewport::setSmoothPageStep(bool on)
{
    if (m_native) {
        m_native->setSmoothPageStep(on);
    }
}

const core::Anchor &ReaderViewport::currentAnchor() const
{
    static const core::Anchor emptyAnchor;
    return m_native ? m_native->currentAnchor() : emptyAnchor;
}

core::BbifAnchor ReaderViewport::currentBbifAnchor() const
{
    return m_native ? m_native->currentBbifAnchor() : core::BbifAnchor();
}

bool ReaderViewport::hasBbifAnchor() const
{
    return m_native && m_native->hasBbifAnchor();
}

void ReaderViewport::clearLayoutCache()
{
    if (m_native) {
        m_native->clearLayoutCache();
    } else {
        emit layoutCacheCleared(true, 0);
    }
}
