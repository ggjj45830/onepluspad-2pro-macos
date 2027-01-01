/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Uncompressed 24/32-bit BMP decoder for the UniXNU picker background.
 *
 * The theme ships one picture as a plain BMP so the boot manager needs no
 * zlib or JPEG code.  The image is scaled to cover the whole canvas keeping
 * its proportions (the middle of the long side is kept) and written as
 * opaque pixels.  Every malformed input is rejected with a code; the caller
 * then keeps its black background.
 *
 * Pure C so the host tests compile it unchanged.
 */
#ifndef PICKER_BMP_H
#define PICKER_BMP_H

#include "PickerCanvas.h"

#define PICKER_BMP_OK        0
#define PICKER_BMP_E_SIZE    1  /* truncated header or pixel data */
#define PICKER_BMP_E_MAGIC   2  /* not a BMP file */
#define PICKER_BMP_E_FORMAT  3  /* not an uncompressed 24/32-bit BGR(A) image */
#define PICKER_BMP_E_DIM     4  /* zero, negative or over-large dimensions */

#define PICKER_BMP_MAX_DIM   4096U

static inline const char *picker_bmp_error (int code)
{
  switch (code) {
    case PICKER_BMP_OK:       return "ok";
    case PICKER_BMP_E_SIZE:   return "truncated";
    case PICKER_BMP_E_MAGIC:  return "not a BMP";
    case PICKER_BMP_E_FORMAT: return "unsupported BMP format";
    case PICKER_BMP_E_DIM:    return "bad BMP dimensions";
    default:                  return "BMP error";
  }
}

static inline pcv_u32 picker_bmp_le16 (const pcv_u8 *p)
{
  return (pcv_u32)p[0] | ((pcv_u32)p[1] << 8);
}

static inline pcv_u32 picker_bmp_le32 (const pcv_u8 *p)
{
  return (pcv_u32)p[0] | ((pcv_u32)p[1] << 8) | ((pcv_u32)p[2] << 16) | ((pcv_u32)p[3] << 24);
}

static inline int picker_bmp_decode (const pcv_u8 *d, pcv_u32 n, struct pcv_canvas *cv)
{
  pcv_u32  off, dib, w, h, bpp, comp, stride, x0, y0, sw, sh;
  int      topdown = 0;

  if (cv == 0 || cv->px == 0 || cv->w == 0 || cv->h == 0) {
    return PICKER_BMP_E_DIM;
  }
  if (d == 0 || n < 54u) {
    return PICKER_BMP_E_SIZE;
  }
  if (d[0] != 'B' || d[1] != 'M') {
    return PICKER_BMP_E_MAGIC;
  }
  off = picker_bmp_le32 (d + 10);
  dib = picker_bmp_le32 (d + 14);
  if (dib < 40u) {
    return PICKER_BMP_E_FORMAT;
  }
  w = picker_bmp_le32 (d + 18);
  h = picker_bmp_le32 (d + 22);
  if ((h & 0x80000000u) != 0) {
    topdown = 1;
    h       = (~h) + 1u;
  }
  if (w == 0 || h == 0 || w > PICKER_BMP_MAX_DIM || h > PICKER_BMP_MAX_DIM || w >= 0x80000000u) {
    return PICKER_BMP_E_DIM;
  }
  if (picker_bmp_le16 (d + 26) != 1u) {
    return PICKER_BMP_E_FORMAT;
  }
  bpp  = picker_bmp_le16 (d + 28);
  comp = picker_bmp_le32 (d + 30);
  if (bpp != 24u && bpp != 32u) {
    return PICKER_BMP_E_FORMAT;
  }
  if (comp == 3u) {
    /* BI_BITFIELDS: only the usual masks, bytes blue, green, red, alpha. */
    if (bpp != 32u) {
      return PICKER_BMP_E_FORMAT;
    }
    if (n < 66u) {
      return PICKER_BMP_E_SIZE;
    }
    if (picker_bmp_le32 (d + 54) != 0x00FF0000u || picker_bmp_le32 (d + 58) != 0x0000FF00u ||
        picker_bmp_le32 (d + 62) != 0x000000FFu)
    {
      return PICKER_BMP_E_FORMAT;
    }
  } else if (comp != 0u) {
    return PICKER_BMP_E_FORMAT;
  }

  stride = ((w * bpp + 31u) / 32u) * 4u;
  if (off < 54u || (pcv_u64)off + (pcv_u64)stride * h > (pcv_u64)n) {
    return PICKER_BMP_E_SIZE;
  }

  /* Cover the canvas: keep proportions, crop the middle of the long side. */
  if ((pcv_u64)w * cv->h >= (pcv_u64)cv->w * h) {
    sw = (pcv_u32)(((pcv_u64)h * cv->w) / cv->h);
    if (sw > w) {
      sw = w;
    }
    sh = h;
    x0 = (w - sw) / 2u;
    y0 = 0;
  } else {
    sh = (pcv_u32)(((pcv_u64)w * cv->h) / cv->w);
    if (sh > h) {
      sh = h;
    }
    sw = w;
    x0 = 0;
    y0 = (h - sh) / 2u;
  }
  if (sw == 0) {
    sw = 1;
  }
  if (sh == 0) {
    sh = 1;
  }

  for (pcv_u32 y = 0; y < cv->h; ++y) {
    pcv_u32        sy  = y0 + (pcv_u32)(((pcv_u64)y * sh) / cv->h);
    const pcv_u8   *row = d + off + (pcv_u64)(topdown ? sy : (h - 1u - sy)) * stride;
    pcv_u32        *out = cv->px + (pcv_u64)y * cv->w;
    for (pcv_u32 x = 0; x < cv->w; ++x) {
      pcv_u32        sx = x0 + (pcv_u32)(((pcv_u64)x * sw) / cv->w);
      const pcv_u8   *p  = row + (pcv_u64)sx * (bpp / 8u);
      out[x] = 0xFF000000u | ((pcv_u32)p[2] << 16) | ((pcv_u32)p[1] << 8) | (pcv_u32)p[0];
    }
  }
  return PICKER_BMP_OK;
}

#endif /* PICKER_BMP_H */
