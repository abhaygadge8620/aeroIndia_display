/* C11 port of modules/ahrs_onject_renderer.py.  See ahrs_object_renderer.h. */
#include "ahrs_object_renderer.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AHRS_PI 3.14159265358979323846

bool bgra_image_alloc(BgraImage *image, int width, int height)
{
    if (image == NULL)
        return false;
    memset(image, 0, sizeof(*image));
    if (width <= 0 || height <= 0 || (size_t)width > SIZE_MAX / 4U ||
        (size_t)height > SIZE_MAX / ((size_t)width * 4U))
        return false;
    image->pixels = (unsigned char *)calloc((size_t)width * (size_t)height, 4U);
    if (image->pixels == NULL)
        return false;
    image->width = width;
    image->height = height;
    image->stride = (size_t)width * 4U;
    return true;
}

void bgra_image_free(BgraImage *image)
{
    if (image == NULL)
        return;
    free(image->pixels);
    memset(image, 0, sizeof(*image));
}

static bool bgra_valid(const BgraImage *image)
{
    return image != NULL && image->pixels != NULL && image->width > 0 &&
           image->height > 0 && image->stride >= (size_t)image->width * 4U;
}

static const unsigned char *bgra_at(const BgraImage *image, int x, int y)
{
    return image->pixels + (size_t)y * image->stride + (size_t)x * 4U;
}

static unsigned char ahrs_saturate(double value)
{
    double rounded = nearbyint(value);
    if (rounded < 0.0)
        return 0U;
    if (rounded > 255.0)
        return 255U;
    return (unsigned char)rounded;
}

static bool bgra_copy(const BgraImage *source, BgraImage *copy)
{
    if (!bgra_valid(source) || !bgra_image_alloc(copy, source->width, source->height))
        return false;
    for (int y = 0; y < source->height; ++y)
        memcpy(copy->pixels + (size_t)y * copy->stride, bgra_at(source, 0, y),
               (size_t)source->width * 4U);
    return true;
}

/* cv2.getRotationMatrix2D((w//2, h//2), angle, 1) + bounds expansion, then
 * warpAffine(INTER_LINEAR, BORDER_CONSTANT 0) evaluated per output pixel. */
bool bgra_image_rotate_keep_bounds(const BgraImage *source, double angle_deg,
                                   BgraImage *rotated)
{
    if (rotated != NULL)
        memset(rotated, 0, sizeof(*rotated));
    if (!bgra_valid(source) || rotated == NULL || !isfinite(angle_deg))
        return false;
    const int w = source->width, h = source->height;
    const double cx = (double)(w / 2), cy = (double)(h / 2);
    const double radians = angle_deg * AHRS_PI / 180.0;
    const double a = cos(radians), b = sin(radians);
    const int new_w = (int)((double)h * fabs(b) + (double)w * fabs(a));
    const int new_h = (int)((double)h * fabs(a) + (double)w * fabs(b));
    double t0 = (1.0 - a) * cx - b * cy;
    double t1 = b * cx + (1.0 - a) * cy;
    t0 += new_w / 2.0 - cx;
    t1 += new_h / 2.0 - cy;
    if (!bgra_image_alloc(rotated, new_w > 0 ? new_w : 1, new_h > 0 ? new_h : 1))
        return false;
    for (int dy = 0; dy < rotated->height; ++dy)
        for (int dx = 0; dx < rotated->width; ++dx)
        {
            /* Inverse of [[a, b], [-b, a]] is [[a, -b], [b, a]]. */
            const double ux = dx - t0, uy = dy - t1;
            const double sx = a * ux - b * uy, sy = b * ux + a * uy;
            const int x0 = (int)floor(sx), y0 = (int)floor(sy);
            const double fx = sx - x0, fy = sy - y0;
            unsigned char *out = rotated->pixels + (size_t)dy * rotated->stride +
                                 (size_t)dx * 4U;
            if (x0 < -1 || y0 < -1 || x0 >= w || y0 >= h)
                continue;
            for (int channel = 0; channel < 4; ++channel)
            {
                double sum = 0.0;
                for (int j = 0; j < 2; ++j)
                    for (int i = 0; i < 2; ++i)
                    {
                        const int x = x0 + i, y = y0 + j;
                        const double weight = (i ? fx : 1.0 - fx) * (j ? fy : 1.0 - fy);
                        if (x >= 0 && y >= 0 && x < w && y < h)
                            sum += weight * bgra_at(source, x, y)[channel];
                    }
                out[channel] = ahrs_saturate(sum);
            }
        }
    return true;
}

/* cv2.resize INTER_LINEAR (half-pixel centres, edge clamp). */
static void bgra_resize_linear(const BgraImage *source, BgraImage *destination)
{
    const double rx = (double)source->width / destination->width;
    const double ry = (double)source->height / destination->height;
    for (int dy = 0; dy < destination->height; ++dy)
    {
        double fy = (dy + 0.5) * ry - 0.5;
        int y0 = (int)floor(fy);
        fy -= y0;
        if (y0 < 0) { y0 = 0; fy = 0.0; }
        if (y0 >= source->height - 1) { y0 = source->height - 1; fy = 0.0; }
        const int y1 = y0 + 1 < source->height ? y0 + 1 : y0;
        for (int dx = 0; dx < destination->width; ++dx)
        {
            double fx = (dx + 0.5) * rx - 0.5;
            int x0 = (int)floor(fx);
            fx -= x0;
            if (x0 < 0) { x0 = 0; fx = 0.0; }
            if (x0 >= source->width - 1) { x0 = source->width - 1; fx = 0.0; }
            const int x1 = x0 + 1 < source->width ? x0 + 1 : x0;
            unsigned char *out = destination->pixels + (size_t)dy * destination->stride +
                                 (size_t)dx * 4U;
            for (int channel = 0; channel < 4; ++channel)
            {
                const double top = bgra_at(source, x0, y0)[channel] * (1.0 - fx) +
                                   bgra_at(source, x1, y0)[channel] * fx;
                const double bottom = bgra_at(source, x0, y1)[channel] * (1.0 - fx) +
                                      bgra_at(source, x1, y1)[channel] * fx;
                out[channel] = ahrs_saturate(top * (1.0 - fy) + bottom * fy);
            }
        }
    }
}

/* cv2.resize INTER_AREA for shrinking: exact box average with fractional
 * coverage of the source pixels each destination pixel spans. */
static void bgra_resize_area(const BgraImage *source, BgraImage *destination)
{
    const double rx = (double)source->width / destination->width;
    const double ry = (double)source->height / destination->height;
    for (int dy = 0; dy < destination->height; ++dy)
    {
        const double sy0 = dy * ry, sy1 = (dy + 1) * ry;
        for (int dx = 0; dx < destination->width; ++dx)
        {
            const double sx0 = dx * rx, sx1 = (dx + 1) * rx;
            double sum[4] = {0.0, 0.0, 0.0, 0.0}, area = 0.0;
            for (int y = (int)floor(sy0); y < (int)ceil(sy1) && y < source->height; ++y)
            {
                const double wy = fmin(sy1, y + 1.0) - fmax(sy0, (double)y);
                if (wy <= 0.0)
                    continue;
                for (int x = (int)floor(sx0); x < (int)ceil(sx1) && x < source->width; ++x)
                {
                    const double wx = fmin(sx1, x + 1.0) - fmax(sx0, (double)x);
                    if (wx <= 0.0)
                        continue;
                    const unsigned char *pixel = bgra_at(source, x, y);
                    for (int channel = 0; channel < 4; ++channel)
                        sum[channel] += wx * wy * pixel[channel];
                    area += wx * wy;
                }
            }
            unsigned char *out = destination->pixels + (size_t)dy * destination->stride +
                                 (size_t)dx * 4U;
            for (int channel = 0; channel < 4; ++channel)
                out[channel] = area > 0.0 ? ahrs_saturate(sum[channel] / area) : 0U;
        }
    }
}

bool bgra_image_fit(const BgraImage *source, int width, int height,
                    BgraImage *fitted)
{
    BgraImage resized;
    if (fitted != NULL)
        memset(fitted, 0, sizeof(*fitted));
    if (fitted == NULL || width <= 0 || height <= 0)
        return false;
    if (!bgra_image_alloc(fitted, width, height))
        return false;
    if (!bgra_valid(source))
        return true;   /* Python: zero canvas for an empty image */
    const double scale = fmin((double)width / source->width,
                              (double)height / source->height);
    int new_w = (int)(source->width * scale), new_h = (int)(source->height * scale);
    if (new_w < 1) new_w = 1;
    if (new_h < 1) new_h = 1;
    if (new_w > width) new_w = width;
    if (new_h > height) new_h = height;
    if (!bgra_image_alloc(&resized, new_w, new_h))
    {
        bgra_image_free(fitted);
        return false;
    }
    if (scale < 1.0)
        bgra_resize_area(source, &resized);
    else
        bgra_resize_linear(source, &resized);
    const int x0 = (width - new_w) / 2, y0 = (height - new_h) / 2;
    for (int y = 0; y < new_h; ++y)
        memcpy(fitted->pixels + (size_t)(y0 + y) * fitted->stride + (size_t)x0 * 4U,
               bgra_at(&resized, 0, y), (size_t)new_w * 4U);
    bgra_image_free(&resized);
    return true;
}

void bgra_alpha_blit(BgrCanvas *frame, const BgraImage *source, int x, int y)
{
    if (!bgr_canvas_valid(frame) || !bgra_valid(source))
        return;
    if (x >= frame->width || y >= frame->height ||
        x + source->width <= 0 || y + source->height <= 0)
        return;
    const int x0 = x > 0 ? x : 0, y0 = y > 0 ? y : 0;
    const int x1 = x + source->width < frame->width ? x + source->width : frame->width;
    const int y1 = y + source->height < frame->height ? y + source->height : frame->height;
    for (int row = y0; row < y1; ++row)
        for (int col = x0; col < x1; ++col)
        {
            const unsigned char *src = bgra_at(source, col - x, row - y);
            unsigned char *dst = frame->pixels + (size_t)row * frame->stride +
                                 (size_t)col * 3U;
            const float alpha = (float)src[3] / 255.0f;
            for (int channel = 0; channel < 3; ++channel)
                dst[channel] = (unsigned char)(alpha * (float)src[channel] +
                                               (1.0f - alpha) * (float)dst[channel]);
        }
}

AhrsRect ahrs_default_roll_rect(void)
{
    AhrsRect rect = {10, 10, 100, 120};
    return rect;
}

AhrsRect ahrs_default_pitch_rect(void)
{
    AhrsRect rect = {120, 10, 100, 120};
    return rect;
}

/* Python fallback: 200x200 transparent image, white text at baseline
 * (x, 110), alpha 255 on the text. */
static bool ahrs_fallback_image(BgraImage *image, const char *text, int text_x)
{
    static const unsigned char white[3] = {255U, 255U, 255U};
    BgrCanvas canvas;
    if (!bgra_image_alloc(image, AHRS_FALLBACK_SIZE, AHRS_FALLBACK_SIZE))
        return false;
    canvas.width = AHRS_FALLBACK_SIZE;
    canvas.height = AHRS_FALLBACK_SIZE;
    canvas.stride = (size_t)AHRS_FALLBACK_SIZE * 3U;
    canvas.pixels = (unsigned char *)calloc((size_t)AHRS_FALLBACK_SIZE * AHRS_FALLBACK_SIZE, 3U);
    if (canvas.pixels == NULL)
    {
        bgra_image_free(image);
        return false;
    }
    bgr_text(&canvas, text, text_x, 110 - 3 * BGR_GLYPH_H, 3, white);
    for (int y = 0; y < AHRS_FALLBACK_SIZE; ++y)
        for (int x = 0; x < AHRS_FALLBACK_SIZE; ++x)
        {
            const unsigned char *src = canvas.pixels + (size_t)y * canvas.stride + (size_t)x * 3U;
            unsigned char *dst = image->pixels + (size_t)y * image->stride + (size_t)x * 4U;
            if (src[0] | src[1] | src[2])
            {
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                dst[3] = 255U;
            }
        }
    free(canvas.pixels);
    return true;
}

bool roll_pitch_overlay_init_images(RollPitchOverlay *overlay,
                                    const BgraImage *roll,
                                    const BgraImage *pitch,
                                    const AhrsRect *roll_rect,
                                    const AhrsRect *pitch_rect)
{
    if (overlay == NULL)
        return false;
    memset(overlay, 0, sizeof(*overlay));
    overlay->roll_rect = roll_rect != NULL ? *roll_rect : ahrs_default_roll_rect();
    overlay->pitch_rect = pitch_rect != NULL ? *pitch_rect : ahrs_default_pitch_rect();
    if (bgra_valid(roll))
    {
        if (!bgra_copy(roll, &overlay->roll))
            goto failed;
    }
    else
    {
        overlay->roll_is_fallback = true;
        if (!ahrs_fallback_image(&overlay->roll, "ROLL", 40))
            goto failed;
    }
    if (bgra_valid(pitch))
    {
        if (!bgra_copy(pitch, &overlay->pitch))
            goto failed;
    }
    else
    {
        overlay->pitch_is_fallback = true;
        if (!ahrs_fallback_image(&overlay->pitch, "PITCH", 35))
            goto failed;
    }
    return true;
failed:
    roll_pitch_overlay_destroy(overlay);
    return false;
}

bool roll_pitch_overlay_init(RollPitchOverlay *overlay, const char *assets_dir,
                             const char *roll_file, const char *pitch_file,
                             const AhrsRect *roll_rect,
                             const AhrsRect *pitch_rect)
{
    char path[1024];
    BgraImage roll, pitch;
    bool ok;
    const char *dir = assets_dir != NULL ? assets_dir : AHRS_DEFAULT_ASSETS_DIR;
    memset(&roll, 0, sizeof(roll));
    memset(&pitch, 0, sizeof(pitch));
    (void)snprintf(path, sizeof(path), "%s/%s", dir, roll_file != NULL ? roll_file : "roll.png");
    (void)bgra_image_load(path, &roll);
    (void)snprintf(path, sizeof(path), "%s/%s", dir, pitch_file != NULL ? pitch_file : "pitch.png");
    (void)bgra_image_load(path, &pitch);
    ok = roll_pitch_overlay_init_images(overlay, &roll, &pitch, roll_rect, pitch_rect);
    bgra_image_free(&roll);
    bgra_image_free(&pitch);
    return ok;
}

static bool ahrs_draw_indicator(BgrCanvas *frame, const BgraImage *image,
                                const AhrsRect *rect, double angle_deg,
                                int text_dx)
{
    static const unsigned char green[3] = {0U, 255U, 0U};
    BgraImage rotated, fitted;
    char text[32];
    if (!bgra_image_rotate_keep_bounds(image, -angle_deg, &rotated))
        return false;
    if (!bgra_image_fit(&rotated, rect->width, rect->height, &fitted))
    {
        bgra_image_free(&rotated);
        return false;
    }
    bgra_alpha_blit(frame, &fitted, rect->x, rect->y);
    bgra_image_free(&rotated);
    bgra_image_free(&fitted);
    (void)snprintf(text, sizeof(text), "%.1f", angle_deg);
    /* Python: putText baseline at (x + dx, y + h + 20), scale 0.6. */
    bgr_text(frame, text, rect->x + text_dx,
             rect->y + rect->height + 20 - 2 * BGR_GLYPH_H, 2, green);
    return true;
}

bool roll_pitch_overlay_draw(const RollPitchOverlay *overlay, BgrCanvas *frame,
                             double roll_deg, double pitch_deg)
{
    if (overlay == NULL || !bgr_canvas_valid(frame) ||
        !isfinite(roll_deg) || !isfinite(pitch_deg))
        return false;
    return ahrs_draw_indicator(frame, &overlay->roll, &overlay->roll_rect, roll_deg, 30) &&
           ahrs_draw_indicator(frame, &overlay->pitch, &overlay->pitch_rect, pitch_deg, 40);
}

void roll_pitch_overlay_destroy(RollPitchOverlay *overlay)
{
    if (overlay == NULL)
        return;
    bgra_image_free(&overlay->roll);
    bgra_image_free(&overlay->pitch);
    memset(overlay, 0, sizeof(*overlay));
}
