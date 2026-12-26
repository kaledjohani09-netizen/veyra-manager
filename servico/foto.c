/* A picture as the home screen plays it. Its decoder leaves black what a frame doesn't bring along (found by LiveShell
   Engine, whose liveshell_apng.cpp does the same job), so every frame is put together in full, cut to the square
   that was asked for and written whole. Reading is stb_image's (its GIF reader one frame at a time), deflating miniz's.
   SPDX-License-Identifier: GPL-3.0-or-later */

#include "foto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* ---- memory: the big pieces straight from the system, given back at once ---- */

typedef struct { size_t size, mapped; } head_t;

void *
big_new(size_t size) {
  size_t whole = size + sizeof(head_t);
  head_t *h;
  if(whole < size) return NULL;
  if(whole < 1 << 16) {
    if(!(h = calloc(1, whole))) return NULL;
    h->mapped = 0;
  } else {
    whole = (whole + 0x3fff) & ~(size_t)0x3fff;
    h = mmap(NULL, whole, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if(h == MAP_FAILED) return NULL;
    h->mapped = whole;
  }
  h->size = size;
  return h + 1;
}

void
big_free(void *p) {
  head_t *h = p;
  if(!p) return;
  h--;
  if(h->mapped) munmap(h, h->mapped);
  else free(h);
}

static void *
big_again(void *p, size_t size) {
  void *n = big_new(size);
  if(n && p) {
    size_t old = ((head_t *)p)[-1].size;
    memcpy(n, p, old < size ? old : size);
    big_free(p);
  }
  return n;
}

enum { MOST = 2048, SIDE = 440, LEAST = 128, STILL_MS = 1000 };
#define ROOM ((uint64_t)32 << 20)   /* every frame stays decoded in the home screen's memory */

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_MAX_DIMENSIONS 4096
#define STBI_MALLOC(n) big_new(n)
#define STBI_REALLOC(p, n) big_again(p, n)
#define STBI_FREE(p) big_free(p)
#define STBI_ASSERT(x) ((void)0)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include "terceiros/stb_image.h"
#pragma clang diagnostic pop
#include "terceiros/miniz.h"

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = v; }
static const uint8_t mark[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};

/* ---- writing ---- */

typedef struct {
  FILE *out, *small;
  uint32_t w, h, side, sequence, total, every, seen, wrote, wait, from, left, top;   /* from: the side of the square used; every: one frame kept out of so many */
  uint8_t *square, *raw, *packed;
  size_t packed_room;
  photo_cut_t cut;
  int failed;
} writer_t;

static void
chunk(writer_t *w, FILE *f, const char *kind, const uint8_t *before, size_t some, const uint8_t *data, size_t size) {
  uint8_t head[8], tail[4];
  put32(head, (uint32_t)(some + size));
  memcpy(head + 4, kind, 4);
  mz_ulong crc = mz_crc32(MZ_CRC32_INIT, head + 4, 4);
  if(some) crc = mz_crc32(crc, before, some);
  if(size) crc = mz_crc32(crc, data, size);
  put32(tail, (uint32_t)crc);
  if(fwrite(head, 1, 8, f) != 8 || (some && fwrite(before, 1, some, f) != some) || (size && fwrite(data, 1, size, f) != size) ||
     fwrite(tail, 1, 4, f) != 4) w->failed = 1;
}

/* Where a square of `side` starts along `length`, with its middle at `middle` 10000ths of it. */
static uint32_t
start(int middle, uint32_t length, uint32_t side) {
  int64_t at = (int64_t)middle * length / 10000 - side / 2, most = length - side;
  return (uint32_t)(at < 0 ? 0 : at > most ? most : at);
}

static int
begin(writer_t *w, uint32_t width, uint32_t height, uint32_t frames, int still) {
  uint8_t ihdr[13] = {0}, actl[8];
  w->w = width, w->h = height;
  uint32_t shorter = width < height ? width : height, least = shorter < 64 ? shorter : 64;
  int64_t wanted = (int64_t)w->cut.side * shorter / 10000;
  w->from = wanted < least ? least : wanted > shorter ? shorter : (uint32_t)wanted;
  w->left = start(w->cut.x, width, w->from), w->top = start(w->cut.y, height, w->from);
  w->side = w->from;
  if(w->side > SIDE) w->side = SIDE;
  while(w->side > LEAST && (uint64_t)w->side * w->side * 4 * frames > ROOM) w->side = w->side * 15 / 16;
  uint32_t fit = (uint32_t)(ROOM / ((uint64_t)w->side * w->side * 4));
  w->every = (frames + fit - 1) / fit;
  w->total = (frames + w->every - 1) / w->every;
  size_t raw = (size_t)w->side * (w->side * 4 + 1);
  w->packed_room = mz_compressBound(raw);
  w->square = big_new((size_t)w->side * w->side * 4), w->raw = big_new(raw), w->packed = big_new(w->packed_room);
  if(!w->square || !w->raw || !w->packed) return -1;
  put32(ihdr, w->side), put32(ihdr + 4, w->side);
  ihdr[8] = 8, ihdr[9] = 6;
  put32(actl, still ? 2 : w->total), put32(actl + 4, still);   /* (played once: how photo_frames knows a still) */
  if(fwrite(mark, 1, 8, w->out) != 8 || fwrite(mark, 1, 8, w->small) != 8) return -1;
  chunk(w, w->out, "IHDR", NULL, 0, ihdr, 13);
  chunk(w, w->out, "acTL", NULL, 0, actl, 8);
  chunk(w, w->small, "IHDR", NULL, 0, ihdr, 13);
  return 0;
}

/* The square of the canvas that is used, each pixel the mean of those it stands for. */
static void
cut(writer_t *w, const uint8_t *canvas) {
  uint32_t from = w->from, left = w->left, top = w->top;
  uint8_t *o = w->square;
  for(uint32_t y = 0; y < w->side; y++) {
    uint32_t y0 = y * from / w->side, y1 = (y + 1) * from / w->side;
    for(uint32_t x = 0; x < w->side; x++, o += 4) {
      uint32_t x0 = x * from / w->side, x1 = (x + 1) * from / w->side, sum[3] = {0}, alpha = 0;
      for(uint32_t v = y0; v < y1; v++) {
        const uint8_t *p = canvas + ((size_t)(top + v) * w->w + left + x0) * 4;
        for(uint32_t u = x0; u < x1; u++, p += 4) {
          for(int c = 0; c < 3; c++) sum[c] += (uint32_t)p[c] * p[3];
          alpha += p[3];
        }
      }
      for(int c = 0; c < 3; c++) o[c] = alpha ? (uint8_t)(sum[c] / alpha) : 0;
      o[3] = (uint8_t)(alpha / ((x1 - x0) * (y1 - y0)));
    }
  }
}

static void
flush_frame(writer_t *w) {
  if(!w->wrote || w->failed) return;
  /* (kept until here, as the frames left out give this one their time) */
  uint8_t fctl[26] = {0}, number[4];
  size_t row = (size_t)w->side * 4;
  for(uint32_t y = 0; y < w->side; y++) {
    uint8_t *o = w->raw + y * (row + 1);
    const uint8_t *in = w->square + y * row;
    *o++ = 1;   /* each pixel as its difference from the one on its left */
    for(size_t i = 0; i < row; i++) o[i] = (uint8_t)(in[i] - (i >= 4 ? in[i - 4] : 0));
  }
  mz_ulong size = w->packed_room;
  if(mz_compress2(w->packed, &size, w->raw, (mz_ulong)(w->side * (row + 1)), 6) != MZ_OK) {
    w->failed = 1;
    return;
  }
  put32(fctl, w->sequence++), put32(fctl + 4, w->side), put32(fctl + 8, w->side);
  uint32_t wait = w->wait > 65535 ? 65535 : w->wait;
  fctl[20] = wait >> 8, fctl[21] = wait, fctl[22] = 1000 >> 8, fctl[23] = 1000 & 255;
  chunk(w, w->out, "fcTL", NULL, 0, fctl, 26);
  if(w->wrote == 1) {
    chunk(w, w->out, "IDAT", NULL, 0, w->packed, size);
    chunk(w, w->small, "IDAT", NULL, 0, w->packed, size);
    chunk(w, w->small, "IEND", NULL, 0, NULL, 0);
  } else {
    put32(number, w->sequence++);
    chunk(w, w->out, "fdAT", number, 4, w->packed, size);
  }
}

static void
add(writer_t *w, const uint8_t *canvas, uint32_t ms) {
  if(w->seen++ % w->every) {
    w->wait += ms;
    return;
  }
  flush_frame(w);
  cut(w, canvas);
  w->wait = ms;
  w->wrote++;
}

/* ---- GIF ---- */

static uint32_t
gif_count(const uint8_t *in, size_t n) {
  size_t at = 13;
  uint32_t frames = 0;
  if(in[10] & 0x80) at += (size_t)3 * (2u << (in[10] & 7));
  while(at < n && in[at] != 0x3b) {
    if(in[at] == 0x21) at += 2;
    else if(in[at] == 0x2c && at + 10 < n) {
      frames++;
      at += 11 + (in[at + 9] & 0x80 ? (size_t)3 * (2u << (in[at + 9] & 7)) : 0);
    } else break;
    while(at < n && in[at]) at += (size_t)in[at] + 1;
    at++;
  }
  return frames;
}

static const char *
gif(writer_t *w, const uint8_t *in, size_t n) {
  uint32_t width = in[6] | in[7] << 8, height = in[8] | in[9] << 8, count = gif_count(in, n);
  if(!width || !height || !count) return "Não consegui ler esse GIF.";
  if(width > MOST || height > MOST) return "Esse GIF é grande demais. O limite é 2048 x 2048.";
  if(begin(w, width, height, count, count == 1)) return "Falta espaço ou memória no PS5.";
  size_t size = (size_t)width * height * 4;
  stbi__context s;
  stbi__gif *g = big_new(sizeof(*g));
  uint8_t *was[2] = {big_new(size), big_new(size)};   /* the last two pictures: some frames go back to the one before */
  uint32_t k = 0;
  int parts;
  if(g && was[0] && was[1]) {
    stbi__start_mem(&s, in, (int)n);
    for(; k < count && !w->failed; k++) {
      uint8_t *u = stbi__gif_load_next(&s, g, &parts, 4, k >= 2 ? was[k % 2] : NULL);
      if(!u || u == (uint8_t *)&s) break;   /* (cut short: what came is kept) */
      add(w, g->out, g->delay < 20 ? 100 : (uint32_t)g->delay);
      memcpy(was[k % 2], g->out, size);
    }
    STBI_FREE(g->out), STBI_FREE(g->background), STBI_FREE(g->history);
  }
  big_free(g), big_free(was[0]), big_free(was[1]);
  return k == count ? NULL : k ? "Esse GIF está incompleto ou estragado." : "Não consegui ler esse GIF.";
}

/* ---- PNG ---- */

/* The next chunk at *at: its data and size, or NULL. */
static const uint8_t *
next(const uint8_t *in, size_t n, size_t *at, const char **kind, uint32_t *size) {
  if(n < 12 || *at > n - 12) return NULL;
  *size = get32(in + *at);
  if(*size > n - *at - 12) return NULL;
  *kind = (const char *)in + *at + 4;
  const uint8_t *data = in + *at + 8;
  *at += (size_t)*size + 12;
  return data;
}

static uint32_t
png_count(const uint8_t *in, size_t n) {
  size_t at = 8;
  const char *kind;
  uint32_t size, frames = 0;
  int animated = 0;
  while(next(in, n, &at, &kind, &size)) {
    if(!memcmp(kind, "acTL", 4)) animated = 1;
    if(!memcmp(kind, "fcTL", 4) && size == 26) frames++;
  }
  return animated ? frames : 0;
}

/* One frame drawn on the canvas, from `one`: a PNG made of the file's own head and this frame's data. */
static int
draw(uint8_t *canvas, uint32_t width, uint32_t height, const uint8_t *f, uint8_t *one, size_t size, uint8_t *before) {
  uint32_t w = get32(f + 4), h = get32(f + 8), x = get32(f + 12), y = get32(f + 16);
  int gw, gh, parts;
  if(!w || !h || w > width || h > height || x > width - w || y > height - h) return -1;
  put32(one + 16, w), put32(one + 20, h);
  uint8_t *px = stbi_load_from_memory(one, (int)size, &gw, &gh, &parts, 4);
  if(!px) return -1;
  if(f[24] == 2) memcpy(before, canvas, (size_t)width * height * 4);
  for(uint32_t v = 0; v < h; v++) {
    uint8_t *c = canvas + ((size_t)(y + v) * width + x) * 4;
    const uint8_t *p = px + (size_t)v * w * 4;
    for(uint32_t u = 0; u < w; u++, c += 4, p += 4) {
      if(!f[25] || p[3] == 255) memcpy(c, p, 4);
      else if(p[3]) {
        uint32_t under = (uint32_t)c[3] * (255 - p[3]) / 255, all = p[3] + under;
        for(int i = 0; i < 3; i++) c[i] = (uint8_t)((p[i] * (uint32_t)p[3] + c[i] * under) / all);
        c[3] = (uint8_t)all;
      }
    }
  }
  stbi_image_free(px);
  return 0;
}

static const char *
apng(writer_t *w, const uint8_t *in, size_t n, uint32_t count) {
  static const char broken[] = "Essa imagem animada está incompleta ou estragada.";
  uint32_t width = get32(in + 16), height = get32(in + 20), size, k = 0;
  if(!width || !height || width > MOST || height > MOST) return "Essa imagem animada é grande demais. O limite é 2048 x 2048.";
  if(begin(w, width, height, count, count == 1)) return "Falta espaço ou memória no PS5.";
  size_t area = (size_t)width * height * 4, at = 8, used = 0, head = 0;
  uint8_t *canvas = big_new(area), *before = big_new(area), *one = big_new(n + 64);
  const uint8_t *data, *f = NULL;
  const char *kind;
  int ok = canvas && before && one, started = 0;
  while(ok && !w->failed) {
    data = next(in, n, &at, &kind, &size);
    int end = !data || !memcmp(kind, "IEND", 4), control = !end && !memcmp(kind, "fcTL", 4) && size == 26;
    if((end || control) && f && used > head) {   /* the frame before is whole */
      put32(one + head, (uint32_t)(used - head - 8));
      memcpy(one + head + 4, "IDAT", 4);
      memset(one + used, 0, 8);   /* (its CRC, which isn't looked at, and the length of the end) */
      memcpy(one + used + 8, "IEND\0\0\0", 8);
      if(!(ok = !draw(canvas, width, height, f, one, used + 16, before))) break;
      uint32_t up = f[20] << 8 | f[21], down = f[22] << 8 | f[23], ms = up * 1000 / (down ? down : 100);
      add(w, canvas, ms < 11 ? 100 : ms);
      k++;
      if(f[24] == 2 && k > 1) memcpy(canvas, before, area);
      else if(f[24]) {
        uint32_t fw = get32(f + 4), fh = get32(f + 8), fx = get32(f + 12), fy = get32(f + 16);
        for(uint32_t v = 0; v < fh; v++) memset(canvas + ((size_t)(fy + v) * width + fx) * 4, 0, (size_t)fw * 4);
      }
    }
    if(end) break;
    if(control) {
      f = data;
      if(!started) head = used;
      started = 1;
      used = head + 8;
    } else if(!memcmp(kind, "IDAT", 4) || !memcmp(kind, "fdAT", 4)) {
      uint32_t skip = kind[0] == 'f' ? 4 : 0;
      if(f && size >= skip) {
        memcpy(one + used, data + skip, size - skip);
        used += size - skip;
      }
    } else if(!started && (!memcmp(kind, "IHDR", 4) || !memcmp(kind, "PLTE", 4) || !memcmp(kind, "tRNS", 4))) {
      if(!used) memcpy(one, mark, used = 8);
      memcpy(one + used, data - 8, (size_t)size + 12);
      used += (size_t)size + 12;
    }
  }
  big_free(canvas), big_free(before), big_free(one);
  return ok && k == count ? NULL : broken;
}

/* ---- */

int
photo_convert(const uint8_t *in, size_t size, const photo_cut_t *cut, const char *out, const char *small, const char **why) {
  writer_t w = {.cut = *cut, .out = fopen(out, "wb"), .small = fopen(small, "wb")};
  uint32_t frames;
  int still = 0;
  *why = NULL;
  if(!w.out || !w.small) *why = "Não consegui gravar a foto no PS5.";
  else if(size < 60 || size > (size_t)64 << 20) *why = "Esse arquivo não é uma imagem que eu consiga ler.";
  else if(!memcmp(in, "GIF8", 4)) *why = gif(&w, in, size);
  else if(!memcmp(in, mark, 8) && (frames = png_count(in, size))) *why = apng(&w, in, size, frames);
  else {
    int width, height, parts;
    uint8_t *px = stbi_load_from_memory(in, (int)size, &width, &height, &parts, 4);
    if(!px) *why = "Esse arquivo não é uma imagem que eu consiga ler. Use GIF, PNG ou JPG.";
    else if(begin(&w, (uint32_t)width, (uint32_t)height, 1, 1)) *why = "Falta espaço ou memória no PS5.";
    else add(&w, px, STILL_MS);
    stbi_image_free(px);
  }
  if(!*why) {
    still = w.total == 1;
    flush_frame(&w);
    if(still) {   /* twice the same: the home screen takes it as it does the others */
      w.wrote++;
      flush_frame(&w);
    }
    chunk(&w, w.out, "IEND", NULL, 0, NULL, 0);
  }
  if((w.out && fclose(w.out)) || (w.small && fclose(w.small)) || w.failed) if(!*why) *why = "Falta espaço no PS5 para guardar a foto.";
  big_free(w.square), big_free(w.raw), big_free(w.packed);
  if(!*why) return still ? 1 : (int)w.total;
  unlink(out), unlink(small);
  return -1;
}

int
photo_frames(const char *path) {
  uint8_t head[53];
  FILE *f = fopen(path, "rb");
  if(!f) return -1;
  size_t n = fread(head, 1, sizeof(head), f);
  fclose(f);
  if(n != sizeof(head) || memcmp(head, mark, 8) || memcmp(head + 37, "acTL", 4)) return -1;
  return get32(head + 45) == 1 ? 1 : (int)get32(head + 41);
}
