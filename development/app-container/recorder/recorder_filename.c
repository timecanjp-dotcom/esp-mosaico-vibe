#include "recorder_filename.h"

#include <string.h>

bool recorder_start_timestamp(time_t start, char timestamp[RECORDER_TIMESTAMP_BYTES])
{
    enum { TOKYO_UTC_OFFSET_SECONDS = 9 * 60 * 60 };
    if (start < 1704067200) { /* 2024-01-01 UTC */
        return false;
    }
    time_t local = start + TOKYO_UTC_OFFSET_SECONDS;
    struct tm date;
    return gmtime_r(&local, &date) != NULL
           && strftime(timestamp, RECORDER_TIMESTAMP_BYTES, "%Y-%m-%d-%H-%M-%S", &date)
              == RECORDER_TIMESTAMP_BYTES - 1;
}

bool recorder_is_timestamp_name(const char *stem, size_t length)
{
    if (length != RECORDER_TIMESTAMP_BYTES - 1 && length != RECORDER_FILE_STEM_BYTES - 1) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        char c = stem[i];
        if (i == 4 || i == 7 || i == 10 || i == 13 || i == 16 || i == 19) {
            if (c != '-') {
                return false;
            }
        } else if (c < '0' || c > '9') {
            return false;
        }
    }
    return true;
}
