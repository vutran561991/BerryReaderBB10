#ifndef BERRYREADER_PLATFORM_SCANTHROTTLE_H
#define BERRYREADER_PLATFORM_SCANTHROTTLE_H

#include <QtCore/QAtomicInt>

/**
 * The pacing hook of the library scan and of file hashing (the scan and
 * the SHA-256 work run "under the governor"). The scanner calls afterSlice() after each bounded
 * slice of work (about 1 MiB hashed, one file registered, one folder listed); the implementation
 * may block to keep the work under its CPU budget or while a pause condition holds, and returns
 * false when the scan must stop (shutdown, "pause all" turned into a cancel). GovernedScanThrottle is the
 * resource-governor implementation (governedpacer.h); a null hook means "no
 * pacing, only the cancel flag" (tests).
 *
 * Called on the scan thread only.
 */
class IScanThrottle
{
public:
    virtual ~IScanThrottle() {}

    /** Called between slices. Returns false when the work must stop now. */
    virtual bool afterSlice() = 0;

    /**
     * A stretch of governed work starts on the calling thread (a scan, one added file). `cancel` is
     * the caller's stop flag (may be null); the throttle looks at it while it waits. Default: nothing.
     */
    virtual void beginWork(const QAtomicInt *cancel) { (void)cancel; }
    /** The stretch of work ended (also when it was cancelled). Default: nothing. */
    virtual void endWork() {}
};

#endif
