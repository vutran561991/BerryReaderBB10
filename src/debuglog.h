#ifndef BERRYREADER_DEBUGLOG_H
#define BERRYREADER_DEBUGLOG_H

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QString>

/**
 * On-device diagnostics for builds that are installed without an IDE.
 *
 * Every qDebug/qWarning/qCritical message (C++ and QML console.log) is appended
 * to a plain-text log file, so a tester can copy it off the device over USB or
 * Wi-Fi storage. The same folder receives screenshots taken from QML.
 *
 * Folder: shared/documents/BerryReader when the access_shared permission is
 * granted, otherwise the app-private data/ folder.
 */
class DebugLog : public QObject
{
    Q_OBJECT
    /** Absolute folder that holds the log file and screenshots. */
    Q_PROPERTY(QString folder READ folder CONSTANT)
    /** Absolute path of the current log file. */
    Q_PROPERTY(QString logFile READ logFile CONSTANT)

public:
    explicit DebugLog(QObject *parent = 0);

    /** Chooses the output folder and installs the Qt message handler. Call once, early. */
    static void install();

    QString folder() const;
    QString logFile() const;

    /** Writes one line tagged with a category, e.g. log("input", "Space pressed"). */
    Q_INVOKABLE void log(const QString &category, const QString &message);

    /**
     * Action trace of a Passport run: writes `[act] <what>` when the build defines
     * BR_DEVTOOLS and does nothing in a release build. One line per user action or measured state;
     * `what` carries ids, lengths, counts, enum names, sizes and colours only, never a title, an
     * author, book or search text, a file name or a path. QML calls it in every build.
     */
    Q_INVOKABLE void act(const QString &what);

    /** Same as log(), usable without an instance (e.g. from PerfTimer). Thread-safe. */
    static void write(const QString &category, const QString &message);

    /** Milliseconds since install() ran, i.e. since the start of main(). */
    static qint64 msSinceStart();

    /** Returns a new, unique "file://" URL for a JPEG screenshot in the log folder. */
    Q_INVOKABLE QString nextScreenshotUrl() const;

    /** Logs the result of a QML screenshot call and returns whether the file exists. */
    Q_INVOKABLE bool reportScreenshot(const QString &resultPath);
};

/**
 * Scope timer for the `perf` log category. On destruction it writes
 * `[perf] <name> ms=<n>`. Measurements come only from running code; nothing
 * is estimated. Use around one operation: { PerfTimer t("import.copy"); ... }
 */
class PerfTimer
{
public:
    explicit PerfTimer(const QString &name);
    ~PerfTimer();

    /** Milliseconds elapsed so far. */
    qint64 elapsedMs() const;

private:
    Q_DISABLE_COPY(PerfTimer)
    QString m_name;
    QElapsedTimer m_timer;
};

/**
 * C++ side of the action trace: writes `[act] <message>` in a BR_DEVTOOLS build and compiles to
 * nothing otherwise (the argument is not even evaluated). Same privacy rule as DebugLog::act().
 */
#ifdef BR_DEVTOOLS
#define BR_ACT(message) DebugLog::write(QLatin1String("act"), (message))
#else
#define BR_ACT(message) ((void)0)
#endif

#endif
