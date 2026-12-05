#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float x,y;
    uint64_t last_ms,since_ms;
    unsigned candidate;
    bool initialized,tracking;
} orientation_filter_t;
/* Sensor vectors in g, mapped to screen right/down axes; +Z is either face.
 * Proper acceleration points UP at rest. No allocation or hardware operations.
 * Returns a stable BSP rotation enum (90 maps UP to -X, 270 to +X).
 * Flat/diagonal/dynamic/invalid input resets the candidate and preserves display.
 */
bool orientation_filter_update(orientation_filter_t *filter,float x,float y,float z,
                               uint64_t now_ms,unsigned *degrees);
