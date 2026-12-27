// Code for example.py. Build with:
//   clang --target=wasm32 -O2 -mbulk-memory -nostdlib -Wl,--no-entry
//     -Wl,-z,stack-size=4096 -o example.wasm example.c

#include <stdint.h>
#define EXPORT(name) __attribute__((export_name(#name)))

#define W 396
#define ROWS 16
static uint16_t strip[W * ROWS];

// Renders ROWS lines starting at y and returns the address of the pixels.
// Coordinates are fixed-point with 12 fractional bits, since the calculator
// has no FPU.
EXPORT(render) uint16_t *render(int y, int cx, int cy, int step, int max)
{
    uint16_t *p = strip;
    for(int j = y; j < y + ROWS; j++)
    for(int i = 0; i < W; i++) {
        int a = cx + (i - W / 2) * step, b = cy + (j - 112) * step;
        int x = 0, z = 0, n = 0;
        while(n < max) {
            int x2 = (x * x) >> 12, z2 = (z * z) >> 12;
            if(x2 + z2 > 4 << 12)
                break;
            z = ((x * z) >> 11) + b;
            x = x2 - z2 + a;
            n++;
        }
        uint16_t color = 0;
        if(n < max) {
            int t = n * 63 / max;
            color = (t / 2) << 11 | t << 5 | (31 - t / 2);
        }
        // WebAssembly is little-endian but gint wants big-endian pixels
        *p++ = __builtin_bswap16(color);
    }
    return strip;
}
