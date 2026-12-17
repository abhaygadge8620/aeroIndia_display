#ifndef MAIN_DISPLAY_BGR_DRAW_H
#define MAIN_DISPLAY_BGR_DRAW_H

/*
 * Minimal raster drawing on 8-bit BGR images (OpenCV channel order), shared
 * by modules that render into frames without OpenCV/cairo: the
 * video-unavailable frame (main_runtime.c) and the ADS-B PPI overlay
 * (adsb_tracker.c).  Everything is clipped to the canvas; out-of-range
 * coordinates are safe.  Text uses a built-in 5x7 ASCII font (non-ASCII
 * bytes draw as '?').
 */

#include <stdbool.h>
#include <stddef.h>

#define BGR_GLYPH_W 5
#define BGR_GLYPH_H 7
#define BGR_GLYPH_ADVANCE 6

typedef struct
{
    unsigned char *pixels;   /* row-major, 3 bytes per pixel (B, G, R) */
    int width;
    int height;
    size_t stride;           /* bytes per row, >= width * 3 */
} BgrCanvas;

#ifdef __cplusplus
extern "C" {
#endif

bool bgr_canvas_valid(const BgrCanvas *canvas);

void bgr_set_pixel(BgrCanvas *canvas, int x, int y, const unsigned char bgr[3]);
void bgr_fill_rect(BgrCanvas *canvas, int x, int y, int w, int h,
                   const unsigned char bgr[3]);
/* Multiplies every channel in the rectangle by percent/100. */
void bgr_darken_rect(BgrCanvas *canvas, int x, int y, int w, int h,
                     unsigned int percent);
/* Straight line; thickness >= 1 (square pen). */
void bgr_line(BgrCanvas *canvas, int x0, int y0, int x1, int y1,
              int thickness, const unsigned char bgr[3]);
/* 1-pixel circle outline (midpoint algorithm). */
void bgr_circle(BgrCanvas *canvas, int cx, int cy, int radius,
                const unsigned char bgr[3]);
void bgr_fill_circle(BgrCanvas *canvas, int cx, int cy, int radius,
                     const unsigned char bgr[3]);

/* Text width in pixels at `scale` (each font pixel becomes scale x scale). */
int bgr_text_width(const char *text, int scale);
/* Text with its top-left corner at (x, y). */
void bgr_text(BgrCanvas *canvas, const char *text, int x, int y, int scale,
              const unsigned char bgr[3]);
/* Text with a 1-cell halo in `outline` around `fill` (readable on any
 * background, like OpenCV's thick-then-thin putText). */
void bgr_text_outlined(BgrCanvas *canvas, const char *text, int x, int y,
                       int scale, const unsigned char fill[3],
                       const unsigned char outline[3]);

/* dst = alpha * src + (1 - alpha) * dst, same size canvases. */
void bgr_blend(BgrCanvas *dst, const BgrCanvas *src, double alpha);

#ifdef __cplusplus
}
#endif

#endif
