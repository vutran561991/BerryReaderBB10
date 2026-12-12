#ifndef BERRYREADER_DEVTOOLS_SELFTESTSPIKES_COMMON_H
#define BERRYREADER_DEVTOOLS_SELFTESTSPIKES_COMMON_H

// Debug builds only (BR_DEVTOOLS). Shared helpers of the device spikes.

#include <QtCore/QList>
#include <QtCore/QMutex>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "selftestcase.h"

namespace spike {

/** Monotonic clock in microseconds (clock_gettime CLOCK_MONOTONIC). */
long long monoUs();
/** Wall clock in milliseconds since the epoch (clock_gettime CLOCK_REALTIME). */
long long wallMs();
/** CPU time of the calling thread in microseconds, or -1 when the clock is unavailable. */
long long threadCpuUs();

/** "rc=<n> errno=<n> (<text>)" for a POSIX call result; errno is only read when rc < 0. */
QString rcText(int rc);

/**
 * Collects the lines of one spike. Every line goes to the shared log under the category
 * "spike-<id>" and is kept (bounded) for the test details. Numbers and API names only.
 */
class Log
{
public:
    explicit Log(const QString &id);
    /** Thread-safe: a spike may log from several threads. */
    void add(const QString &line);
    /** Lines joined for the export, cut at about 8000 characters (the log has all lines). */
    QString summary() const;
    int count() const { return m_lines.size(); }

private:
    Log(const Log &);
    Log &operator=(const Log &);

    mutable QMutex m_lock;
    QString m_id;
    QStringList m_lines;
    int m_dropped;
};

/** The MANUAL outcome every spike returns: results are read from the log by a person. */
SelfTestOutcome manual(const Log &log);

/** One removable medium as reported by bps removablemedia (SDK 10.2+). */
struct MediaInfo {
    MediaInfo() : type(-1), presence(-1), mounted(false), busy(false), online(false),
        removable(false), writeProtected(false), formatted(false), readOnly(false), format(-1),
        capacity(-1), freeSpace(-1), manufacturerId(-1), speedClass(-1), labelLength(0) {}
    QString name;
    QString mountPath;
    QString devicePath;
    int type;
    int presence;
    bool mounted, busy, online, removable, writeProtected, formatted, readOnly;
    int format;
    long long capacity, freeSpace;
    int manufacturerId, speedClass;
    int labelLength;   ///< Length only: a label is user text and is not logged.
};

/**
 * Reads removablemedia_get_info() (bps_initialize/bps_shutdown around the call, so it is safe on
 * a worker thread). Returns the bps return code (0 = BPS_SUCCESS); errno in `*err` on failure.
 */
int readRemovableMedia(QList<MediaInfo> *media, int *err);

/** One place where a spike may write generated files. */
struct Volume {
    QString name;   ///< "internal" or "sd".
    QString base;   ///< Spike folder on that volume (created, writable).
    QString how;    ///< How the path was obtained, for the log.
};

/**
 * Finds the writable spike folders: `<sharedFolder>/spike` on internal shared storage and
 * `<sd mount path>/BerryReader-spike` on the SD card (mount path from bps removablemedia, then
 * the well known `/accounts/1000/removable/sdcard`). Logs how each path was found and every
 * attempt that failed. The folders are created; callers remove them with removeTree().
 */
QList<Volume> findVolumes(const QString &sharedFolder, Log *log);

/**
 * Deletes `path` and everything under it without following symbolic links. Refuses (returns
 * false) unless the last path component is "spike" or "BerryReader-spike" or a name that starts
 * with "spike-": a spike never deletes anything else.
 */
bool removeTree(const QString &path);

/** Size and mtime facts of a path via lstat: "size=<n> mtime=<s> mode=<octal>" or an error text. */
QString statText(const QString &path);

} // namespace spike

#endif
