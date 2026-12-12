#include "databaseschema.h"

namespace {

// Schema v1. Conventions:
//  - ids are UUID text without braces; times are Unix seconds (UTC);
//  - a reading position is a logical anchor (chapter_href, spine_index, char_offset, snippet,
//    content_version) plus the font_config_key it was last shown with, never a page number;
//  - books.state (content) and books.metadata_state (metadata) are separate columns;
//  - books.progress is whole percent 0..100;
//  - metadata_locked_fields is a comma separated list of field names edited by hand;
//  - rows of a book in the child tables are removed with the book (foreign keys are
//    switched on for every connection in Database::open).
const char *const kStepV1[] = {
    "CREATE TABLE books ("
    " id TEXT PRIMARY KEY NOT NULL,"
    " format TEXT NOT NULL DEFAULT '',"
    " title TEXT NOT NULL DEFAULT '',"
    " author TEXT NOT NULL DEFAULT '',"
    " isbn TEXT NOT NULL DEFAULT '',"
    " language TEXT NOT NULL DEFAULT '',"
    " sha256 TEXT NOT NULL,"
    " file_size INTEGER NOT NULL DEFAULT 0,"
    " original_name TEXT NOT NULL DEFAULT '',"
    " state TEXT NOT NULL DEFAULT 'QUEUED'"
    "   CHECK (state IN ('QUEUED','PROCESSING','READY','PAUSED','FAILED')),"
    " state_error TEXT NOT NULL DEFAULT '',"
    " processing_progress INTEGER NOT NULL DEFAULT 0"
    "   CHECK (processing_progress BETWEEN 0 AND 100),"
    " content_format_version INTEGER NOT NULL DEFAULT 0,"
    " metadata_state TEXT NOT NULL DEFAULT 'NONE'"
    "   CHECK (metadata_state IN ('NONE','FETCHING','FETCHED','FAILED','EDITED')),"
    " metadata_source TEXT NOT NULL DEFAULT '',"
    " metadata_locked_fields TEXT NOT NULL DEFAULT '',"
    " cover_source TEXT NOT NULL DEFAULT 'none'"
    "   CHECK (cover_source IN ('none','embedded','openlibrary','user')),"
    " added_at INTEGER NOT NULL,"
    " last_opened_at INTEGER NOT NULL DEFAULT 0,"
    " progress INTEGER NOT NULL DEFAULT 0 CHECK (progress BETWEEN 0 AND 100)"
    ")",
    // Not UNIQUE on purpose: the importer decides what a duplicate means, and a FAILED
    // row must not block importing the same file again.
    "CREATE INDEX books_sha256 ON books (sha256)",
    "CREATE INDEX books_state ON books (state)",

    "CREATE TABLE chapters ("
    " book_id TEXT NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
    " spine_index INTEGER NOT NULL,"
    " href TEXT NOT NULL,"
    " title TEXT NOT NULL DEFAULT '',"
    " char_count INTEGER NOT NULL DEFAULT 0,"
    " PRIMARY KEY (book_id, spine_index)"
    ")",

    "CREATE TABLE toc ("
    " book_id TEXT NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
    " position INTEGER NOT NULL,"
    " level INTEGER NOT NULL DEFAULT 0,"
    " title TEXT NOT NULL DEFAULT '',"
    " href TEXT NOT NULL DEFAULT '',"
    " PRIMARY KEY (book_id, position)"
    ")",

    "CREATE TABLE reading_state ("
    " book_id TEXT PRIMARY KEY NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
    " chapter_href TEXT NOT NULL DEFAULT '',"
    " spine_index INTEGER NOT NULL DEFAULT 0,"
    " char_offset INTEGER NOT NULL DEFAULT 0,"
    " snippet TEXT NOT NULL DEFAULT '',"
    " content_version TEXT NOT NULL DEFAULT '',"
    " font_config_key TEXT NOT NULL DEFAULT '',"
    " updated_at INTEGER NOT NULL"
    ")",

    "CREATE TABLE bookmarks ("
    " id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " book_id TEXT NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
    " chapter_href TEXT NOT NULL DEFAULT '',"
    " spine_index INTEGER NOT NULL DEFAULT 0,"
    " char_offset INTEGER NOT NULL DEFAULT 0,"
    " snippet TEXT NOT NULL DEFAULT '',"
    " content_version TEXT NOT NULL DEFAULT '',"
    " font_config_key TEXT NOT NULL DEFAULT '',"
    " label TEXT NOT NULL DEFAULT '',"
    " created_at INTEGER NOT NULL"
    ")",
    "CREATE INDEX bookmarks_book ON bookmarks (book_id)",

    "CREATE TABLE preferences ("
    " key TEXT PRIMARY KEY NOT NULL,"
    " value TEXT NOT NULL"
    ")",

    "CREATE TABLE metadata_cache ("
    " cache_key TEXT PRIMARY KEY NOT NULL,"
    " source TEXT NOT NULL DEFAULT '',"
    " payload TEXT NOT NULL DEFAULT '',"
    " fetched_at INTEGER NOT NULL"
    ")",

    "CREATE TABLE fonts ("
    " font_id TEXT PRIMARY KEY NOT NULL,"
    " name TEXT NOT NULL,"
    " kind TEXT NOT NULL CHECK (kind IN ('built-in','custom')),"
    " file TEXT NOT NULL DEFAULT ''"
    ")"
};

// Schema v2: additive BBIF generation and code-point anchor columns.
// Legacy anchor columns (chapter_href, spine_index, char_offset, snippet, content_version)
// stay intact: old positions are remapped from them, and an older build can still read them.
const char *const kStepV2[] = {
    "ALTER TABLE books ADD COLUMN native_format_version INTEGER NOT NULL DEFAULT 0",
    "ALTER TABLE books ADD COLUMN active_generation TEXT NOT NULL DEFAULT ''",
    "ALTER TABLE reading_state ADD COLUMN bbif_generation TEXT NOT NULL DEFAULT ''",
    "ALTER TABLE reading_state ADD COLUMN block_id INTEGER NOT NULL DEFAULT 0",
    "ALTER TABLE reading_state ADD COLUMN codepoint_offset INTEGER NOT NULL DEFAULT 0",
    "ALTER TABLE reading_state ADD COLUMN offset_unit TEXT NOT NULL DEFAULT 'codepoint'",
    "ALTER TABLE bookmarks ADD COLUMN bbif_generation TEXT NOT NULL DEFAULT ''",
    "ALTER TABLE bookmarks ADD COLUMN block_id INTEGER NOT NULL DEFAULT 0",
    "ALTER TABLE bookmarks ADD COLUMN codepoint_offset INTEGER NOT NULL DEFAULT 0",
    "ALTER TABLE bookmarks ADD COLUMN offset_unit TEXT NOT NULL DEFAULT 'codepoint'"
};

// Schema v3: library folders, in-place book sources, the BBIF processing queue
// and the digests of an activated BBIF generation. Additive only: no existing table is rebuilt and
// no existing CHECK constraint is touched (the new CHECKs below are on new tables only).
//  - book availability ("not available") is computed at runtime, never stored;
//  - there is no priority column: the queue is FIFO by enqueue_seq;
//  - book_sources.path is relative to its folder for kind 'folder', absolute for kind 'file';
//  - sizes are bytes, mtime and *_at are Unix seconds (UTC);
//  - the four digests are lowercase hex SHA-256 of manifest.json, content.idx, styles.bin and
//    toc.json of the active generation; empty until a generation is activated;
//  - books.attempt_count counts failed or interrupted build attempts (3, then FAILED; a manual
//    Retry resets it); books.build_error_code is the stable code of the last failure.
const char *const kStepV3[] = {
    "CREATE TABLE library_folders ("
    " folder_id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " path TEXT NOT NULL UNIQUE,"
    " volume_label TEXT NOT NULL DEFAULT '',"
    " volume_kind TEXT NOT NULL DEFAULT 'internal' CHECK (volume_kind IN ('internal','sd')),"
    " added_at INTEGER NOT NULL,"
    " last_scan_at INTEGER NOT NULL DEFAULT 0,"
    " state TEXT NOT NULL DEFAULT 'ACTIVE'"
    ")",

    "CREATE TABLE book_sources ("
    " source_id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " book_id TEXT NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
    " kind TEXT NOT NULL CHECK (kind IN ('folder','file')),"
    " folder_id INTEGER REFERENCES library_folders(folder_id) ON DELETE CASCADE,"
    " path TEXT NOT NULL,"
    " size INTEGER NOT NULL DEFAULT 0,"
    " mtime INTEGER NOT NULL DEFAULT 0,"
    " sha256 TEXT NOT NULL DEFAULT '',"
    " volume_kind TEXT NOT NULL DEFAULT 'internal' CHECK (volume_kind IN ('internal','sd')),"
    " last_seen_at INTEGER NOT NULL DEFAULT 0"
    ")",
    "CREATE INDEX book_sources_path ON book_sources (path)",
    "CREATE INDEX book_sources_sha256 ON book_sources (sha256)",
    "CREATE INDEX book_sources_book ON book_sources (book_id)",
    "CREATE INDEX book_sources_folder ON book_sources (folder_id)",

    // One job record per book (UNIQUE book_id), as in core/jobqueue.
    "CREATE TABLE processing_jobs ("
    " job_id INTEGER PRIMARY KEY AUTOINCREMENT,"
    " book_id TEXT NOT NULL UNIQUE REFERENCES books(id) ON DELETE CASCADE,"
    " state TEXT NOT NULL DEFAULT 'QUEUED'"
    "   CHECK (state IN ('QUEUED','PROCESSING','READY','PAUSED','FAILED')),"
    " stage TEXT NOT NULL DEFAULT '',"
    " enqueue_seq INTEGER NOT NULL,"
    " attempt_count INTEGER NOT NULL DEFAULT 0,"
    " error_code TEXT NOT NULL DEFAULT '',"
    " generation TEXT NOT NULL DEFAULT '',"
    " source_sha256 TEXT NOT NULL DEFAULT '',"
    " created_at INTEGER NOT NULL,"
    " updated_at INTEGER NOT NULL"
    ")",
    "CREATE INDEX processing_jobs_order ON processing_jobs (state, enqueue_seq, job_id)",

    "ALTER TABLE books ADD COLUMN manifest_sha256 TEXT NOT NULL DEFAULT ''",
    "ALTER TABLE books ADD COLUMN index_sha256 TEXT NOT NULL DEFAULT ''",
    "ALTER TABLE books ADD COLUMN styles_sha256 TEXT NOT NULL DEFAULT ''",
    "ALTER TABLE books ADD COLUMN toc_sha256 TEXT NOT NULL DEFAULT ''",
    "ALTER TABLE books ADD COLUMN attempt_count INTEGER NOT NULL DEFAULT 0",
    "ALTER TABLE books ADD COLUMN build_error_code TEXT NOT NULL DEFAULT ''"
};

const int kLatestVersion = 3;

} // namespace

int latestSchemaVersion()
{
    return kLatestVersion;
}

QStringList schemaStepStatements(int toVersion)
{
    QStringList statements;
    if (toVersion == 1) {
        for (unsigned i = 0; i < sizeof(kStepV1) / sizeof(kStepV1[0]); ++i) {
            statements << QString::fromLatin1(kStepV1[i]);
        }
    } else if (toVersion == 2) {
        for (unsigned i = 0; i < sizeof(kStepV2) / sizeof(kStepV2[0]); ++i) {
            statements << QString::fromLatin1(kStepV2[i]);
        }
    } else if (toVersion == 3) {
        for (unsigned i = 0; i < sizeof(kStepV3) / sizeof(kStepV3[0]); ++i) {
            statements << QString::fromLatin1(kStepV3[i]);
        }
    }
    return statements;
}
