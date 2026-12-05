#pragma once
#include <stddef.h>
#include <stdint.h>
typedef struct { int initialized; } esp_elf_t;
int esp_elf_init(esp_elf_t *elf);
int esp_elf_relocate(esp_elf_t *elf, const uint8_t *bytes, size_t length);
int esp_elf_request(esp_elf_t *elf, int opt, int argc, char **argv);
void esp_elf_deinit(esp_elf_t *elf);
