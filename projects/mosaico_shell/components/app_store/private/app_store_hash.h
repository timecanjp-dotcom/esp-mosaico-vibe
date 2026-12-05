#pragma once
#include <stddef.h>
#include <stdint.h>
int app_store_hash_file(const char *path, size_t expected_bytes, uint8_t digest[32]);
