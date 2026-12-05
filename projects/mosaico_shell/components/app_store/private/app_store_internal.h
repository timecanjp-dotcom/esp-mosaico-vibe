#pragma once
#include "app_store.h"
int app_store_validate_directory(const char *directory, const char *id,
                                 uint32_t version, app_store_record_t *out);
