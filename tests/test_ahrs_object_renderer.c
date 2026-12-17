/* RollPitchOverlay port (ahrs_onject_renderer.py): rotation bounds, fit and
 * centring, alpha blending and clipping, placeholder images, asset loading
 * and the drawn indicators with green readouts. */
#include "ahrs_object_renderer.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

static BgrCanvas new_canvas(int width, int height, unsigned char fill)
{
    BgrCanvas canvas = {malloc((size_t)width * height * 3U), width, height, (size_t)width * 3U};
    memset(canvas.pixels, fill, (size_t)width * height * 3U);
    return canvas;
}

static unsigned char *px(const BgrCanvas *c, int x, int y)
{
    return c->pixels + (size_t)y * c->stride + (size_t)x * 3U;
}

static unsigned char *bgra_px(const BgraImage *image, int x, int y)
{
    return image->pixels + (size_t)y * image->stride + (size_t)x * 4U;
}

static void fill_bgra(BgraImage *image, unsigned char b, unsigned char g,
                      unsigned char r, unsigned char a)
{
    for (int y = 0; y < image->height; ++y)
        for (int x = 0; x < image->width; ++x)
        {
            unsigned char *p = bgra_px(image, x, y);
            p[0] = b; p[1] = g; p[2] = r; p[3] = a;
        }
}

static bool region_has(const BgrCanvas *c, int x0, int y0, int x1, int y1,
                       int b, int g, int r)
{
    for (int y = y0; y < y1 && y < c->height; ++y)
        for (int x = x0; x < x1 && x < c->width; ++x)
        {
            const unsigned char *p = px(c, x, y);
            if (b < 0 ? (p[0] | p[1] | p[2]) != 0 : (p[0] == b && p[1] == g && p[2] == r))
                return true;
        }
    return false;
}

static bool file_exists(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL)
        return false;
    fclose(file);
    return true;
}

int main(void)
{
    BgraImage source, out;
    RollPitchOverlay overlay;

    /* Rotation keeps bounds: 100x50 at 0 deg is unchanged, at 90 deg 50x100. */
    CHECK(bgra_image_alloc(&source, 100, 50));
    fill_bgra(&source, 10, 20, 30, 255);
    bgra_px(&source, 3, 4)[0] = 99;
    CHECK(bgra_image_rotate_keep_bounds(&source, 0.0, &out));
    CHECK(out.width == 100 && out.height == 50);
    CHECK(bgra_px(&out, 3, 4)[0] == 99 && bgra_px(&out, 50, 25)[3] == 255);
    bgra_image_free(&out);
    CHECK(bgra_image_rotate_keep_bounds(&source, 90.0, &out));
    CHECK(out.width == 50 && out.height == 100);
    CHECK(bgra_px(&out, 25, 50)[2] == 30 && bgra_px(&out, 25, 50)[3] == 255);
    bgra_image_free(&out);
    CHECK(bgra_image_rotate_keep_bounds(&source, 45.0, &out));
    CHECK(out.width == 106 && out.height == 106);
    CHECK(bgra_px(&out, 0, 0)[3] == 0);              /* new corner transparent */
    CHECK(bgra_px(&out, 53, 53)[3] == 255);
    bgra_image_free(&out);
    CHECK(!bgra_image_rotate_keep_bounds(&source, NAN, &out));

    /* Fit: enlarge 100x50 into 200x200 -> 200x100 centred at y = 50. */
    CHECK(bgra_image_fit(&source, 200, 200, &out));
    CHECK(out.width == 200 && out.height == 200);
    CHECK(bgra_px(&out, 100, 10)[3] == 0 && bgra_px(&out, 100, 49)[3] == 0);
    CHECK(bgra_px(&out, 100, 50)[3] == 255 && bgra_px(&out, 100, 149)[3] == 255);
    CHECK(bgra_px(&out, 100, 150)[3] == 0);
    CHECK(bgra_px(&out, 150, 100)[1] == 20);
    bgra_image_free(&out);
    /* Shrink 100x50 into 20x40 -> 20x10 centred at y = 15, colour kept. */
    CHECK(bgra_image_fit(&source, 20, 40, &out));
    CHECK(bgra_px(&out, 10, 14)[3] == 0 && bgra_px(&out, 10, 15)[3] == 255);
    CHECK(bgra_px(&out, 10, 24)[3] == 255 && bgra_px(&out, 10, 25)[3] == 0);
    CHECK(bgra_px(&out, 10, 20)[2] == 30);
    bgra_image_free(&out);
    CHECK(!bgra_image_fit(&source, 0, 10, &out));
    bgra_image_free(&source);

    /* Alpha blit: alpha 0 keeps, 255 replaces, 128 blends (truncated). */
    {
        BgrCanvas frame = new_canvas(10, 10, 100);
        CHECK(bgra_image_alloc(&source, 3, 1));
        fill_bgra(&source, 200, 200, 200, 0);
        bgra_px(&source, 1, 0)[3] = 255;
        bgra_px(&source, 2, 0)[3] = 128;
        bgra_alpha_blit(&frame, &source, 2, 2);
        CHECK(px(&frame, 2, 2)[0] == 100);
        CHECK(px(&frame, 3, 2)[0] == 200);
        CHECK(px(&frame, 4, 2)[0] == 150);
        CHECK(px(&frame, 5, 2)[0] == 100);
        /* Clipped at the top-left and bottom-right edges. */
        bgra_alpha_blit(&frame, &source, -1, 0);
        CHECK(px(&frame, 0, 0)[0] == 200 && px(&frame, 1, 0)[0] == 150);
        bgra_alpha_blit(&frame, &source, 8, 9);
        CHECK(px(&frame, 9, 9)[0] == 200);
        bgra_alpha_blit(&frame, &source, 20, 20);   /* fully outside: no-op */
        bgra_image_free(&source);
        free(frame.pixels);
    }

    /* Missing assets -> 200x200 placeholders with opaque white text. */
    CHECK(roll_pitch_overlay_init(&overlay, "no/such/dir", NULL, NULL, NULL, NULL));
    CHECK(overlay.roll_is_fallback && overlay.pitch_is_fallback);
    CHECK(overlay.roll.width == AHRS_FALLBACK_SIZE && overlay.roll.height == AHRS_FALLBACK_SIZE);
    CHECK(overlay.roll_rect.x == 10 && overlay.roll_rect.width == 100 &&
          overlay.roll_rect.height == 120);
    CHECK(overlay.pitch_rect.x == 120 && overlay.pitch_rect.y == 10);
    {
        int opaque = 0;
        for (int y = 0; y < overlay.roll.height; ++y)
            for (int x = 0; x < overlay.roll.width; ++x)
                if (bgra_px(&overlay.roll, x, y)[3] == 255)
                {
                    ++opaque;
                    CHECK(bgra_px(&overlay.roll, x, y)[0] == 255);
                }
        CHECK(opaque > 50);
        CHECK(bgra_px(&overlay.roll, 0, 0)[3] == 0);
    }

    /* Draw: indicators inside their rects, green readouts below them. */
    {
        BgrCanvas frame = new_canvas(320, 200, 0);
        BgrCanvas rotated = new_canvas(320, 200, 0);
        CHECK(roll_pitch_overlay_draw(&overlay, &frame, 0.0, 0.0));
        CHECK(region_has(&frame, 10, 10, 110, 130, -1, 0, 0));
        CHECK(region_has(&frame, 120, 10, 220, 130, -1, 0, 0));
        CHECK(!region_has(&frame, 230, 0, 320, 200, -1, 0, 0));
        CHECK(region_has(&frame, 40, 136, 80, 150, 0, 255, 0));    /* "0.0" roll */
        CHECK(region_has(&frame, 160, 136, 200, 150, 0, 255, 0));  /* "0.0" pitch */
        CHECK(roll_pitch_overlay_draw(&overlay, &rotated, 90.0, -12.5));
        CHECK(memcmp(frame.pixels, rotated.pixels, (size_t)320 * 200 * 3U) != 0);
        CHECK(!roll_pitch_overlay_draw(&overlay, &frame, NAN, 0.0));
        free(frame.pixels);
        free(rotated.pixels);
    }
    roll_pitch_overlay_destroy(&overlay);
    CHECK(overlay.roll.pixels == NULL);

    /* In-memory images and custom rects. */
    {
        AhrsRect roll_rect = {0, 0, 40, 40}, pitch_rect = {50, 0, 40, 40};
        BgrCanvas frame = new_canvas(100, 80, 0);
        CHECK(bgra_image_alloc(&source, 10, 10));
        fill_bgra(&source, 0, 0, 255, 255);
        CHECK(roll_pitch_overlay_init_images(&overlay, &source, NULL, &roll_rect, &pitch_rect));
        CHECK(!overlay.roll_is_fallback && overlay.pitch_is_fallback);
        CHECK(roll_pitch_overlay_draw(&overlay, &frame, 0.0, 0.0));
        CHECK(px(&frame, 20, 20)[2] == 255 && px(&frame, 20, 20)[0] == 0);
        roll_pitch_overlay_destroy(&overlay);
        bgra_image_free(&source);
        free(frame.pixels);
    }

    /* Real assets (tests run from the project root). */
    if (file_exists("assets/roll.png") && file_exists("assets/pitch.png"))
    {
        CHECK(roll_pitch_overlay_init(&overlay, "assets", NULL, NULL, NULL, NULL));
        CHECK(!overlay.roll_is_fallback && !overlay.pitch_is_fallback);
        CHECK(overlay.roll.width > 0 && overlay.pitch.height > 0);
        {
            BgrCanvas frame = new_canvas(320, 200, 0);
            CHECK(roll_pitch_overlay_draw(&overlay, &frame, 15.0, -5.0));
            free(frame.pixels);
        }
        roll_pitch_overlay_destroy(&overlay);
    }
    else
        printf("test_ahrs_object_renderer: assets/roll.png not found, load test skipped\n");

    if (failures == 0)
        printf("test_ahrs_object_renderer: PASS\n");
    return failures == 0 ? 0 : 1;
}
