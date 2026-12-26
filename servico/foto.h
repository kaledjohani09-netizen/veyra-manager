/* A picture as the home screen plays it: see foto.c. SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include <stdint.h>

void *big_new(size_t size);        /* zeroed; NULL when there is no room */
void big_free(void *p);

/* The square of a picture that is used: its middle, in 10000ths of the width and of the height, and its side, in 10000ths
   of the shorter of them. Whatever they say, the square is moved into the picture. */
typedef struct { int x, y, side; } photo_cut_t;

/* GIF, animated PNG, PNG or JPEG -> `out`, an animated PNG of whole square frames, and `small`, its first one as a plain
   PNG. Returns the number of frames (1: a still), or -1 with the reason in `why`. */
int photo_convert(const uint8_t *in, size_t size, const photo_cut_t *cut, const char *out, const char *small, const char **why);
/* The frames of a file made above, or -1. */
int photo_frames(const char *path);
