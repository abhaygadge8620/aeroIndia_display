#ifndef MAIN_DISPLAY_AHRS_OBJECT_RENDERER_H
#define MAIN_DISPLAY_AHRS_OBJECT_RENDERER_H

/*
 * C11 port of modules/ahrs_onject_renderer.py (RollPitchOverlay): roll and
 * pitch indicator images rotated by the current attitude, fitted into their
 * rectangles, alpha-blended onto a BGR frame, with numeric readouts below.
 * Display only.
 *
 * Images are 8-bit BGRA (OpenCV IMREAD_UNCHANGED channel order), the frame is
 * 8-bit BGR (bgr_draw.h).  Angles are degrees; positive values rotate the
 * indicator clockwise on screen (Python rotates by -angle with OpenCV's
 * counter-clockwise-positive convention).
 */

#include <stdbool.h>
#include <stddef.h>

#include "bgr_draw.h"

#define AHRS_DEFAULT_ASSETS_DIR "../assets"
#define AHRS_FALLBACK_SIZE 200

typedef struct
{
    unsigned char *pixels;   /* B, G, R, A per pixel, row-major */
    int width;
    int height;
    size_t stride;           /* bytes per row, >= width * 4 */
} BgraImage;

typedef struct
{
    int x, y, width, height;
} AhrsRect;

typedef struct
{
    BgraImage roll;          /* owned */
    BgraImage pitch;         /* owned */
    AhrsRect roll_rect;      /* default (10, 10, 100, 120) */
    AhrsRect pitch_rect;     /* default (120, 10, 100, 120) */
    bool roll_is_fallback;   /* true when the "ROLL" placeholder is used */
    bool pitch_is_fallback;
} RollPitchOverlay;

#ifdef __cplusplus
extern "C" {
#endif

/* ---- BGRA image helpers (Python module-level functions) ---- */

bool bgra_image_alloc(BgraImage *image, int width, int height);  /* zeroed */
void bgra_image_free(BgraImage *image);

/* Loads an image file as BGRA (alpha 255 when the file has none) using
 * OpenCV imread.  False when the file is missing or unreadable. */
bool bgra_image_load(const char *path, BgraImage *image);

/* _rotate_keep_bounds_rgba: rotate about (w/2, h/2) by angle_deg
 * (counter-clockwise positive), enlarging the canvas to keep all corners;
 * new corners are transparent.  Bilinear. */
bool bgra_image_rotate_keep_bounds(const BgraImage *source, double angle_deg,
                                   BgraImage *rotated);

/* _fit_rgba_to_wh: scale to fit W x H keeping aspect (area averaging when
 * shrinking, bilinear when enlarging) and centre on a transparent canvas. */
bool bgra_image_fit(const BgraImage *source, int width, int height,
                    BgraImage *fitted);

/* _alpha_blit: alpha-blend `source` onto `frame` with its top-left at (x, y);
 * clipped; result truncated like numpy astype(uint8). */
void bgra_alpha_blit(BgrCanvas *frame, const BgraImage *source, int x, int y);

/* ---- RollPitchOverlay ---- */

AhrsRect ahrs_default_roll_rect(void);
AhrsRect ahrs_default_pitch_rect(void);

/* __init__: loads <assets_dir>/<roll_file> and <assets_dir>/<pitch_file>
 * (NULL arguments take the Python defaults "../assets", "roll.png",
 * "pitch.png"; NULL rects take the defaults).  A missing image becomes a
 * 200x200 transparent placeholder with "ROLL"/"PITCH" text, as in Python.
 * Returns false only on allocation failure. */
bool roll_pitch_overlay_init(RollPitchOverlay *overlay, const char *assets_dir,
                             const char *roll_file, const char *pitch_file,
                             const AhrsRect *roll_rect,
                             const AhrsRect *pitch_rect);

/* Same, from images already in memory (copied); NULL image -> placeholder. */
bool roll_pitch_overlay_init_images(RollPitchOverlay *overlay,
                                    const BgraImage *roll,
                                    const BgraImage *pitch,
                                    const AhrsRect *roll_rect,
                                    const AhrsRect *pitch_rect);

/* draw: roll indicator rotated by -roll_deg into roll_rect with the "%.1f"
 * readout in green at (x + 30, y + h + 20) baseline; pitch likewise at
 * (x + 40, ...).  Returns false only on allocation failure. */
bool roll_pitch_overlay_draw(const RollPitchOverlay *overlay, BgrCanvas *frame,
                             double roll_deg, double pitch_deg);

void roll_pitch_overlay_destroy(RollPitchOverlay *overlay);

#ifdef __cplusplus
}
#endif

#endif
