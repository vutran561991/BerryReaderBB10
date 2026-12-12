#include "debuglog.h"

#include "core/perfformat.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QTextStream>
#include <QtCore/QUrl>
#include <QtCore/QtGlobal>

#include <stdio.h>
#include <stdlib.h>

namespace {

QString g_folder;
QString g_logFile;
QMutex g_mutex;
QElapsedTimer g_startTimer;

/** Keeps a single log from filling shared storage: roll over once it passes 2 MB. */
const qint64 kMaxLogBytes = 2 * 1024 * 1024;

QString timestamp()
{
    return QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss.zzz");
}

void appendLine(const QString &line)
{
    QMutexLocker lock(&g_mutex);
    // stderr still reaches slog2 for anyone attached with SDK tools.
    fprintf(stderr, "%s\n", line.toUtf8().constData());
    if (g_logFile.isEmpty()) {
        return;
    }
    QFileInfo info(g_logFile);
    if (info.exists() && info.size() > kMaxLogBytes) {
        QFile::remove(g_logFile + ".1");
        QFile::rename(g_logFile, g_logFile + ".1");
    }
    QFile file(g_logFile);
    if (file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&file);
        out.setCodec("UTF-8");
        out << line << '\n';
    }
}

void messageHandler(QtMsgType type, const char *msg)
{
    const char *level = "DEBUG";
    switch (type) {
    case QtWarningMsg: level = "WARN"; break;
    case QtCriticalMsg: level = "ERROR"; break;
    case QtFatalMsg: level = "FATAL"; break;
    default: break;
    }
    appendLine(QString("%1 [%2] %3").arg(timestamp(), level, QString::fromUtf8(msg)));
    if (type == QtFatalMsg) {
        abort();
    }
}

/** Returns the first folder that can be created and written to. */
QString pickFolder()
{
    // The app's working directory is its sandbox; "shared" links to user-visible
    // storage only when access_shared is granted.
    const QString candidates[] = {
        QDir::currentPath() + "/shared/documents/BerryReader",
        QDir::currentPath() + "/data/BerryReader"
    };
    for (unsigned i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        QDir dir;
        if (dir.mkpath(candidates[i])) {
            QFile probe(candidates[i] + "/.probe");
            if (probe.open(QIODevice::WriteOnly)) {
                probe.close();
                probe.remove();
                return candidates[i];
            }
        }
    }
    return QString();
}

} // namespace

DebugLog::DebugLog(QObject *parent)
    : QObject(parent)
{
}

void DebugLog::install()
{
    g_startTimer.start();
    g_folder = pickFolder();
    if (!g_folder.isEmpty()) {
        g_logFile = g_folder + "/berryreader.log";
    }
    qInstallMsgHandler(messageHandler);
    appendLine(QString("%1 [INFO] ===== BerryReader start, cwd=%2, log=%3")
                   .arg(timestamp(), QDir::currentPath(),
                        g_logFile.isEmpty() ? QString("(none: no writable folder)") : g_logFile));
}

QString DebugLog::folder() const
{
    return g_folder;
}

QString DebugLog::logFile() const
{
    return g_logFile;
}

void DebugLog::log(const QString &category, const QString &message)
{
    write(category, message);
}

void DebugLog::act(const QString &what)
{
#ifdef BR_DEVTOOLS
    write("act", what);
#else
    Q_UNUSED(what);
#endif
}

void DebugLog::write(const QString &category, const QString &message)
{
    appendLine(QString("%1 [%2] %3").arg(timestamp(), category, message));
}

qint64 DebugLog::msSinceStart()
{
    return g_startTimer.isValid() ? g_startTimer.elapsed() : 0;
}

QString DebugLog::nextScreenshotUrl() const
{
    const QString base = g_folder.isEmpty() ? QDir::currentPath() + "/data" : g_folder;
    const QString name = QString("shot-%1.jpg")
                             .arg(QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss-zzz"));
    return QUrl::fromLocalFile(base + "/" + name).toString();
}

bool DebugLog::reportScreenshot(const QString &resultPath)
{
    QString local = resultPath;
    if (local.startsWith("file:")) {
        local = QUrl(local).toLocalFile();
    }
    const bool ok = !local.isEmpty() && QFile::exists(local);
    log("screenshot", ok ? QString("saved %1").arg(local)
                         : QString("FAILED, result='%1'").arg(resultPath));
    return ok;
}

PerfTimer::PerfTimer(const QString &name)
    : m_name(name)
{
    m_timer.start();
}

PerfTimer::~PerfTimer()
{
    DebugLog::write("perf", QString::fromStdString(
        berryreader::core::formatPerfMs(m_name.toStdString(), m_timer.elapsed())));
}

qint64 PerfTimer::elapsedMs() const
{
    return m_timer.elapsed();
}
