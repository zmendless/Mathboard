// PNG files (lossless, through zlib): writing snips, and reading the desktop's screenshots (on Wayland).
#ifndef PNGFILE_H
#define PNGFILE_H
#include <stddef.h>
#include <stdint.h>

// Encodes w x h pixels (0xRRGGBB in the low bits; alpha ignored), `stride` pixels apart, as an RGB PNG.
// Returns a malloc'd buffer and its size in *n, or NULL if it couldn't (out of memory).
uint8_t *png_encode(const uint32_t *px, int w, int h, int stride, size_t *n);

// Decodes an 8-bit RGB or RGBA PNG (not interlaced, as screenshots are) to 0xffRRGGBB pixels, w x h, malloc'd;
// NULL for anything else or a damaged file.
uint32_t *png_decode(const uint8_t *data, size_t n, int *w, int *h);

#endif
