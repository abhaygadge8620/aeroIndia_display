#ifndef MAIN_DISPLAY_DISPLAY_TOOLS_H
#define MAIN_DISPLAY_DISPLAY_TOOLS_H

/*
 * C11 ports of display helpers from modules/window_manager.py:
 *   - log_perf_sample(): per-stage frame-timing accumulation with an
 *     aggregate "[PERF HUDv18]" line every 2 s (averages, budget/headroom and
 *     FPS percentiles);
 *   - apply_patches(): composites positioned BGR + alpha patches onto a frame
 *     (opaque copy, rounded alpha blend, optional dark variant on bright
 *     backgrounds);
 *   - show_pip_zoom(): magnified 160x160 inset of a caller-supplied region in
 *     the top-left corner.  It only copies pixels; it is not connected to any
 *     tracker.
 * Display only.  Frames are 8-bit BGR (bgr_draw.h).
 */

#include <stdbool.h>
#include <stddef.h>

#include "bgr_draw.h"

/* ---- log_perf_sample ---- */

/* Keys in the order of the Python log line. */
typedef enum
{
    WM_PERF_DECODE,
    WM_PERF_STATE,
    WM_PERF_PREPARE_FRAME,
    WM_PERF_PREP_RESIZE,
    WM_PERF_PREP_CLEAR,
    WM_PERF_PREP_COPY,
    WM_PERF_PREP_ALLOC,
    WM_PERF_OVERLAY,
    WM_PERF_OVERLAY_TRACKER,
    WM_PERF_OVERLAY_PUBLISH,
    WM_PERF_GRATICULE,
    WM_PERF_GRATICULE_TAPES,
    WM_PERF_GRATICULE_CENTER,
    WM_PERF_GRATICULE_SPOTLIGHT,
    WM_PERF_GRATICULE_HORIZON,
    WM_PERF_GRATICULE_TOOLTIP,
    WM_PERF_HUD_PANELS,
    WM_PERF_CONTEXT_MENU,
    WM_PERF_MANUAL_TRACK_DRAW,
    WM_PERF_UI,
    WM_PERF_STATIC_BUILD,
    WM_PERF_STATIC_BLIT,
    WM_PERF_STATIC,
    WM_PERF_STATIC_BRAND,
    WM_PERF_STATIC_LEFT_LABELS,
    WM_PERF_STATIC_BOTTOM_TITLES,
    WM_PERF_STATIC_LINES,
    WM_PERF_DYNAMIC_BUILD,
    WM_PERF_DYNAMIC_BLIT,
    WM_PERF_DYNAMIC,
    WM_PERF_HUD_DYNAMIC_MAIN,
    WM_PERF_HUD_DYNAMIC_FAST,
    WM_PERF_DYN_LEFT_VALUES,
    WM_PERF_DYN_BCU,
    WM_PERF_DYN_ULM,
    WM_PERF_DYN_SKR,
    WM_PERF_DYN_TGT_VEL,
    WM_PERF_DYN_IMU_PRIMARY,
    WM_PERF_DYN_IMU_SECONDARY,
    WM_PERF_DYN_WSDS,
    WM_PERF_DYN_VIDEO,
    WM_PERF_FAST_FPS,
    WM_PERF_FAST_DATETIME,
    WM_PERF_FAST_LINK,
    WM_PERF_ULM_PATCH_W_PX,
    WM_PERF_ULM_PATCH_H_PX,
    WM_PERF_ULM_ALPHA_NZ_KPX,
    WM_PERF_ULM_ALPHA_OPAQUE_KPX,
    WM_PERF_ULM_ALPHA_PARTIAL_KPX,
    WM_PERF_PRESENT,
    WM_PERF_TOTAL,
    WM_PERF_KEY_COUNT
} WmPerfKey;

#define WM_PERF_TARGET_FRAME_MS 20.0
#define WM_PERF_LOG_INTERVAL_SEC 2.0
#define WM_PERF_LINE_CAPACITY 4096U

/* One frame's timings (ms unless the key says px/kpx).  Unset keys are 0;
 * Python's keyword arguments and its stored HUD breakdown ("last static",
 * regions, ULM metrics, prepare_frame stages) all map onto `values`. */
typedef struct
{
    double values[WM_PERF_KEY_COUNT];
    double fps;
} WmPerfSample;

typedef void (*WmPerfSink)(const char *line, void *user_data);

typedef struct
{
    double accum[WM_PERF_KEY_COUNT];
    double fps_accum;
    unsigned long count;
    double *fps_samples;
    size_t fps_count;
    size_t fps_capacity;
    double last_log_time;     /* seconds, monotonic */
    WmPerfSink sink;          /* NULL -> console_debug_print */
    void *sink_user_data;
} WmPerfLog;

#ifdef __cplusplus
extern "C" {
#endif

/* Label used in the log line ("decode", "hud_d_imu1", ...). */
const char *wm_perf_key_label(WmPerfKey key);

/* _percentile(): linear interpolation between closest ranks, percentile
 * clamped to [0, 100]; 0 for an empty set. */
double wm_perf_percentile(const double *values, size_t count, double percentile);

void wm_perf_sample_init(WmPerfSample *sample);

/* now_sec < 0 uses CLOCK_MONOTONIC. */
void wm_perf_log_init(WmPerfLog *log, double now_sec);
void wm_perf_log_set_sink(WmPerfLog *log, WmPerfSink sink, void *user_data);

/* log_perf_sample(): accumulates the sample; once >= 2 s have passed since
 * the last line, formats the averages, sends the line to the sink, copies it
 * to `line` (optional) and resets.  Returns true when a line was emitted. */
bool wm_perf_log_sample(WmPerfLog *log, const WmPerfSample *sample,
                        double now_sec, char *line, size_t line_capacity);

void wm_perf_log_destroy(WmPerfLog *log);

/* ---- apply_patches ---- */

typedef struct
{
    const unsigned char *bgr;        /* width x height x 3, required */
    const unsigned char *bgr_dark;   /* optional "array_dark", same layout */
    size_t bgr_stride;               /* bytes per row of bgr / bgr_dark */
    const unsigned char *alpha;      /* width x height, required */
    size_t alpha_stride;
    int width;
    int height;
    int x;                           /* top-left on the frame, may be < 0 */
    int y;
    bool adaptive_contrast;
} WmPatch;

/* Composites each patch (clipped): alpha 255 copies, 0 keeps, otherwise
 * (src * a + dst * (255 - a) + 127) / 255.  With adaptive_contrast and a
 * bgr_dark array, the dark variant is used when the mean luma
 * ((29 B + 150 G + 77 R) >> 8) of the covered background is >= 148.
 * Invalid or empty patches are skipped. */
void wm_apply_patches(BgrCanvas *frame, const WmPatch *patches, size_t count);

/* ---- show_pip_zoom ---- */

#define WM_PIP_SIZE 160
#define WM_PIP_X 10
#define WM_PIP_Y 10

/* When `enabled`, scales the region (x, y, w, h) of the frame (clipped to the
 * frame) to 160x160 bilinear, places it at (10, 10) with a white 1-px border
 * and an outlined "Zoom" label.  Returns true when the inset was drawn. */
bool wm_show_pip_zoom(BgrCanvas *frame, bool enabled, int x, int y, int w, int h);

#ifdef __cplusplus
}
#endif

#endif
