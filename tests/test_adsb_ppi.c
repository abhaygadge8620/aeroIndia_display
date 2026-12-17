/* ADS-B PPI API (port of adsb_tracker.py configure_ppi / set_overlay_callback
 * / render_ppi_overlay): configuration normalisation, scene layout, rendering
 * colours and opacity, course-up rotation, overrides and the callback. */
#include "adsb_tracker.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

#define W 400
#define H 400

static int callback_calls;
static void on_overlay(BgrCanvas *overlay, void *user_data)
{
    (void)user_data;
    ++callback_calls;
    bgr_set_pixel(overlay, 0, 0, (const unsigned char[3]){1, 2, 3});
}

static BgrCanvas new_canvas(void)
{
    BgrCanvas canvas = {calloc((size_t)W * H * 3U, 1U), W, H, (size_t)W * 3U};
    return canvas;
}

static const unsigned char *px(const BgrCanvas *c, int x, int y)
{
    return c->pixels + (size_t)y * c->stride + (size_t)x * 3U;
}

int main(void)
{
    AdsbTrackerModule tracker;
    AdsbPpiConfig config;
    AdsbPpiScene scene;
    AdsbPpiOptions options;

    /* Defaults and normalisation (Python configure_ppi). */
    config = AdsbPpiConfig_default();
    CHECK(config.enabled && config.north_up && !config.has_center && !config.has_radius_km);
    CHECK(config.opacity == 0.75 && config.ring_count == 3 && config.show_labels);
    CHECK(AdsbTrackerModule_init(&tracker, "127.0.0.1", 0, 15.0, 100.0));
    config.opacity = 2.0;
    config.ring_count = -4;
    config.pixels_per_km = -1.0;
    config.diameter_px = -10;
    config.has_radius_km = true;
    config.radius_km = 0.01;
    AdsbTrackerModule_configure_ppi(&tracker, &config);
    CHECK(AdsbTrackerModule_get_ppi_config(&tracker, &config));
    CHECK(config.opacity == 1.0 && config.ring_count == 0 && config.pixels_per_km == 0.0);
    CHECK(config.diameter_px == 0 && config.radius_km == 0.1);

    /* Own position and one aircraft ~11 km north at 20000 ft, squawk 7000. */
    config = AdsbPpiConfig_default();
    config.has_radius_km = true;
    config.radius_km = 50.0;
    AdsbTrackerModule_configure_ppi(&tracker, &config);
    AdsbTrackerModule_set_own_gps(&tracker, true, 19.0, true, 84.0, true, 0.0, true, 90.0);
    CHECK(AdsbTrackerModule_ingest_line(&tracker,
        "MSG,3,1,1,ABC123,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,20000,,,"
        "19.1,84.0,,,0,0,0,0", false, 0.0));
    CHECK(AdsbTrackerModule_ingest_line(&tracker,
        "MSG,6,1,1,ABC123,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,,,,,,,"
        "7000,0,0,0,0", false, 0.0));

    /* Scene: default centre, radius = 60 % of the short side / 2. */
    CHECK(AdsbTrackerModule_build_ppi_scene(&tracker, W, H, NULL, "TEST", &scene));
    CHECK(scene.enabled && scene.north_up);
    CHECK(scene.center_x == 200 && scene.center_y == 200 && scene.radius_px == 120);
    CHECK(fabs(scene.px_per_km - 120.0 / 50.0) < 1e-9);
    CHECK(scene.ring_count == 3 && scene.ring_radius_px[0] == 30 &&
          scene.ring_radius_px[1] == 60 && scene.ring_radius_px[2] == 90);
    CHECK(scene.aircraft_count == 1 && scene.blip_count == 1);
    CHECK(strstr(scene.info, "ADSB NORTH-UP R=50.0km TGT=1") == scene.info);
    CHECK(strstr(scene.info, "  TEST") != NULL);
    int blip_x = scene.blips[0].x, blip_y = scene.blips[0].y;
    CHECK(strcmp(scene.blips[0].squawk, "7000") == 0);
    CHECK(strcmp(scene.blips[0].hex, "ABC123") == 0);
    CHECK(abs(blip_x - 200) <= 1 && blip_y < 200 - 20 && blip_y > 200 - 40);  /* north */
    CHECK(scene.blips[0].color_bgr[0] == 128 && scene.blips[0].color_bgr[1] == 0 &&
          scene.blips[0].color_bgr[2] == 128);                               /* 20000 ft */
    AdsbPpiScene_destroy(&scene);

    /* Render on black: opacity 0.75 blends each colour by 0.75. */
    BgrCanvas frame = new_canvas();
    CHECK(AdsbTrackerModule_render_ppi_overlay(&tracker, &frame, NULL, NULL));
    CHECK(px(&frame, 210, 200)[0] == 45);                       /* cross line 60 */
    CHECK(px(&frame, 200 + 120, 200)[0] == 60 || px(&frame, 200 + 120, 200)[0] == 45);
    {
        const unsigned char *blip = px(&frame, blip_x, blip_y);  /* dot 128,0,128 */
        CHECK(blip[0] == 96 && blip[1] == 0 && blip[2] == 96);
    }
    CHECK(px(&frame, 5, 5)[0] == 0);                            /* untouched */
    free(frame.pixels);

    /* Course-up: own course 90 deg puts a north aircraft on the left. */
    memset(&options, 0, sizeof(options));
    options.has_north_up = true;
    options.north_up = false;
    CHECK(AdsbTrackerModule_build_ppi_scene(&tracker, W, H, &options, NULL, &scene));
    CHECK(scene.blip_count == 1 && scene.blips[0].x < 200 - 20 &&
          abs(scene.blips[0].y - 200) <= 1);
    CHECK(strstr(scene.info, "COURSE-UP") != NULL);
    AdsbPpiScene_destroy(&scene);

    /* Overrides: diameter, centre, radius; pixels-per-km configuration. */
    memset(&options, 0, sizeof(options));
    options.has_diameter_px = true;
    options.diameter_px = 100;
    options.has_center = true;
    options.center_x = 80;
    options.center_y = 90;
    CHECK(AdsbTrackerModule_build_ppi_scene(&tracker, W, H, &options, NULL, &scene));
    CHECK(scene.radius_px == 50 && scene.center_x == 80 && scene.center_y == 90);
    AdsbPpiScene_destroy(&scene);
    memset(&options, 0, sizeof(options));
    options.has_radius_km = true;
    options.radius_km = 5.0;          /* aircraft at ~11 km is outside */
    CHECK(AdsbTrackerModule_build_ppi_scene(&tracker, W, H, &options, NULL, &scene));
    CHECK(scene.blip_count == 0 && scene.aircraft_count == 1);
    AdsbPpiScene_destroy(&scene);
    config.pixels_per_km = 2.0;
    AdsbTrackerModule_configure_ppi(&tracker, &config);
    CHECK(AdsbTrackerModule_build_ppi_scene(&tracker, W, H, NULL, NULL, &scene));
    CHECK(scene.px_per_km == 2.0 && scene.radius_px == 100);
    AdsbPpiScene_destroy(&scene);

    /* Callback runs on the finished overlay; disabled PPI leaves the frame. */
    callback_calls = 0;
    AdsbTrackerModule_set_overlay_callback(&tracker, on_overlay, NULL);
    frame = new_canvas();
    CHECK(AdsbTrackerModule_render_ppi_overlay(&tracker, &frame, NULL, NULL));
    CHECK(callback_calls == 1 && px(&frame, 0, 0)[0] == 1 && px(&frame, 0, 0)[2] == 3);
    config.enabled = false;
    AdsbTrackerModule_configure_ppi(&tracker, &config);
    memset(frame.pixels, 7, (size_t)W * H * 3U);
    CHECK(AdsbTrackerModule_render_ppi_overlay(&tracker, &frame, NULL, NULL));
    CHECK(callback_calls == 1 && px(&frame, 200, 200)[0] == 7);
    AdsbTrackerModule_set_overlay_callback(&tracker, NULL, NULL);
    free(frame.pixels);

    /* Invalid arguments. */
    BgrCanvas empty = {NULL, 0, 0, 0};
    CHECK(!AdsbTrackerModule_render_ppi_overlay(&tracker, &empty, NULL, NULL));
    CHECK(!AdsbTrackerModule_build_ppi_scene(&tracker, 0, 10, NULL, NULL, &scene));

    AdsbTrackerModule_destroy(&tracker);
    if (failures == 0)
        printf("test_adsb_ppi: PASS\n");
    return failures == 0 ? 0 : 1;
}
