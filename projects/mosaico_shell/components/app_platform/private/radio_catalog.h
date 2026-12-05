#pragma once
#include "mosaico_radio_v1.h"
#include <stdbool.h>
#include <stddef.h>

extern const char radio_catalog_defaults[];
bool radio_catalog_decode(const char *bytes,size_t size,mosaico_radio_catalog *out);
uint32_t radio_catalog_revision(const char *bytes,size_t size);
