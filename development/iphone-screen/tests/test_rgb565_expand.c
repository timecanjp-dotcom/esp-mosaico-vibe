#include "rgb565_expand.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>

static void check(unsigned edge)
{
    size_t count = (size_t)edge * edge;
    uint16_t *storage = malloc((count * 4 + 2) * sizeof(uint16_t));
    uint16_t *source = malloc(count * sizeof(uint16_t));
    assert(storage && source);
    storage[0] = 0x1234; storage[count * 4 + 1] = 0xabcd;
    for (size_t i = 0; i < count; ++i)
        storage[i + 1] = source[i] = (uint16_t)(i * 3571u + 0x1fu);
    rgb565_expand2x(storage + 1, edge);
    for (unsigned y = 0; y < edge * 2; ++y)
        for (unsigned x = 0; x < edge * 2; ++x)
            assert(storage[1 + y * edge * 2 + x] == source[(y / 2) * edge + x / 2]);
    assert(storage[0] == 0x1234 && storage[count * 4 + 1] == 0xabcd);
    free(source); free(storage);
}
int main(void)
{
    check(1); check(2); check(7); check(240);
    puts("RGB565 expansion: pixel positions, wire values and buffer guards passed");
}
