#ifndef BERRYREADER_PLATFORM_PREFERENCEREPOSITORY_H
#define BERRYREADER_PLATFORM_PREFERENCEREPOSITORY_H

#include <QtCore/QList>
#include <QtCore/QPair>
#include <QtCore/QString>

/**
 * Key/value settings in the `preferences` table. Uses the QtSql connection named at
 * construction, which must belong to the calling thread (see Database). A read or write is
 * one small statement; it is fine on the UI thread for a user-triggered change, but must
 * not be called in a loop or from a scrolling path.
 */
class PreferenceRepository
{
public:
    explicit PreferenceRepository(const QString &connectionName);

    /**
     * Reads one value.
     * @param value receives the stored text; left unchanged when the key does not exist
     * @return true when the key exists, false when it is missing or the read failed
     */
    bool get(const QString &key, QString *value) const;

    /** Stores a value, replacing an existing one. Returns false (and logs) on failure. */
    bool set(const QString &key, const QString &value);

    /**
     * Stores several values in one transaction: either every item is written or none is. Used by
     * ReaderSettings::commitStyle so a failed write never leaves a half-saved reading style.
     * The statement is the same as set(); a failure of any item or of the commit rolls the whole
     * batch back and leaves the stored values as they were.
     * @param items key/value pairs, written in order (a repeated key keeps its last value)
     * @param error receives a short English reason on failure (may be null); never a value
     * @return true when every item is stored (also for an empty list, which touches nothing)
     */
    bool setMany(const QList<QPair<QString, QString> > &items, QString *error);

private:
    QString m_connection;
};

#endif
