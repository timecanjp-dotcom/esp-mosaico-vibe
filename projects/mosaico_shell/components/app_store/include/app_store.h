#pragma once
#include <stdint.h>
#include <stdbool.h>
enum { APP_STORE_OK=0, APP_STORE_NOT_FOUND=1, APP_STORE_INVALID=-1, APP_STORE_IO=-2, APP_STORE_EXISTS=-3 };
enum { APP_STORE_PATH_BYTES=192 };
typedef struct {
    char app_id[49];
    char executable[APP_STORE_PATH_BYTES];
    uint32_t version;
} app_store_record_t;
/* Read-only boot lookup. root must already be mounted. Validate active record,
 * immutable binary manifest, ELF architecture, exact length and SHA-256 before
 * returning a path. Never repairs, deletes or selects another version on error.
 * Caller owns out; this function allocates only bounded transient I/O buffers. */
int app_store_read_active(const char *root, const char *app_id, app_store_record_t *out);

/* Serialized owner only: do not run alongside lookup/load or another writer.
 * Validate a published version without changing its active pointer. */
int app_store_read_version(const char *root, const char *app_id, uint32_t version,
                           app_store_record_t *out);
/* Copy prepared manifest.bin/app.elf from source into a private staging directory,
 * sync, revalidate, then publish an immutable version. Does not activate it.
 * Existing versions or interrupted staging directories return EXISTS untouched. */
int app_store_install(const char *root, const char *app_id, uint32_t version,
                      const char *source);
/* For first-boot seeding only. Source is a private directory on the same
 * filesystem, containing only the two synced package files. Takes ownership
 * by rename once validated. The caller can reclaim interrupted staging. */
int app_store_install_prepared(const char *root, const char *app_id, uint32_t version,
                               const char *source);
/* Revalidate the selected immutable version, sync a temporary ACT2 record, then
 * replace active.bin by rename. Also used for explicit rollback to older versions.
 * An uninstall marker blocking an otherwise valid version or a stale
 * temporary record returns EXISTS without changing the active version. */
int app_store_activate(const char *root, const char *app_id, uint32_t version);
/* Serialized idle owner only. Marker makes removal crash-resumable and hides
 * the app before reclaiming versions. Retains <id>/data unless erase_data=true.
 * A failed cleanup returns IO and blocks launch/install until explicitly retried
 * with the same erase_data policy. Never follows symlinks or deletes siblings. */
int app_store_uninstall(const char *root, const char *app_id, bool erase_data);
/* Enumerate verified active packages, retaining current selection or advancing
 * in app-ID order with wraparound. No fixed application count limit. */
int app_store_catalog(const char *root, const char *current, bool advance,
                      app_store_record_t *out, unsigned *count);
