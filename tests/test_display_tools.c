/* window_manager.py display helpers: log_perf_sample aggregation and
 * percentiles, apply_patches compositing, show_pip_zoom inset. */
#include "display_tools.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

static char captured[WM_PERF_LINE_CAPACITY];
static int sink_calls;
static void capture_sink(const char *line, void *user_data)
{
    (void)user_data;
    ++sink_calls;
    (void)snprintf(captured, sizeof(captured), "%s", line);
}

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

int main(void)
{
    /* Percentile (Python _percentile). */
    {
        const double values[] = {50.0, 30.0, 40.0};
        CHECK(wm_perf_percentile(NULL, 0, 50.0) == 0.0);
        CHECK(wm_perf_percentile(values, 1, 90.0) == 50.0);
        CHECK(wm_perf_percentile(values, 3, 50.0) == 40.0);
        CHECK(wm_perf_percentile(values, 3, 90.0) > 47.99 && wm_perf_percentile(values, 3, 90.0) < 48.01);
        CHECK(wm_perf_percentile(values, 3, -5.0) == 30.0);
        CHECK(wm_perf_percentile(values, 3, 500.0) == 50.0);
    }

    /* log_perf_sample: one line per 2 s with averages and FPS percentiles. */
    {
        WmPerfLog log;
        WmPerfSample sample;
        char line[WM_PERF_LINE_CAPACITY] = "";
        CHECK(strcmp(wm_perf_key_label(WM_PERF_DYN_IMU_PRIMARY), "hud_d_imu1") == 0);
        CHECK(strcmp(wm_perf_key_label(WM_PERF_KEY_COUNT), "") == 0);
        wm_perf_log_init(&log, 0.0);
        wm_perf_log_set_sink(&log, capture_sink, NULL);
        wm_perf_sample_init(&sample);
        sample.values[WM_PERF_DECODE] = 2.0;
        sample.values[WM_PERF_TOTAL] = 10.0;
        sample.fps = 50.0;
        CHECK(!wm_perf_log_sample(&log, &sample, 0.5, line, sizeof(line)));
        sample.values[WM_PERF_DECODE] = 4.0;
        sample.values[WM_PERF_TOTAL] = 14.0;
        sample.fps = 40.0;
        CHECK(!wm_perf_log_sample(&log, &sample, 1.0, line, sizeof(line)));
        sample.values[WM_PERF_DECODE] = 6.0;
        sample.values[WM_PERF_TOTAL] = 18.0;
        sample.values[WM_PERF_ULM_PATCH_W_PX] = 3.0 * 120.0;
        sample.values[WM_PERF_ULM_ALPHA_NZ_KPX] = 3.0 * 1.25;
        sample.fps = 30.0;
        CHECK(wm_perf_log_sample(&log, &sample, 2.0, line, sizeof(line)));
        CHECK(sink_calls == 1 && strcmp(captured, line) == 0);
        CHECK(strncmp(line, "[PERF HUDv18] decode=4.00ms state=0.00ms prep=0.00ms", 52) == 0);
        CHECK(strstr(line, " total=14.00ms budget50=20.00ms headroom50=6.00ms fps=40.00 ") != NULL);
        CHECK(strstr(line, " ulm_w=120px ulm_h=0px ulm_nz=1.2k ") != NULL ||
              strstr(line, " ulm_w=120px ulm_h=0px ulm_nz=1.3k ") != NULL);
        CHECK(strstr(line, "fps_p0.1=30.02 fps_p01=30.20 fps_p50=40.00 fps_p90=48.00") != NULL);
        CHECK(strstr(line, " hud_d_imu1=0.00ms hud_d_imu2=0.00ms ") != NULL);
        /* Reset: the next window starts empty. */
        wm_perf_sample_init(&sample);
        sample.values[WM_PERF_DECODE] = 1.0;
        sample.fps = 25.0;
        CHECK(!wm_perf_log_sample(&log, &sample, 3.9, NULL, 0));
        CHECK(wm_perf_log_sample(&log, &sample, 4.0, line, sizeof(line)));
        CHECK(strstr(line, "decode=1.00ms") != NULL && strstr(line, "fps_p90=25.00") != NULL);
        CHECK(sink_calls == 2);
        wm_perf_log_destroy(&log);
    }

    /* apply_patches: alpha 0 keeps, 255 copies, partial rounds; clipping. */
    {
        unsigned char bgr[4 * 3], dark[4 * 3];
        unsigned char alpha[4] = {0, 255, 128, 1};
        WmPatch patch;
        BgrCanvas frame = new_canvas(4, 2, 100);
        memset(bgr, 200, sizeof(bgr));
        memset(dark, 10, sizeof(dark));
        memset(&patch, 0, sizeof(patch));
        patch.bgr = bgr;
        patch.bgr_stride = 12;
        patch.alpha = alpha;
        patch.alpha_stride = 4;
        patch.width = 4;
        patch.height = 1;
        wm_apply_patches(&frame, &patch, 1);
        CHECK(px(&frame, 0, 0)[0] == 100 && px(&frame, 1, 0)[1] == 200);
        CHECK(px(&frame, 2, 0)[2] == 150 && px(&frame, 3, 0)[0] == 100);
        CHECK(px(&frame, 1, 1)[0] == 100);                        /* row 1 untouched */
        memset(frame.pixels, 100, 4 * 2 * 3);
        patch.x = -1;
        patch.y = 1;
        wm_apply_patches(&frame, &patch, 1);                      /* src col 1 -> dst 0 */
        CHECK(px(&frame, 0, 1)[0] == 200 && px(&frame, 1, 1)[0] == 150);
        CHECK(px(&frame, 0, 0)[0] == 100);
        patch.x = 4;                                              /* fully outside */
        wm_apply_patches(&frame, &patch, 1);
        CHECK(px(&frame, 3, 1)[0] == 100);

        /* Adaptive contrast: bright background -> dark variant. */
        patch.x = 0;
        patch.y = 0;
        patch.bgr_dark = dark;
        patch.adaptive_contrast = true;
        memset(frame.pixels, 200, 4 * 2 * 3);
        wm_apply_patches(&frame, &patch, 1);
        CHECK(px(&frame, 1, 0)[0] == 10);
        memset(frame.pixels, 50, 4 * 2 * 3);
        wm_apply_patches(&frame, &patch, 1);
        CHECK(px(&frame, 1, 0)[0] == 200);

        /* Invalid patches are skipped. */
        patch.alpha = NULL;
        memset(frame.pixels, 7, 4 * 2 * 3);
        wm_apply_patches(&frame, &patch, 1);
        wm_apply_patches(&frame, NULL, 3);
        CHECK(px(&frame, 1, 0)[0] == 7);
        free(frame.pixels);
    }

    /* show_pip_zoom: magnified region at (10, 10), white border. */
    {
        static const unsigned char red[3] = {0, 0, 255};
        BgrCanvas frame = new_canvas(200, 200, 0);
        bgr_fill_rect(&frame, 50, 50, 10, 10, red);
        CHECK(!wm_show_pip_zoom(&frame, false, 50, 50, 10, 10));
        CHECK(px(&frame, 90, 90)[2] == 0);
        CHECK(wm_show_pip_zoom(&frame, true, 50, 50, 10, 10));
        CHECK(px(&frame, 90, 90)[2] == 255 && px(&frame, 90, 90)[0] == 0);
        CHECK(px(&frame, 160, 100)[2] == 255);
        CHECK(px(&frame, 10, 10)[0] == 255 && px(&frame, 170, 170)[0] == 255);
        CHECK(px(&frame, 100, 170)[1] == 255 && px(&frame, 171, 100)[0] == 0);
        CHECK(!wm_show_pip_zoom(&frame, true, 500, 500, 10, 10));
        CHECK(!wm_show_pip_zoom(&frame, true, 0, 0, 0, 10));
        free(frame.pixels);

        frame = new_canvas(100, 60, 0);                           /* smaller than the inset */
        CHECK(wm_show_pip_zoom(&frame, true, -5, -5, 30, 30));
        free(frame.pixels);
    }

    if (failures == 0)
        printf("test_display_tools: PASS\n");
    return failures == 0 ? 0 : 1;
}
