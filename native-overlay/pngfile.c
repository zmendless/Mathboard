// A small PNG writer: 8-bit RGB, each row filtered the way that leaves it smallest (as libpng picks), then
// compressed by zlib.
#include "pngfile.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

// One chunk: length, type, data, and the CRC of type and data.
static uint8_t *chunk(uint8_t *out, const char *type, const uint8_t *data, uint32_t n) {
  put32(out, n);
  memcpy(out + 4, type, 4);
  if (n) memcpy(out + 8, data, n);
  put32(out + 8 + n, (uint32_t)crc32(0, out + 4, n + 4));
  return out + 12 + n;
}

static int paeth(int a, int b, int c) {
  int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

uint8_t *png_encode(const uint32_t *px, int w, int h, int stride, size_t *n) {
  size_t row = (size_t)w * 3, raw_n = (row + 1) * (size_t)h;
  uint8_t *raw = malloc(raw_n), *cur = malloc(row), *prev = calloc(row, 1), *trial = malloc(row * 4);
  if (!raw || !cur || !prev || !trial) { free(raw); free(cur); free(prev); free(trial); return NULL; }
  for (int y = 0; y < h; y++) {
    const uint32_t *s = px + (size_t)y * stride;
    for (int x = 0; x < w; x++) { cur[3 * x] = s[x] >> 16; cur[3 * x + 1] = s[x] >> 8; cur[3 * x + 2] = s[x]; }
    // Filters 0-4 (None, Sub, Up, Average, Paeth); the one whose bytes, read as signed, add up to the least.
    unsigned long best_sum = ~0ul;
    int best = 0;
    for (int f = 0; f < 5; f++) {
      uint8_t *t = f ? trial + (size_t)(f - 1) * row : cur;
      unsigned long sum = 0;
      for (size_t i = 0; i < row; i++) {
        int a = i >= 3 ? cur[i - 3] : 0, b = prev[i], c = i >= 3 ? prev[i - 3] : 0, v = cur[i];
        if (f == 1) v -= a; else if (f == 2) v -= b; else if (f == 3) v -= (a + b) / 2; else if (f == 4) v -= paeth(a, b, c);
        uint8_t byte = (uint8_t)v;
        if (f) t[i] = byte;
        sum += byte < 128 ? byte : 256 - byte;
      }
      if (sum < best_sum) { best_sum = sum; best = f; }
    }
    uint8_t *o = raw + (row + 1) * (size_t)y;
    o[0] = (uint8_t)best;
    memcpy(o + 1, best ? trial + (size_t)(best - 1) * row : cur, row);
    uint8_t *swap = prev; prev = cur; cur = swap;
  }
  free(cur); free(prev); free(trial);
  uLong zn = compressBound(raw_n);
  uint8_t *out = malloc(8 + 25 + 12 + zn + 12);
  if (!out) { free(raw); return NULL; }
  z_stream z = { 0 };
  z.next_in = raw; z.avail_in = (uInt)raw_n;
  z.next_out = out + 8 + 25 + 8; z.avail_out = (uInt)zn;
  if (deflateInit2(&z, 6, Z_DEFLATED, 15, 8, Z_FILTERED) != Z_OK) { free(raw); free(out); return NULL; }
  int ok = deflate(&z, Z_FINISH) == Z_STREAM_END;
  size_t zlen = z.total_out;
  deflateEnd(&z);
  free(raw);
  if (!ok) { free(out); return NULL; }
  static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
  memcpy(out, sig, 8);
  uint8_t ihdr[13];
  put32(ihdr, (uint32_t)w); put32(ihdr + 4, (uint32_t)h);
  ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = ihdr[11] = ihdr[12] = 0; // 8 bits, RGB, deflate, filtered, not interlaced
  uint8_t *p = chunk(out + 8, "IHDR", ihdr, 13);
  // IDAT's data is already in place after its header: write the header and CRC round it.
  put32(p, (uint32_t)zlen);
  memcpy(p + 4, "IDAT", 4);
  put32(p + 8 + zlen, (uint32_t)crc32(0, p + 4, (uInt)zlen + 4));
  p += 12 + zlen;
  p = chunk(p, "IEND", NULL, 0);
  *n = (size_t)(p - out);
  return out;
}

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

uint32_t *png_decode(const uint8_t *data, size_t n, int *w_out, int *h_out) {
  static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
  if (n < 8 + 25 || memcmp(data, sig, 8) || memcmp(data + 12, "IHDR", 4)) return NULL;
  uint32_t w = get32(data + 16), h = get32(data + 20);
  int depth = data[24], type = data[25], interlace = data[28];
  if (!w || !h || w > 32768 || h > 32768 || depth != 8 || (type != 2 && type != 6) || interlace) return NULL;
  size_t bpp = type == 6 ? 4 : 3, row = (size_t)w * bpp, raw_n = (row + 1) * h;
  uint8_t *raw = malloc(raw_n);
  uint32_t *px = malloc((size_t)w * h * 4);
  if (!raw || !px) { free(raw); free(px); return NULL; }
  z_stream z = { 0 };
  if (inflateInit(&z) != Z_OK) { free(raw); free(px); return NULL; }
  z.next_out = raw; z.avail_out = (uInt)raw_n;
  int st = Z_OK;
  // the IDAT chunks, one zlib stream between them
  for (size_t at = 8; at + 12 <= n && st == Z_OK; ) {
    uint32_t len = get32(data + at);
    if (len > n - at - 12) break;
    if (!memcmp(data + at + 4, "IDAT", 4)) {
      z.next_in = (uint8_t *)data + at + 8; z.avail_in = len;
      st = inflate(&z, Z_NO_FLUSH);
    } else if (!memcmp(data + at + 4, "IEND", 4)) break;
    at += 12 + (size_t)len;
  }
  int ok = (st == Z_STREAM_END || st == Z_OK) && z.avail_out == 0;
  inflateEnd(&z);
  if (!ok) { free(raw); free(px); return NULL; }
  // undo the filters, in place
  for (uint32_t y = 0; y < h; y++) {
    uint8_t *r = raw + (row + 1) * y, f = r[0], *c = r + 1, *p = y ? raw + (row + 1) * (y - 1) + 1 : NULL;
    if (f > 4) { free(raw); free(px); return NULL; }
    for (size_t i = 0; i < row; i++) {
      int a = i >= bpp ? c[i - bpp] : 0, b = p ? p[i] : 0, cc = p && i >= bpp ? p[i - bpp] : 0;
      int add = f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : f == 4 ? paeth(a, b, cc) : 0;
      c[i] = (uint8_t)(c[i] + add);
    }
    uint32_t *o = px + (size_t)y * w;
    for (uint32_t x = 0; x < w; x++) o[x] = 0xff000000u | (uint32_t)c[x * bpp] << 16 | (uint32_t)c[x * bpp + 1] << 8 | c[x * bpp + 2];
  }
  free(raw);
  *w_out = (int)w; *h_out = (int)h;
  return px;
}
