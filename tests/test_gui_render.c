/* HUD scene rendering with live inputs (no display needed): video frame
 * placement/aspect, link indicators, missing/stale data, independent detail
 * views and per-frame render cost. */
#include "hud.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

#define W 1536
#define H 960

static void pixel(cairo_surface_t *surface, int x, int y, int *r, int *g, int *b)
{
    cairo_surface_flush(surface);
    const unsigned char *p = cairo_image_surface_get_data(surface) +
        (size_t)y * (size_t)cairo_image_surface_get_stride(surface) + (size_t)x * 4U;
    *b = p[0];
    *g = p[1];
    *r = p[2];
}

static double now_sec(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static cairo_surface_t *solid_frame(int width, int height, int r, int g, int b)
{
    cairo_surface_t *frame = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(frame);
    cairo_set_source_rgb(cr, r / 255.0, g / 255.0, b / 255.0);
    cairo_paint(cr);
    cairo_destroy(cr);
    return frame;
}

static void render(const HudScene *scene, cairo_surface_t *target)
{
    cairo_t *cr = cairo_create(target);
    hud_draw_scene(scene, cr, W, H);
    CHECK(cairo_status(cr) == CAIRO_STATUS_SUCCESS);
    cairo_destroy(cr);
}

int main(void)
{
    AppConfig config = app_config_init();
    cairo_surface_t *target = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
    cairo_surface_t *video = solid_frame(1920, 1080, 200, 40, 10);
    GdkPixbuf *background = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 64, 64);
    MainDiagnostics diag;
    int r, g, b;
    gdk_pixbuf_fill(background, 0x808080ff);

    /* Reference scene (no live inputs) still renders its splash. */
    HudScene scene = {&config, background, background, HUD_GRID_CROSSHAIR, false,
                      NULL, NULL, NULL, HUD_DIAG_VIEW_OFF, false, false, NULL, NULL, NULL, NULL};
    render(&scene, target);
    pixel(target, 400, 300, &r, &g, &b);
    CHECK(r > 150 && abs(r - g) < 10 && abs(g - b) < 10);   /* light splash, not video */

    /* Live frame fills the artboard width; 16:9 letterboxed in 16:10. */
    scene.video = video;
    scene.banner = "";
    render(&scene, target);
    pixel(target, 400, 300, &r, &g, &b);
    CHECK(r == 200 && g == 40 && b == 10);
    pixel(target, 400, 20, &r, &g, &b);  /* top letterbox band is black */
    CHECK(r < 10 && g < 10 && b < 10);
    pixel(target, 400, 60, &r, &g, &b);  /* inside the 864 px tall image */
    CHECK(r == 200);

    /* Indicators: LCS green when drive OK, CAM red when video is not live. */
    memset(&diag, 0, sizeof(diag));
    diag.drive.state = MAIN_LINK_OK;
    diag.drive.age_sec = 0.1;
    diag.video.state = VM_SESSION_RETRY_WAIT;
    diag.camera.state = MAIN_LINK_STALE;
    diag.camera.age_sec = 7.5;
    diag.imu.state = MAIN_LINK_NO_DATA;
    diag.imu.age_sec = -1;
    diag.radar.state = MAIN_LINK_ERROR;
    snprintf(diag.radar.detail, sizeof(diag.radar.detail), "connect: refused");
    diag.adsb.state = MAIN_LINK_DISABLED;
    scene.diagnostics = &diag;
    scene.show_status_band = true;
    scene.video = NULL;
    scene.banner = "RTSP:DAY unavailable - retry in 3.0s";
    render(&scene, target);
    pixel(target, 29 + 80 + 71 - 15, 93, &r, &g, &b);   /* LCS dot */
    CHECK(g > 150 && r < 120);
    pixel(target, 29 + 160 + 71 - 15, 93, &r, &g, &b);  /* CAM dot */
    CHECK(r > 200 && g < 120);
    pixel(target, 29 + 71 - 15, 93, &r, &g, &b);        /* WCS: not monitored, grey */
    CHECK(abs(r - g) < 20 && abs(g - b) < 20);
    pixel(target, 692 + 14, 876, &r, &g, &b);           /* CAM TLM stale: amber */
    CHECK(r > 200 && g > 140 && b < 90);

    /* Each detail view renders on its own (dark panel over the left side). */
    diag.radar_total = diag.radar_listed = 1;
    snprintf(diag.radar_tracks[0].id, sizeof(diag.radar_tracks[0].id), "R1");
    diag.radar_tracks[0].stale = true;
    diag.adsb_total = 0;
    for (int view = HUD_DIAG_VIEW_SENSORS; view < HUD_DIAG_VIEW_COUNT; ++view)
    {
        scene.diagnostics_view = (HudDiagnosticsView)view;
        render(&scene, target);
        pixel(target, 600, 700, &r, &g, &b);   /* panel darkens the light splash */
        CHECK(r < 90 && g < 90 && b < 90);
        CHECK(strcmp(hud_diagnostics_view_name((HudDiagnosticsView)view), "Off") != 0);
    }
    CHECK(strcmp(hud_diagnostics_view_name(HUD_DIAG_VIEW_OFF), "Off") == 0);

    /* Render cost of a full live frame with diagnostics (UI-thread budget). */
    scene.video = video;
    scene.diagnostics_view = HUD_DIAG_VIEW_SENSORS;
    scene.banner = "";
    double started = now_sec();
    for (int i = 0; i < 30; ++i)
        render(&scene, target);
    double per_frame = (now_sec() - started) / 30.0;
    printf("render: %.1f ms per 1536x960 frame (1920x1080 video + diagnostics)\n",
           per_frame * 1000.0);
    CHECK(per_frame < 0.1);

    g_object_unref(background);
    cairo_surface_destroy(video);
    cairo_surface_destroy(target);
    if (failures == 0)
        printf("test_gui_render: PASS\n");
    return failures == 0 ? 0 : 1;
}
