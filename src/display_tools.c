/* C11 ports of window_manager.py display helpers.  See display_tools.h. */
#include "display_tools.h"

#include "logger.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- log_perf_sample ---- */

typedef struct
{
    const char *label;
    const char *format;   /* applied to the average */
} WmPerfKeyInfo;

static const WmPerfKeyInfo wm_perf_keys[WM_PERF_KEY_COUNT] = {
    {"decode", "%.2fms"}, {"state", "%.2fms"}, {"prep", "%.2fms"},
    {"prep_rsz", "%.2fms"}, {"prep_clr", "%.2fms"}, {"prep_cpy", "%.2fms"},
    {"prep_alloc", "%.2fms"}, {"overlay", "%.2fms"}, {"ovl_trk", "%.2fms"},
    {"ovl_pub", "%.2fms"}, {"graticule", "%.2fms"}, {"grat_tapes", "%.2fms"},
    {"grat_center", "%.2fms"}, {"grat_spot", "%.2fms"}, {"grat_hz", "%.2fms"},
    {"grat_tip", "%.2fms"}, {"hud_panels", "%.2fms"}, {"menu", "%.2fms"},
    {"manual", "%.2fms"}, {"ui", "%.2fms"}, {"hud_static_build", "%.2fms"},
    {"hud_static_blit", "%.2fms"}, {"hud_static", "%.2fms"},
    {"hud_s_brand", "%.2fms"}, {"hud_s_left", "%.2fms"},
    {"hud_s_bottom", "%.2fms"}, {"hud_s_lines", "%.2fms"},
    {"hud_dynamic_build", "%.2fms"}, {"hud_dynamic_blit", "%.2fms"},
    {"hud_dynamic", "%.2fms"}, {"hud_dyn_main", "%.2fms"},
    {"hud_dyn_fast", "%.2fms"}, {"hud_d_left", "%.2fms"},
    {"hud_d_bcu", "%.2fms"}, {"hud_d_ulm", "%.2fms"}, {"hud_d_skr", "%.2fms"},
    {"hud_d_tgt", "%.2fms"}, {"hud_d_imu1", "%.2fms"},
    {"hud_d_imu2", "%.2fms"}, {"hud_d_wsds", "%.2fms"},
    {"hud_d_vid", "%.2fms"}, {"hud_f_fps", "%.2fms"}, {"hud_f_dt", "%.2fms"},
    {"hud_f_link", "%.2fms"}, {"ulm_w", "%.0fpx"}, {"ulm_h", "%.0fpx"},
    {"ulm_nz", "%.1fk"}, {"ulm_opq", "%.1fk"}, {"ulm_part", "%.1fk"},
    {"present", "%.2fms"}, {"total", "%.2fms"},
};

static double wm_monotonic_seconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0.0;
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

const char *wm_perf_key_label(WmPerfKey key)
{
    return (int)key >= 0 && key < WM_PERF_KEY_COUNT ? wm_perf_keys[key].label : "";
}

static int wm_compare_double(const void *left, const void *right)
{
    const double a = *(const double *)left, b = *(const double *)right;
    return (a > b) - (a < b);
}

double wm_perf_percentile(const double *values, size_t count, double percentile)
{
    double *ordered, rank, weight, result;
    size_t lower, upper;
    if (values == NULL || count == 0)
        return 0.0;
    if (count == 1)
        return values[0];
    ordered = (double *)malloc(count * sizeof(*ordered));
    if (ordered == NULL)
        return 0.0;
    memcpy(ordered, values, count * sizeof(*ordered));
    qsort(ordered, count, sizeof(*ordered), wm_compare_double);
    if (!(percentile > 0.0))
        percentile = 0.0;
    if (percentile > 100.0)
        percentile = 100.0;
    rank = (double)(count - 1) * percentile / 100.0;
    lower = (size_t)floor(rank);
    upper = (size_t)ceil(rank);
    weight = rank - (double)lower;
    result = lower == upper ? ordered[lower]
                            : ordered[lower] * (1.0 - weight) + ordered[upper] * weight;
    free(ordered);
    return result;
}

void wm_perf_sample_init(WmPerfSample *sample)
{
    if (sample != NULL)
        memset(sample, 0, sizeof(*sample));
}

static void wm_perf_reset(WmPerfLog *log)
{
    memset(log->accum, 0, sizeof(log->accum));
    log->fps_accum = 0.0;
    log->count = 0;
    log->fps_count = 0;
}

void wm_perf_log_init(WmPerfLog *log, double now_sec)
{
    if (log == NULL)
        return;
    memset(log, 0, sizeof(*log));
    log->last_log_time = now_sec >= 0.0 ? now_sec : wm_monotonic_seconds();
}

void wm_perf_log_set_sink(WmPerfLog *log, WmPerfSink sink, void *user_data)
{
    if (log == NULL)
        return;
    log->sink = sink;
    log->sink_user_data = user_data;
}

static void wm_appendf(char *line, size_t capacity, size_t *length,
                       const char *format, double value)
{
    int written;
    if (*length >= capacity)
        return;
    written = snprintf(line + *length, capacity - *length, format, value);
    if (written > 0)
        *length += (size_t)written < capacity - *length ? (size_t)written
                                                       : capacity - *length - 1U;
}

bool wm_perf_log_sample(WmPerfLog *log, const WmPerfSample *sample,
                        double now_sec, char *line, size_t line_capacity)
{
    char text[WM_PERF_LINE_CAPACITY];
    char format[48];
    size_t length = 0;
    double count, total_avg_ms;
    if (log == NULL || sample == NULL)
        return false;
    if (now_sec < 0.0)
        now_sec = wm_monotonic_seconds();
    for (int key = 0; key < WM_PERF_KEY_COUNT; ++key)
        log->accum[key] += sample->values[key];
    log->fps_accum += sample->fps;
    ++log->count;
    if (log->fps_count == log->fps_capacity)
    {
        size_t capacity = log->fps_capacity ? log->fps_capacity * 2U : 256U;
        double *grown = (double *)realloc(log->fps_samples, capacity * sizeof(*grown));
        if (grown != NULL)
        {
            log->fps_samples = grown;
            log->fps_capacity = capacity;
        }
    }
    if (log->fps_count < log->fps_capacity)
        log->fps_samples[log->fps_count++] = sample->fps;

    if (now_sec - log->last_log_time < WM_PERF_LOG_INTERVAL_SEC)
        return false;

    count = log->count > 0 ? (double)log->count : 1.0;
    total_avg_ms = log->accum[WM_PERF_TOTAL] / count;
    (void)snprintf(text, sizeof(text), "[PERF HUDv18]");
    length = strlen(text);
    for (int key = 0; key < WM_PERF_KEY_COUNT; ++key)
    {
        (void)snprintf(format, sizeof(format), " %s=%s",
                       wm_perf_keys[key].label, wm_perf_keys[key].format);
        wm_appendf(text, sizeof(text), &length, format, log->accum[key] / count);
    }
    wm_appendf(text, sizeof(text), &length, " budget50=%.2fms", WM_PERF_TARGET_FRAME_MS);
    wm_appendf(text, sizeof(text), &length, " headroom50=%.2fms",
               WM_PERF_TARGET_FRAME_MS - total_avg_ms);
    wm_appendf(text, sizeof(text), &length, " fps=%.2f", log->fps_accum / count);
    wm_appendf(text, sizeof(text), &length, " fps_p0.1=%.2f",
               wm_perf_percentile(log->fps_samples, log->fps_count, 0.1));
    wm_appendf(text, sizeof(text), &length, " fps_p01=%.2f",
               wm_perf_percentile(log->fps_samples, log->fps_count, 1.0));
    wm_appendf(text, sizeof(text), &length, " fps_p50=%.2f",
               wm_perf_percentile(log->fps_samples, log->fps_count, 50.0));
    wm_appendf(text, sizeof(text), &length, " fps_p90=%.2f",
               wm_perf_percentile(log->fps_samples, log->fps_count, 90.0));

    if (log->sink != NULL)
        log->sink(text, log->sink_user_data);
    else
        console_debug_print("%s\n", text);
    if (line != NULL && line_capacity > 0)
        (void)snprintf(line, line_capacity, "%s", text);
    log->last_log_time = now_sec;
    wm_perf_reset(log);
    return true;
}

void wm_perf_log_destroy(WmPerfLog *log)
{
    if (log == NULL)
        return;
    free(log->fps_samples);
    memset(log, 0, sizeof(*log));
}

/* ---- apply_patches ---- */

static void wm_apply_patch(BgrCanvas *frame, const WmPatch *patch)
{
    const unsigned char *source;
    int dst_x1, dst_y1, dst_x2, dst_y2, src_x1, src_y1;
    if (patch->bgr == NULL || patch->alpha == NULL || patch->width <= 0 ||
        patch->height <= 0 || patch->bgr_stride < (size_t)patch->width * 3U ||
        patch->alpha_stride < (size_t)patch->width)
        return;
    src_x1 = patch->x < 0 ? -patch->x : 0;
    src_y1 = patch->y < 0 ? -patch->y : 0;
    dst_x1 = patch->x > 0 ? patch->x : 0;
    dst_y1 = patch->y > 0 ? patch->y : 0;
    dst_x2 = patch->x + patch->width < frame->width ? patch->x + patch->width : frame->width;
    dst_y2 = patch->y + patch->height < frame->height ? patch->y + patch->height : frame->height;
    if (dst_x2 <= dst_x1 || dst_y2 <= dst_y1)
        return;

    source = patch->bgr;
    if (patch->adaptive_contrast && patch->bgr_dark != NULL)
    {
        double luma_sum = 0.0;
        size_t luma_count = 0;
        for (int y = dst_y1; y < dst_y2; ++y)
        {
            const unsigned char *alpha = patch->alpha +
                (size_t)(src_y1 + y - dst_y1) * patch->alpha_stride + src_x1;
            const unsigned char *bg = frame->pixels + (size_t)y * frame->stride;
            for (int x = dst_x1; x < dst_x2; ++x)
                if (alpha[x - dst_x1] > 0)
                {
                    const unsigned char *p = bg + (size_t)x * 3U;
                    luma_sum += (double)((29U * p[0] + 150U * p[1] + 77U * p[2]) >> 8);
                    ++luma_count;
                }
        }
        if (luma_count == 0)
            return;
        if (luma_sum / (double)luma_count >= 148.0)
            source = patch->bgr_dark;
    }

    for (int y = dst_y1; y < dst_y2; ++y)
    {
        const int sy = src_y1 + y - dst_y1;
        const unsigned char *alpha = patch->alpha + (size_t)sy * patch->alpha_stride;
        const unsigned char *src_row = source + (size_t)sy * patch->bgr_stride;
        unsigned char *dst_row = frame->pixels + (size_t)y * frame->stride;
        for (int x = dst_x1; x < dst_x2; ++x)
        {
            const int sx = src_x1 + x - dst_x1;
            const unsigned int a = alpha[sx];
            const unsigned char *s = src_row + (size_t)sx * 3U;
            unsigned char *d = dst_row + (size_t)x * 3U;
            if (a == 0U)
                continue;
            for (int channel = 0; channel < 3; ++channel)
                d[channel] = a == 255U ? s[channel]
                    : (unsigned char)((s[channel] * a + d[channel] * (255U - a) + 127U) / 255U);
        }
    }
}

void wm_apply_patches(BgrCanvas *frame, const WmPatch *patches, size_t count)
{
    if (!bgr_canvas_valid(frame) || patches == NULL)
        return;
    for (size_t i = 0; i < count; ++i)
        wm_apply_patch(frame, &patches[i]);
}

/* ---- show_pip_zoom ---- */

bool wm_show_pip_zoom(BgrCanvas *frame, bool enabled, int x, int y, int w, int h)
{
    static const unsigned char white[3] = {255U, 255U, 255U};
    static const unsigned char black[3] = {0U, 0U, 0U};
    unsigned char *roi;
    int x1, y1, x2, y2, rw, rh;
    if (!enabled || !bgr_canvas_valid(frame) || w <= 0 || h <= 0)
        return false;
    x1 = x > 0 ? x : 0;
    y1 = y > 0 ? y : 0;
    x2 = x + w < frame->width ? x + w : frame->width;
    y2 = y + h < frame->height ? y + h : frame->height;
    if (x2 <= x1 || y2 <= y1)
        return false;
    rw = x2 - x1;
    rh = y2 - y1;
    /* Copy first: the inset may overlap the region it magnifies. */
    roi = (unsigned char *)malloc((size_t)rw * (size_t)rh * 3U);
    if (roi == NULL)
        return false;
    for (int row = 0; row < rh; ++row)
        memcpy(roi + (size_t)row * rw * 3U,
               frame->pixels + (size_t)(y1 + row) * frame->stride + (size_t)x1 * 3U,
               (size_t)rw * 3U);

    /* cv2.resize INTER_LINEAR to 160x160. */
    for (int dy = 0; dy < WM_PIP_SIZE && WM_PIP_Y + dy < frame->height; ++dy)
    {
        double fy = (dy + 0.5) * rh / WM_PIP_SIZE - 0.5;
        int sy0 = (int)floor(fy);
        fy -= sy0;
        if (sy0 < 0) { sy0 = 0; fy = 0.0; }
        if (sy0 >= rh - 1) { sy0 = rh - 1; fy = 0.0; }
        const int sy1 = sy0 + 1 < rh ? sy0 + 1 : sy0;
        for (int dx = 0; dx < WM_PIP_SIZE && WM_PIP_X + dx < frame->width; ++dx)
        {
            double fx = (dx + 0.5) * rw / WM_PIP_SIZE - 0.5;
            int sx0 = (int)floor(fx);
            fx -= sx0;
            if (sx0 < 0) { sx0 = 0; fx = 0.0; }
            if (sx0 >= rw - 1) { sx0 = rw - 1; fx = 0.0; }
            const int sx1 = sx0 + 1 < rw ? sx0 + 1 : sx0;
            const unsigned char *p00 = roi + ((size_t)sy0 * rw + sx0) * 3U;
            const unsigned char *p01 = roi + ((size_t)sy0 * rw + sx1) * 3U;
            const unsigned char *p10 = roi + ((size_t)sy1 * rw + sx0) * 3U;
            const unsigned char *p11 = roi + ((size_t)sy1 * rw + sx1) * 3U;
            unsigned char *out = frame->pixels + (size_t)(WM_PIP_Y + dy) * frame->stride +
                                 (size_t)(WM_PIP_X + dx) * 3U;
            for (int channel = 0; channel < 3; ++channel)
            {
                const double top = p00[channel] * (1.0 - fx) + p01[channel] * fx;
                const double bottom = p10[channel] * (1.0 - fx) + p11[channel] * fx;
                out[channel] = (unsigned char)lrint(top * (1.0 - fy) + bottom * fy);
            }
        }
    }
    free(roi);

    /* cv2.rectangle((10, 10), (170, 170)), 1 px, inclusive corners. */
    bgr_line(frame, WM_PIP_X, WM_PIP_Y, WM_PIP_X + WM_PIP_SIZE, WM_PIP_Y, 1, white);
    bgr_line(frame, WM_PIP_X, WM_PIP_Y + WM_PIP_SIZE, WM_PIP_X + WM_PIP_SIZE,
             WM_PIP_Y + WM_PIP_SIZE, 1, white);
    bgr_line(frame, WM_PIP_X, WM_PIP_Y, WM_PIP_X, WM_PIP_Y + WM_PIP_SIZE, 1, white);
    bgr_line(frame, WM_PIP_X + WM_PIP_SIZE, WM_PIP_Y, WM_PIP_X + WM_PIP_SIZE,
             WM_PIP_Y + WM_PIP_SIZE, 1, white);
    /* putText "Zoom" baseline (15, 150), scale 0.5, outlined. */
    bgr_text_outlined(frame, "Zoom", 15, 150 - 2 * BGR_GLYPH_H, 2, white, black);
    return true;
}
