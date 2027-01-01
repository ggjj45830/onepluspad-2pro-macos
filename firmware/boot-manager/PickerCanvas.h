/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Software canvas for the UniXNU graphical picker.
 *
 * Pixels are 32-bit, in the byte order of EFI_GRAPHICS_OUTPUT_BLT_PIXEL
 * (blue, green, red, alpha) on a little-endian machine, the same layout
 * PIX(r, g, b) in UiPicker.c always used.  Colours passed to the helpers are
 * 0x00RRGGBB; canvas pixels carry 0xFF in the top byte.
 *
 * Pure C so the host tests compile it unchanged.
 */
#ifndef PICKER_CANVAS_H
#define PICKER_CANVAS_H

#ifdef __UINT64_TYPE__
typedef __UINT8_TYPE__   pcv_u8;
typedef __UINT32_TYPE__  pcv_u32;
typedef __UINT64_TYPE__  pcv_u64;
#else
typedef unsigned char      pcv_u8;
typedef unsigned int       pcv_u32;
typedef unsigned long long pcv_u64;
#endif

#define PCV_RGB(r, g, b) \
  (((pcv_u32)(r) << 16) | ((pcv_u32)(g) << 8) | (pcv_u32)(b))

struct pcv_canvas {
  pcv_u32 *px;
  pcv_u32  w, h;
};

/* Opaque canvas pixel for a 0x00RRGGBB colour. */
static inline pcv_u32 pcv_pix (pcv_u32 rgb)
{
  return rgb | 0xFF000000u;
}

/* Blend rgb at coverage a (0..255) over an opaque canvas pixel. */
static inline pcv_u32 pcv_mix (pcv_u32 dst, pcv_u32 rgb, pcv_u32 a)
{
  pcv_u32  ia;
  pcv_u32  b, g, r;

  if (a == 0) {
    return dst;
  }
  if (a >= 255u) {
    return pcv_pix (rgb);
  }
  ia = 255u - a;
  b  = (((rgb & 0xFFu) * a) + ((dst & 0xFFu) * ia) + 127u) / 255u;
  g  = ((((rgb >> 8) & 0xFFu) * a) + (((dst >> 8) & 0xFFu) * ia) + 127u) / 255u;
  r  = ((((rgb >> 16) & 0xFFu) * a) + (((dst >> 16) & 0xFFu) * ia) + 127u) / 255u;
  return (r << 16) | (g << 8) | b | 0xFF000000u;
}

static inline void pcv_px (struct pcv_canvas *cv, pcv_u32 x, pcv_u32 y, pcv_u32 rgb, pcv_u32 a)
{
  if (cv == 0 || cv->px == 0 || x >= cv->w || y >= cv->h || a == 0) {
    return;
  }
  cv->px[(pcv_u64)y * cv->w + x] = pcv_mix (cv->px[(pcv_u64)y * cv->w + x], rgb, a);
}

static inline void pcv_fill (struct pcv_canvas *cv, pcv_u32 x, pcv_u32 y, pcv_u32 w, pcv_u32 h,
                             pcv_u32 rgb, pcv_u32 a)
{
  pcv_u32  i, j;

  if (cv == 0 || cv->px == 0 || a == 0 || x >= cv->w || y >= cv->h) {
    return;
  }
  if (w > cv->w - x) {
    w = cv->w - x;
  }
  if (h > cv->h - y) {
    h = cv->h - y;
  }
  for (j = 0; j < h; ++j) {
    pcv_u32  *row = cv->px + (pcv_u64)(y + j) * cv->w + x;
    if (a >= 255u) {
      pcv_u32  p = pcv_pix (rgb);
      for (i = 0; i < w; ++i) {
        row[i] = p;
      }
    } else {
      for (i = 0; i < w; ++i) {
        row[i] = pcv_mix (row[i], rgb, a);
      }
    }
  }
}

/* Copy a rectangle between two canvases of the same size. */
static inline void pcv_copy (struct pcv_canvas *dst, const struct pcv_canvas *src,
                             pcv_u32 x, pcv_u32 y, pcv_u32 w, pcv_u32 h)
{
  pcv_u32  j;

  if (dst == 0 || src == 0 || dst->px == 0 || src->px == 0 || x >= dst->w || y >= dst->h) {
    return;
  }
  if (w > dst->w - x) {
    w = dst->w - x;
  }
  if (h > dst->h - y) {
    h = dst->h - y;
  }
  for (j = 0; j < h; ++j) {
    pcv_u32  *drow = dst->px + (pcv_u64)(y + j) * dst->w + x;
    const pcv_u32  *srow = src->px + (pcv_u64)(y + j) * src->w + x;
    for (pcv_u32 i = 0; i < w; ++i) {
      drow[i] = srow[i];
    }
  }
}

/* 2-bit coverage RLE over the rectangle at (x, y): count = (b >> 2) + 1,
 * coverage = b & 3.  The rectangle must lie inside the canvas. */
static inline void pcv_rle (struct pcv_canvas *cv, pcv_u32 x, pcv_u32 y, pcv_u32 w, pcv_u32 h,
                            const pcv_u8 *rle, pcv_u32 rgb, pcv_u32 a)
{
  pcv_u32   total, i = 0, col = 0;
  pcv_u32  *row;

  if (cv == 0 || cv->px == 0 || rle == 0 || w == 0 || h == 0 || x >= cv->w || y >= cv->h ||
      w > cv->w - x || h > cv->h - y)
  {
    return;
  }
  total = w * h;
  row   = cv->px + (pcv_u64)y * cv->w + x;
  while (i < total) {
    pcv_u32  b   = *rle++;
    pcv_u32  n   = (b >> 2) + 1u;
    pcv_u32  cov = b & 3u;
    pcv_u32  ca  = (cov >= 3u) ? a : ((a * cov) / 3u);
    while (n-- > 0 && i < total) {
      if (cov != 0) {
        row[col] = pcv_mix (row[col], rgb, ca);
      }
      ++i;
      if (++col == w) {
        col = 0;
        row += cv->w;
      }
    }
  }
}

#endif /* PICKER_CANVAS_H */
