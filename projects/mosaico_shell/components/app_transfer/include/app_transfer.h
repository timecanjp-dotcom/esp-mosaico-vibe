#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum { APP_TRANSFER_MAX_REQUEST=521, APP_TRANSFER_RESPONSE=12,
       APP_TRANSFER_BUSY=-4, APP_TRANSFER_STATE=-5 };
typedef struct app_transfer app_transfer_t;
/* One owner task serializes these calls with store lookup and ELF loading.
 * root is copied; it must remain mounted until destroy. No background I/O. */
app_transfer_t *app_transfer_create(const char *root);
void app_transfer_destroy(app_transfer_t *transfer);
bool app_transfer_receiving(const app_transfer_t *transfer);
/* Binary protocol in README. Response: result i32, received u32, version u32.
 * Caller provides 12 bytes; request is borrowed only during this call. */
void app_transfer_execute(app_transfer_t *transfer, const uint8_t *request,
                          size_t size, uint8_t response[APP_TRANSFER_RESPONSE]);
