// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host tests for the picker background: the software canvas (PickerCanvas.h)
// and the uncompressed BMP decoder (PickerBmp.h).  Pure C, no EFI deps; the
// same headers are compiled unchanged into the boot manager.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../PickerCanvas.h"
#include "../PickerBmp.h"

static struct pcv_canvas make(pcv_u32 *px, pcv_u32 w, pcv_u32 h)
{
    struct pcv_canvas cv = { px, w, h };
    return cv;
}

static void test_fill_and_bounds(void)
{
    static pcv_u32 px[12];
    struct pcv_canvas cv = make(px, 4, 3);
    memset(px, 0, sizeof px);
    pcv_fill(&cv, 0, 0, 4, 3, PCV_RGB(1, 2, 3), 255U);
    for (int i = 0; i < 12; ++i) {
        assert(px[i] == pcv_pix(PCV_RGB(1, 2, 3)));
    }
    // Out-of-range rectangles must be clipped, not overflow.
    pcv_fill(&cv, 3, 2, 9, 9, PCV_RGB(255, 0, 0), 255U);
    assert(px[11] == pcv_pix(PCV_RGB(255, 0, 0)));
    pcv_fill(&cv, 10, 10, 4, 4, PCV_RGB(9, 9, 9), 255U); // fully outside: no-op
    pcv_px(&cv, 4, 0, PCV_RGB(9, 9, 9), 255U);           // outside: no-op
    assert(px[0] == pcv_pix(PCV_RGB(1, 2, 3)));
    // Alpha 0 keeps the destination.
    pcv_fill(&cv, 0, 0, 1, 1, PCV_RGB(9, 9, 9), 0U);
    assert(px[0] == pcv_pix(PCV_RGB(1, 2, 3)));
}

static void test_mix(void)
{
    // 50% blend of red over blue = midpoint, rounded towards each channel.
    pcv_u32 dst = pcv_pix(PCV_RGB(0, 0, 255));
    pcv_u32 m   = pcv_mix(dst, PCV_RGB(255, 0, 0), 128U);
    pcv_u32 r = (m >> 16) & 0xFF, g = (m >> 8) & 0xFF, b = m & 0xFF;
    assert(abs((int)r - 128) <= 1 && g == 0 && abs((int)b - 127) <= 1);
    assert(pcv_mix(dst, PCV_RGB(1, 2, 3), 0U) == dst);
    assert(pcv_mix(dst, PCV_RGB(1, 2, 3), 255U) == pcv_pix(PCV_RGB(1, 2, 3)));
}

static void test_copy(void)
{
    static pcv_u32 a[6], b[6];
    struct pcv_canvas src = make(a, 3, 2), dst = make(b, 3, 2);
    for (int i = 0; i < 6; ++i) {
        a[i] = pcv_pix(PCV_RGB(i, 0, i));
    }
    pcv_copy(&dst, &src, 0, 0, 3, 2);
    assert(memcmp(a, b, sizeof a) == 0);
    pcv_fill(&dst, 0, 0, 3, 2, PCV_RGB(9, 9, 9), 255U);
    pcv_copy(&dst, &src, 1, 0, 2, 1); // clipped sub-rectangle
    assert(b[1] == a[1] && b[2] == a[2] && b[0] == pcv_pix(PCV_RGB(9, 9, 9)));
}

static void test_rle(void)
{
    static pcv_u32 px[6];
    struct pcv_canvas cv = make(px, 3, 2);
    // 2-bit RLE over 6 pixels: (count-1)<<2 | coverage. Full cover, then skip.
    const pcv_u8 rle[] = { (1u << 2) | 3u, (1u << 2) | 0u, (1u << 2) | 3u };
    memset(px, 0, sizeof px);
    pcv_rle(&cv, 0, 0, 3, 2, rle, PCV_RGB(10, 20, 30), 255U);
    assert(px[0] == pcv_pix(PCV_RGB(10, 20, 30)));
    assert(px[1] == pcv_pix(PCV_RGB(10, 20, 30)));
    assert(px[2] == 0);
    assert(px[3] == 0);
    assert(px[4] == pcv_pix(PCV_RGB(10, 20, 30)));
    assert(px[5] == pcv_pix(PCV_RGB(10, 20, 30)));
    // Coverage 1/3, 2/3 must darken proportionally, never overflow.
    // The stream must cover exactly w*h pixels (1+1+1+3 = 6).
    const pcv_u8 rle2[] = { (0u << 2) | 1u, (0u << 2) | 2u, (0u << 2) | 3u, (2u << 2) | 0u };
    memset(px, 0, sizeof px);
    pcv_rle(&cv, 0, 0, 3, 2, rle2, PCV_RGB(255, 255, 255), 255U);
    assert(px[0] > 0 && px[0] < pcv_pix(PCV_RGB(255, 255, 255)));
    assert(px[1] > px[0] && px[1] < pcv_pix(PCV_RGB(255, 255, 255)));
    assert(px[2] == pcv_pix(PCV_RGB(255, 255, 255)));
    assert(px[3] == 0);
    assert(px[4] == 0);
    assert(px[5] == 0);
}

// Build a minimal uncompressed 24-bit BMP (bottom-up) in a buffer.
static int build_bmp(pcv_u8 *buf, pcv_u32 w, pcv_u32 h, pcv_u32 bpp, pcv_u32 comp)
{
    pcv_u32 stride = ((w * bpp + 31u) / 32u) * 4u;
    pcv_u32 off    = 54u + ((comp == 3u) ? 12u : 0u);
    pcv_u32 n      = off + stride * h;
    memset(buf, 0, n);
    buf[0] = 'B'; buf[1] = 'M';
    buf[10] = (pcv_u8)off; buf[14] = 40u;
    buf[18] = (pcv_u8)w; buf[22] = (pcv_u8)h;
    buf[26] = 1u; buf[28] = (pcv_u8)bpp;
    buf[30] = (pcv_u8)comp;
    return (int)n;
}

static void set_px24(pcv_u8 *buf, pcv_u32 stride, pcv_u32 h, pcv_u32 x, pcv_u32 y,
                     pcv_u8 r, pcv_u8 g, pcv_u8 b)
{
    pcv_u8 *p = buf + 54u + (pcv_u64)(h - 1u - y) * stride + (pcv_u64)x * 3u;
    p[0] = b; p[1] = g; p[2] = r;
}

static void test_bmp_valid_cover(void)
{
    pcv_u32  stride = 8u; // 2 px * 3 B, padded to 4
    static pcv_u8 buf[128];
    static pcv_u32 out[16];
    int n = build_bmp(buf, 2, 2, 24, 0);
    assert(n == (int)(54u + stride * 2u));
    set_px24(buf, stride, 2, 0, 0, 255, 0, 0);
    set_px24(buf, stride, 2, 1, 0, 0, 255, 0);
    set_px24(buf, stride, 2, 0, 1, 0, 0, 255);
    set_px24(buf, stride, 2, 1, 1, 255, 255, 255);
    struct pcv_canvas cv = make(out, 4, 4);
    memset(out, 0xEE, sizeof out);
    int rc = picker_bmp_decode(buf, (pcv_u32)n, &cv);
    assert(rc == PICKER_BMP_OK);
    // 2x2 upscaled 2x: each source pixel fills a 2x2 block, rows upright.
    // Top-left red, top-right green, bottom-left blue, bottom-right white.
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            pcv_u32 r = ((x < 2) == (y < 2)) ? 255 : 0;
            pcv_u32 g = (x >= 2) ? 255 : 0;
            pcv_u32 b = (y >= 2) ? 255 : 0;
            assert(out[y * 4 + x] == pcv_pix(PCV_RGB(r, g, b)));
        }
    }
}

static void test_bmp_topdown(void)
{
    static pcv_u8 buf[128];
    static pcv_u32 out[4];
    pcv_u32 stride = 8u;
    int n = build_bmp(buf, 2, 1, 24, 0);
    buf[22] = buf[23] = buf[24] = buf[25] = 0xFFu; // height -1: top-down
    pcv_u8 *p = buf + 54u;        // top-down row 0 first
    p[0] = 10; p[1] = 20; p[2] = 30;
    p[3] = 40; p[4] = 50; p[5] = 60;
    struct pcv_canvas cv = make(out, 2, 1);
    assert(picker_bmp_decode(buf, (pcv_u32)n, &cv) == PICKER_BMP_OK);
    assert(out[0] == pcv_pix(PCV_RGB(30, 20, 10)));
    assert(out[1] == pcv_pix(PCV_RGB(60, 50, 40)));
    (void)stride;
}

static void set_le32(pcv_u8 *p, pcv_u32 v)
{
    p[0] = (pcv_u8)v; p[1] = (pcv_u8)(v >> 8); p[2] = (pcv_u8)(v >> 16); p[3] = (pcv_u8)(v >> 24);
}

static void test_bmp_32_bitfields(void)
{
    static pcv_u8 buf[128];
    static pcv_u32 out[4];
    int n = build_bmp(buf, 1, 1, 32, 3);
    assert(n == 66 + 4);
    // BI_BITFIELDS masks in the standard R,G,B order right after the DIB.
    set_le32(buf + 54u, 0x00FF0000u);
    set_le32(buf + 58u, 0x0000FF00u);
    set_le32(buf + 62u, 0x000000FFu);
    pcv_u8 *px = buf + 66u;
    px[0] = 1; px[1] = 2; px[2] = 3; px[3] = 0xFF; // B,G,R,A
    struct pcv_canvas cv = make(out, 1, 1);
    assert(picker_bmp_decode(buf, (pcv_u32)n, &cv) == PICKER_BMP_OK);
    assert(out[0] == pcv_pix(PCV_RGB(3, 2, 1)));
    // Wrong mask order must be rejected.
    set_le32(buf + 54u, 0x000000FFu);
    assert(picker_bmp_decode(buf, (pcv_u32)n, &cv) == PICKER_BMP_E_FORMAT);
}

static void test_bmp_rejects(void)
{
    static pcv_u8 buf[128];
    static pcv_u32 out[4];
    struct pcv_canvas cv = make(out, 2, 2);

    assert(picker_bmp_decode(NULL, 0, &cv) == PICKER_BMP_E_SIZE);
    int n = build_bmp(buf, 2, 2, 24, 0);
    assert(picker_bmp_decode(buf, 53u, &cv) == PICKER_BMP_E_SIZE);  // truncated header
    buf[0] = 'X';                                                   // bad magic
    assert(picker_bmp_decode(buf, (pcv_u32)n, &cv) == PICKER_BMP_E_MAGIC);
    buf[0] = 'B';
    assert(picker_bmp_decode(buf, (pcv_u32)(n - 1u), &cv) == PICKER_BMP_E_SIZE); // short pixels
    build_bmp(buf, 2, 2, 8, 0);                                     // 8-bit paletted
    assert(picker_bmp_decode(buf, (pcv_u32)(54 + 64), &cv) == PICKER_BMP_E_FORMAT);
    build_bmp(buf, 2, 2, 24, 1);                                    // RLE compression
    assert(picker_bmp_decode(buf, (pcv_u32)(54 + 64), &cv) == PICKER_BMP_E_FORMAT);
    build_bmp(buf, 0, 2, 24, 0);                                    // zero width
    assert(picker_bmp_decode(buf, (pcv_u32)(54 + 64), &cv) == PICKER_BMP_E_DIM);
    build_bmp(buf, 2, 2, 24, 0);                                    // DIB too small
    buf[14] = 12u;
    assert(picker_bmp_decode(buf, (pcv_u32)(54 + 64), &cv) == PICKER_BMP_E_FORMAT);
    // Huge dimensions are rejected before any allocation (header only, no pixels).
    memset(buf, 0, sizeof buf);
    buf[0] = 'B'; buf[1] = 'M';
    buf[10] = 54u; buf[14] = 40u;
    set_le32(buf + 18u, 8192u);
    set_le32(buf + 22u, 8192u);
    buf[26] = 1u; buf[28] = 24u; buf[30] = 0u;
    assert(picker_bmp_decode(buf, 54u, &cv) == PICKER_BMP_E_DIM);
    // Error strings are always non-NULL.
    for (int i = -1; i < 6; ++i) {
        assert(picker_bmp_error(i) != NULL && picker_bmp_error(i)[0] != 0);
    }
    // Degenerate canvas is rejected, not crashed on.
    pcv_u32 one = 0;
    struct pcv_canvas bad = make(&one, 0, 0);
    n = build_bmp(buf, 2, 2, 24, 0);
    assert(picker_bmp_decode(buf, (pcv_u32)n, &bad) == PICKER_BMP_E_DIM);
}

// Long side cropped in the middle: a 4x2 picture on a 2x2 canvas keeps the centre columns.
static void test_bmp_cover_crop(void)
{
    static pcv_u8 buf[128];
    static pcv_u32 out[4];
    pcv_u32 stride = 16u; // 4 px * 3 B -> 12, padded to 16... rounded to 12? ((4*24+31)/32)*4 = 12
    stride = 12u;
    int n = build_bmp(buf, 4, 2, 24, 0);
    for (pcv_u32 x = 0; x < 4; ++x) {
        for (pcv_u32 y = 0; y < 2; ++y) {
            set_px24(buf, stride, 2, x, y, (pcv_u8)(x * 60u), 0, (pcv_u8)(y * 40u));
        }
    }
    struct pcv_canvas cv = make(out, 2, 2);
    assert(picker_bmp_decode(buf, (pcv_u32)n, &cv) == PICKER_BMP_OK);
    // sw = h * cw / ch = 2, x0 = (4 - 2) / 2 = 1: source columns 1 and 2.
    assert(out[0] == pcv_pix(PCV_RGB(60, 0, 0)));
    assert(out[1] == pcv_pix(PCV_RGB(120, 0, 0)));
    assert(out[2] == pcv_pix(PCV_RGB(60, 0, 40)));
    assert(out[3] == pcv_pix(PCV_RGB(120, 0, 40)));
}

int main(void)
{
    test_fill_and_bounds();
    test_mix();
    test_copy();
    test_rle();
    test_bmp_valid_cover();
    test_bmp_topdown();
    test_bmp_32_bitfields();
    test_bmp_rejects();
    test_bmp_cover_crop();
    puts("picker-canvas: all host tests passed");
    return 0;
}
