#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

enum { RECORDER_TIMESTAMP_BYTES = 20, RECORDER_FILE_STEM_BYTES = 23 };

/* Tokyo local time. Returns false until the wall clock has a plausible date. */
bool recorder_start_timestamp(time_t start, char timestamp[RECORDER_TIMESTAMP_BYTES]);
bool recorder_is_timestamp_name(const char *stem, size_t length);
