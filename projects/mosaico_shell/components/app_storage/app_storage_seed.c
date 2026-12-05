/* First boot publishes each bundled app via the usual validated store path. */
#include "app_store.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define ZLIB_CONST
#include <zlib.h>

enum { MANIFEST_SIZE = 112, RECORD_HEADER = 116, CHUNK_SIZE = 4096 };

typedef struct {
    char source[APP_STORE_PATH_BYTES];
    char stage[APP_STORE_PATH_BYTES];
    char path[APP_STORE_PATH_BYTES];
    char target[APP_STORE_PATH_BYTES];
    unsigned char buffer[CHUNK_SIZE];
} seed_work_t;

static unsigned read_le32(const unsigned char *p)
{
    return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static bool path_join(char *out, const char *root, const char *name)
{
    int count = snprintf(out, APP_STORE_PATH_BYTES, "%s/%s", root, name);
    return count >= 0 && count < APP_STORE_PATH_BYTES;
}

static int present(const char *path)
{
    struct stat info;
    if (stat(path, &info) == 0) return APP_STORE_EXISTS;
    return errno == ENOENT ? APP_STORE_NOT_FOUND : APP_STORE_IO;
}

static bool directory(const char *path)
{
    if (mkdir(path, 0700) == 0) return true;
    struct stat info;
    return errno == EEXIST && stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

static bool finish_file(FILE *file, bool ok)
{
    ok = ok && fflush(file) == 0 && fsync(fileno(file)) == 0;
    return fclose(file) == 0 && ok;
}

static bool unpack_elf(seed_work_t *work, const unsigned char *record, unsigned packed_size)
{
    FILE *file = fopen(work->path, "wb");
    if (!file) return false;
    unsigned expected = read_le32(record + 16);
    z_stream stream = { .next_in = record + RECORD_HEADER, .avail_in = packed_size };
    if (inflateInit(&stream) != Z_OK) return finish_file(file, false);
    int result;
    do {
        stream.next_out = work->buffer;
        stream.avail_out = sizeof(work->buffer);
        result = inflate(&stream, Z_NO_FLUSH);
        size_t count = sizeof(work->buffer) - stream.avail_out;
        if (stream.total_out > expected || fwrite(work->buffer, 1, count, file) != count) {
            result = Z_ERRNO;
            break;
        }
    } while (result == Z_OK);
    bool ok = result == Z_STREAM_END && stream.avail_in == 0 && stream.total_out == expected;
    inflateEnd(&stream);
    return finish_file(file, ok);
}

static int seed_app(seed_work_t *work, const char *root,
                    const unsigned char *record, unsigned packed_size)
{
    const char *id = (const char *)record + 56;
    unsigned version = read_le32(record + 12);
    if (!memchr(id, '\0', 49) || !path_join(work->target, root, id)) return APP_STORE_INVALID;
    int found = present(work->target);
    if (found != APP_STORE_NOT_FOUND) return found == APP_STORE_EXISTS ? APP_STORE_OK : found;

    if (!directory(work->source) || !directory(work->stage)) return APP_STORE_IO;
    /* Only private first-boot scratch paths are reclaimed after interruption. */
    int marker_size = snprintf(work->path, sizeof(work->path), "%s/%s/.uninstall", work->stage, id);
    if (marker_size < 0 || marker_size >= (int)sizeof(work->path)) return APP_STORE_INVALID;
    if (unlink(work->path) != 0 && errno != ENOENT) return APP_STORE_IO;
    if (!path_join(work->path, work->stage, id)) return APP_STORE_INVALID;
    int result = app_store_uninstall(work->stage, id, true);
    if (result != APP_STORE_OK && result != APP_STORE_NOT_FOUND) return result;
    if (result == APP_STORE_OK && rmdir(work->path) != 0) return APP_STORE_IO;

    if (!path_join(work->path, work->source, "manifest.bin")) return APP_STORE_INVALID;
    FILE *manifest = fopen(work->path, "wb");
    if (!manifest) return APP_STORE_IO;
    if (!finish_file(manifest, fwrite(record, 1, MANIFEST_SIZE, manifest) == MANIFEST_SIZE))
        return APP_STORE_IO;
    if (!path_join(work->path, work->source, "app.elf") || !unpack_elf(work, record, packed_size))
        return APP_STORE_IO;
    result = app_store_install_prepared(work->stage, id, version, work->source);
    if (result != APP_STORE_OK) return result;
    result = app_store_activate(work->stage, id, version);
    if (result != APP_STORE_OK) return result;
    if (!path_join(work->path, work->stage, id)) return APP_STORE_INVALID;
    return rename(work->path, work->target) == 0 ? APP_STORE_OK : APP_STORE_IO;
}

int app_storage_seed(const char *root, const unsigned char *bytes, size_t length)
{
    seed_work_t *work = calloc(1, sizeof(*work));
    if (!work) return APP_STORE_IO;
    int result = APP_STORE_INVALID;
    if (!path_join(work->source, root, ".bundled-source") ||
        !path_join(work->stage, root, ".bundled-stage") ||
        !path_join(work->path, root, ".bundled-apps-v1")) goto done;
    result = present(work->path);
    if (result == APP_STORE_EXISTS) {
        result = APP_STORE_OK;
        goto done;
    }
    if (result != APP_STORE_NOT_FOUND) goto done;
    while (length) {
        if (length < RECORD_HEADER || memcmp(bytes, "MSAPP002", 8) != 0) {
            result = APP_STORE_INVALID;
            goto done;
        }
        unsigned packed_size = read_le32(bytes + MANIFEST_SIZE);
        if (!packed_size || packed_size > length - RECORD_HEADER) {
            result = APP_STORE_INVALID;
            goto done;
        }
        result = seed_app(work, root, bytes, packed_size);
        if (result != APP_STORE_OK) goto done;
        size_t size = RECORD_HEADER + (size_t)packed_size;
        bytes += size;
        length -= size;
    }
    if (!path_join(work->path, work->source, "manifest.bin") ||
        (unlink(work->path) != 0 && errno != ENOENT) ||
        !path_join(work->path, work->source, "app.elf") ||
        (unlink(work->path) != 0 && errno != ENOENT) ||
        (rmdir(work->source) != 0 && errno != ENOENT) ||
        (rmdir(work->stage) != 0 && errno != ENOENT) ||
        !path_join(work->path, root, ".bundled-apps-v1")) {
        result = APP_STORE_IO;
        goto done;
    }
    FILE *complete = fopen(work->path, "wb");
    result = complete && finish_file(complete, true) ? APP_STORE_OK : APP_STORE_IO;
done:
    free(work);
    return result;
}
