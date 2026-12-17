/*
 * Standalone test for src/config_loader.c.
 *
 * Build (run from the project root so config/config.ini resolves):
 *   gcc -std=c11 -Wall -Wextra -pthread -Iinclude -D_DEFAULT_SOURCE \
 *       -D_POSIX_C_SOURCE=200809L tests/test_config_loader.c \
 *       src/config_loader.c -lm -o /tmp/test_config_loader
 */
#include "config_loader.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, \
                    #condition);                                            \
            ++failures;                                                     \
        }                                                                   \
    } while (0)

#define NEAR(a, b) (fabs((a) - (b)) < 1e-9)

static char g_dir[256];
static loadconfig g_loaded; /* large: keep off the stack */

static const char *temp_ini(const char *name, const char *text)
{
    static char path[512];
    FILE *file;
    snprintf(path, sizeof(path), "%s/%s", g_dir, name);
    file = fopen(path, "w");
    if (file != NULL)
    {
        fputs(text, file);
        fclose(file);
    }
    return path;
}

static const loadconfig *load_text(const char *name, const char *text)
{
    g_loaded = load_app_config(temp_ini(name, text));
    return &g_loaded;
}

/* --------------------------------------------------------------- */

static void test_shipped_config(const char *path)
{
    char error[256];
    const loadconfig *r;
    g_loaded = load_app_config(path);
    r = &g_loaded;
    if (!r->success)
        fprintf(stderr, "shipped config error: %s\n", r->error);
    CHECK(r->success);
    CHECK(app_config_validate(&r->config, error, sizeof(error)));
    if (error[0] != '\0')
        fprintf(stderr, "shipped config validate: %s\n", error);
    CHECK(app_config_current() != NULL);
    CHECK(strcmp(r->config.app.version, "0.1.18") == 0);
    CHECK(r->config.app.console_debug);
    CHECK(strcmp(r->config.gui.display_mode, "hud") == 0);
    CHECK(strcmp(r->config.window.default_graticule_mode, "Both") == 0);
    CHECK(r->config.window.graticule_mode_count == 6);
    CHECK(!r->config.astropy.iers_auto_max_age_has_value);
    CHECK(r->config.video.source_count == 4);
    /* Site-specific values (source paths, iface) are edited for local
     * testing (e.g. WSL), so only their presence is checked here;
     * app_config_validate() above already checked their format. */
    CHECK(r->config.video.source_paths[0][0] != '\0');
    CHECK(strcmp(r->config.video.default_source, "internal") == 0);
    CHECK(strcmp(r->config.video.v4l2_fourcc, "") == 0);
    CHECK(r->config.imu_telemetry.port == 50020);
    CHECK(r->config.ulm.first_left && r->config.ulm.second_right);
    CHECK(NEAR(r->config.nav_override.heading_deg, 154.0));
    CHECK(strcmp(r->config.cce_status_receive.iface, "169.254.214.172") == 0 ||
          strcmp(r->config.cce_status_receive.iface, "0.0.0.0") == 0 ||
          r->config.cce_status_receive.iface[0] == '\0');
    CHECK(NEAR(r->config.tracker_telemetry_publish.period_sec, 0.1));
    CHECK(r->config.imu_hud.primary.row_count == 3);
    CHECK(r->config.imu_hud.secondary.row_count == 2);
    CHECK(strcmp(r->config.imu_hud.secondary.rows[1].value_format, "knots") == 0);
    CHECK(NEAR(r->config.camera_geometry.day_offset_mm[0], -104.2));
    CHECK(NEAR(r->config.spot_light.m3_offset_mm[0], 671.3));
    CHECK(r->config.manual_track.default_box_width_px == 150);
}

/* Every section present but empty: every value is the Python default. */
static void check_all_defaults(const AppConfig *c)
{
    AppConfig d = app_config_init();
    size_t i;

    CHECK(!c->app.console_debug);
    CHECK(strcmp(c->app.version, d.app.version) == 0);
    CHECK(strcmp(c->gui.display_mode, "hud") == 0 && !c->gui.fullscreen);

    /* window */
    CHECK(c->window.frame_width == 1920 && c->window.frame_height == 1080);
    CHECK(NEAR(c->window.fov_horizontal, 83.1) && NEAR(c->window.fov_vertical, 53.0));
    CHECK(strcmp(c->window.branding_text, "CROSSHAIR") == 0);
    CHECK(strcmp(c->window.branding_Slogan, "AIR DEFENCE SYSTEM") == 0);
    CHECK(c->window.highgui_mouse_bindings && c->window.show_tracker_telemetry &&
          c->window.show_imu_gps && !c->window.artificial_horizon_enabled &&
          !c->window.star_field_enabled && !c->window.adsb_overlay_enabled &&
          c->window.adsb_cue_overlay_enabled && c->window.radar_cue_overlay_enabled &&
          c->window.hud_adaptive_text_contrast && !c->window.hud_text_outline_enabled);
    CHECK(c->window.graticule_mode_count == 6);
    CHECK(strcmp(c->window.graticule_modes[4], "CircleCrosshair") == 0);
    CHECK(strcmp(c->window.default_graticule_mode, "Blank") == 0);
    CHECK(NEAR(c->window.status_blink_hz, 2.0) && NEAR(c->window.ui_poll_interval_sec, 0.1));

    /* tracker */
    CHECK(strcmp(c->tracker.udp_ip, "0.0.0.0") == 0 && c->tracker.udp_port == 5005);
    CHECK(!c->tracker.invert_pan_axis && c->tracker.invert_tilt_axis);
    CHECK(NEAR(c->tracker.alpha, 0.3) && NEAR(c->tracker.udp_timeout, 0.5));
    CHECK(c->tracker.udp_bufsize == 1024 && NEAR(c->tracker.adsb_guard_deg, 2.0));
    CHECK(c->tracker.lost_frame_threshold == 100);

    /* video */
    CHECK(NEAR(c->video.retry_interval_sec, 5.0) && NEAR(c->video.open_timeout_sec, 10.0));
    CHECK(NEAR(c->video.frame_timeout_sec, 2.0) && NEAR(c->video.frozen_frame_timeout_sec, 3.0));
    CHECK(NEAR(c->video.internal_enumeration_wait_sec, 5.0));
    CHECK(c->video.default_source[0] == '\0' && c->video.default_source_index == 0);
    CHECK(c->video.internal_source_index == -1 && c->video.internal_source_name[0] == '\0');
    CHECK(c->video.v4l2_width == 0 && c->video.v4l2_height == 0 && c->video.v4l2_fourcc[0] == '\0');
    CHECK(c->video.source_count == 4);
    CHECK(strcmp(c->video.source_labels[1], "RTSP:LOW_LIGHT") == 0);
    CHECK(strcmp(c->video.source_paths[3], "rtsp://192.168.1.103:554/thermal") == 0);

    /* missile */
    CHECK(c->missile.initial_state_count == 4 && c->missile.initial_states[3] == 5);
    CHECK(c->missile.led_total == 30 && NEAR(c->missile.led_update_interval, 1.0) &&
          c->missile.led_enabled);

    /* telemetry endpoints */
    CHECK(strcmp(c->camera_telemetry.group_ip, "239.255.2.4") == 0 &&
          c->camera_telemetry.port == 50104 && c->camera_telemetry.iface[0] == '\0');
    CHECK(strcmp(c->drive_telemetry.group_ip, "239.255.0.1") == 0 &&
          c->drive_telemetry.port == 50100);
    CHECK(strcmp(c->imu_telemetry.group_ip, "239.255.0.2") == 0 &&
          c->imu_telemetry.port == 50000);
    CHECK(c->external_track.enabled && c->external_track.port == 50105 &&
          c->external_track.ttl == 1 &&
          strcmp(c->external_track.group_ip, "239.255.2.5") == 0);
    CHECK(strcmp(c->panel_io.group_ip, "239.255.2.3") == 0 &&
          c->panel_io.port == 50103 && c->panel_io.staleness_ms == 1500);
    CHECK(c->tracker_telemetry_publish.enabled && c->tracker_telemetry_publish.port == 50106 &&
          c->tracker_telemetry_publish.ttl == 1 && c->tracker_telemetry_publish.loopback &&
          NEAR(c->tracker_telemetry_publish.period_sec, 0.1) &&
          strcmp(c->tracker_telemetry_publish.group_ip, "239.255.2.6") == 0);
    CHECK(c->wcs_status_receive.enabled && c->wcs_status_receive.port == 50107 &&
          c->wcs_status_receive.staleness_ms == 2000 &&
          strcmp(c->wcs_status_receive.group_ip, "239.255.2.7") == 0);
    CHECK(c->cce_status_receive.enabled && c->cce_status_receive.port == 50108 &&
          c->cce_status_receive.staleness_ms == 2000 &&
          c->cce_status_receive.bcu_request_flash_period_ms == 500 &&
          strcmp(c->cce_status_receive.group_ip, "239.255.0.8") == 0);

    /* geometry */
    for (i = 0; i < 2; ++i)
        CHECK(NEAR(c->camera_geometry.day_offset_mm[i], 0.0) &&
              NEAR(c->camera_geometry.low_light_offset_mm[i], 0.0) &&
              NEAR(c->camera_geometry.thermal_offset_mm[i], 0.0));
    CHECK(NEAR(c->spot_light.beamwidth_deg, 1.0) && NEAR(c->spot_light.min_range_m, 100.0) &&
          NEAR(c->spot_light.max_range_m, 10000.0));
    CHECK(NEAR(c->spot_light.m1_offset_mm[0], 220.0) && NEAR(c->spot_light.m2_offset_mm[0], -220.0) &&
          NEAR(c->spot_light.m3_offset_mm[1], -70.0) && NEAR(c->spot_light.m4_offset_mm[1], -70.0));

    /* imu hud */
    CHECK(strcmp(c->imu_hud.primary.title, "MOTION") == 0 && c->imu_hud.primary.row_count == 3);
    CHECK(strcmp(c->imu_hud.primary.rows[2].label, "YAW") == 0 &&
          strcmp(c->imu_hud.primary.rows[2].value_format, "unsigned_deg") == 0);
    CHECK(strcmp(c->imu_hud.secondary.title, "NAV") == 0 && c->imu_hud.secondary.row_count == 2);
    CHECK(strcmp(c->imu_hud.secondary.rows[0].value_path, "gps_para.cog_deg") == 0);

    /* nav override */
    CHECK(!c->nav_override.heading_override_enabled && !c->nav_override.gps_override_enabled &&
          NEAR(c->nav_override.heading_deg, 0.0) && NEAR(c->nav_override.lat, 0.0));

    /* adsb */
    CHECK(!c->adsb.enabled && strcmp(c->adsb.udp_host, "0.0.0.0") == 0 && c->adsb.udp_port == 30003);
    CHECK(NEAR(c->adsb.max_track_age_sec, 15.0) && NEAR(c->adsb.max_radius_km, 20.0));
    CHECK(NEAR(c->adsb.display_smoothing_sec, 0.35) && NEAR(c->adsb.display_prediction_hold_sec, 10.0) &&
          NEAR(c->adsb.display_drop_after_sec, 10.0));
    CHECK(strcmp(c->adsb.geometry_mode, "ecef") == 0 && c->adsb.altitude_shim_enabled);
    CHECK(NEAR(c->adsb.qnh_hpa, 1013.25) && NEAR(c->adsb.clamp_ft_min, -2000.0) &&
          NEAR(c->adsb.clamp_ft_max, 60000.0));
    CHECK(c->adsb.ppi_north_up && c->adsb.ppi_center_x == -1 && c->adsb.ppi_center_y == -1);
    CHECK(NEAR(c->adsb.ppi_radius_km, 20.0) && NEAR(c->adsb.ppi_pixels_per_km, 0.0) &&
          c->adsb.ppi_diameter_px == 0 && NEAR(c->adsb.ppi_opacity, 0.75) &&
          c->adsb.ppi_ring_count == 3 && c->adsb.ppi_show_labels);
    CHECK(c->adsb.cue_enabled && NEAR(c->adsb.cue_guard_margin_deg, 2.0) &&
          c->adsb.cue_box_width_px == 140 && c->adsb.cue_box_height_px == 140);

    /* radar */
    CHECK(!c->radar.enabled && strcmp(c->radar.host, "127.0.0.1") == 0 && c->radar.port == 8080);
    CHECK(strcmp(c->radar.path, "/tracks") == 0 && NEAR(c->radar.poll_interval_sec, 0.5) &&
          NEAR(c->radar.request_timeout_sec, 1.0) && NEAR(c->radar.max_track_age_sec, 5.0) &&
          NEAR(c->radar.max_radius_km, 100.0));
    CHECK(strcmp(c->radar.altitude_reference, "agl") == 0 &&
          NEAR(c->radar.display_prediction_hold_sec, 3.0) && NEAR(c->radar.display_drop_after_sec, 3.0));

    /* tracker output (tracker_measurement.py defaults) */
    CHECK(strcmp(c->tracker_output.jitter_reduction_mode, "none") == 0);
    CHECK(c->tracker_output.publish_period_ms == 50 && c->tracker_output.lost_publish_period_ms == 250 &&
          c->tracker_output.stale_after_ms == 300);
    CHECK(NEAR(c->tracker_output.pixel_hold_band_px, 8.0) &&
          NEAR(c->tracker_output.measurement_lowpass_alpha, 0.35) &&
          c->tracker_output.reject_impossible_angular_jump && c->tracker_output.publish_when_lost &&
          NEAR(c->tracker_output.one_euro_beta, 0.0));

    /* misc */
    CHECK(c->manual_track.default_box_width_px == 20 && c->manual_track.default_box_height_px == 20);
    CHECK(!c->ulm.first_left && !c->ulm.first_right && !c->ulm.second_left && !c->ulm.second_right);
    CHECK(c->astropy.iers_auto_max_age_has_value && NEAR(c->astropy.iers_auto_max_age_days, 30.0));
}

static void test_defaults(void)
{
    static const char *sections[] = {
        "app", "gui", "window", "tracker", "video", "missile",
        "camera_telemetry", "camera_geometry", "spot_light",
        "drive_telemetry", "imu_telemetry", "imu_hud", "nav_override",
        "external_track", "adsb", "radar", "panel_io",
        "tracker_telemetry_publish", "tracker_output", "manual_track",
        "wcs_status_receive", "cce_status_receive", "ULM", "astropy"
    };
    char text[2048] = "; only headers\n";
    size_t i;
    const loadconfig *r;
    char error[256];

    r = load_text("empty.ini", "");
    CHECK(r->success);
    check_all_defaults(&r->config);
    CHECK(app_config_validate(&r->config, error, sizeof(error)));

    for (i = 0; i < sizeof(sections) / sizeof(sections[0]); ++i)
    {
        strcat(text, "[");
        strcat(text, sections[i]);
        strcat(text, "]\n");
    }
    r = load_text("headers.ini", text);
    CHECK(r->success);
    check_all_defaults(&r->config);

    /* One section at a time with a single unrelated key. */
    for (i = 0; i < sizeof(sections) / sizeof(sections[0]); ++i)
    {
        char one[256];
        snprintf(one, sizeof(one), "[%s]\nunrelated_key = 1\n", sections[i]);
        r = load_text("one.ini", one);
        CHECK(r->success);
        check_all_defaults(&r->config);
    }

    g_loaded = load_app_config("/nonexistent/dir/config.ini");
    CHECK(!g_loaded.success);
    CHECK(strstr(g_loaded.error, "Cannot open") != NULL);
}

static void test_fallback_rules(void)
{
    const loadconfig *r;

    /* Labels missing: default labels with configured paths (same count). */
    r = load_text("v1.ini", "[video]\nsource_paths = a,b,c,d\ndefault_source_index = 3\n");
    CHECK(r->success && r->config.video.source_count == 4);
    CHECK(strcmp(r->config.video.source_labels[0], "SDI") == 0);
    CHECK(strcmp(r->config.video.source_paths[0], "a") == 0);
    CHECK(r->config.video.default_source_index == 3);

    /* Length mismatch: both revert to defaults; index out of range -> 0. */
    r = load_text("v2.ini", "[video]\nsource_labels = A,B\nsource_paths = a\n"
                            "default_source_index = 5\n");
    CHECK(r->success && r->config.video.source_count == 4);
    CHECK(strcmp(r->config.video.source_paths[0], "/dev/video0") == 0);
    CHECK(r->config.video.default_source_index == 0);

    /* Empty lists: defaults. */
    r = load_text("v3.ini", "[video]\nsource_labels = ,\nsource_paths =\n"
                            "[window]\ngraticule_modes = , ,\n"
                            "[missile]\ninitial_states = ,\n");
    CHECK(r->success && r->config.video.source_count == 4);
    CHECK(r->config.window.graticule_mode_count == 6);
    CHECK(r->config.missile.initial_state_count == 4);

    /* Two configured sources. */
    r = load_text("v4.ini", "[video]\nsource_labels = X , Y\nsource_paths = /dev/x , rtsp://y\n");
    CHECK(r->success && r->config.video.source_count == 2);
    CHECK(strcmp(r->config.video.source_labels[1], "Y") == 0);
    CHECK(r->config.video.source_paths[2][0] == '\0');

    /* Tuples: wrong arity keeps defaults; bad number is an error. */
    r = load_text("t1.ini", "[spot_light]\nm1_offset_mm = 1,2,3\nm2_offset_mm = 5\n"
                            "min_range_m = 900\nmax_range_m = 50\n"
                            "[camera_geometry]\nday_offset_mm = 1.5 , -2\n");
    CHECK(r->success);
    CHECK(NEAR(r->config.spot_light.m1_offset_mm[0], 220.0));
    CHECK(NEAR(r->config.spot_light.m2_offset_mm[0], -220.0));
    CHECK(NEAR(r->config.spot_light.min_range_m, 50.0) &&
          NEAR(r->config.spot_light.max_range_m, 900.0)); /* swapped */
    CHECK(NEAR(r->config.camera_geometry.day_offset_mm[1], -2.0));
    r = load_text("t2.ini", "[spot_light]\nm1_offset_mm = 1,x\n");
    CHECK(!r->success && strstr(r->error, "m1_offset_mm") != NULL);

    /* IMU HUD rows. */
    r = load_text("h1.ini", "[imu_hud]\nprimary_title =   \nsecondary_title = AUX\n"
                            "primary_rows = |p.a|, B|| ,C|p.c|float1|extra, nopipe\n"
                            "secondary_rows = nopipe\n");
    CHECK(r->success);
    CHECK(strcmp(r->config.imu_hud.primary.title, "MOTION") == 0);
    CHECK(strcmp(r->config.imu_hud.secondary.title, "AUX") == 0);
    CHECK(r->config.imu_hud.primary.row_count == 3);
    CHECK(strcmp(r->config.imu_hud.primary.rows[0].label, "VALUE") == 0);
    CHECK(strcmp(r->config.imu_hud.primary.rows[0].value_format, "text") == 0);
    CHECK(strcmp(r->config.imu_hud.primary.rows[1].label, "B") == 0 &&
          r->config.imu_hud.primary.rows[1].value_path[0] == '\0');
    CHECK(strcmp(r->config.imu_hud.primary.rows[2].value_format, "float1") == 0);
    CHECK(r->config.imu_hud.secondary.row_count == 2); /* fallback */

    /* Clamps and normalisation. */
    r = load_text("c1.ini", "[manual_track]\ndefault_box_width_px = 1\ndefault_box_height_px = -9\n"
                            "[cce_status_receive]\nbcu_request_flash_period_ms = 0\n"
                            "[nav_override]\nheading_deg = -90\nlat = 100\nlon = -500\n"
                            "[radar]\nhost =\naltitude_reference = MSL\npath = \n"
                            "[adsb]\ngeometry_mode =\n");
    CHECK(r->success);
    CHECK(r->config.manual_track.default_box_width_px == 4 &&
          r->config.manual_track.default_box_height_px == 4);
    CHECK(r->config.cce_status_receive.bcu_request_flash_period_ms == 1);
    CHECK(NEAR(r->config.nav_override.heading_deg, 270.0));
    CHECK(NEAR(r->config.nav_override.lat, 90.0) && NEAR(r->config.nav_override.lon, -180.0));
    CHECK(strcmp(r->config.radar.host, "127.0.0.1") == 0);
    CHECK(strcmp(r->config.radar.altitude_reference, "msl") == 0);
    CHECK(r->config.radar.path[0] == '\0');
    CHECK(strcmp(r->config.adsb.geometry_mode, "ecef") == 0);

    /* Astropy optional float. */
    r = load_text("a1.ini", "[astropy]\niers_auto_max_age_days = abc\n");
    CHECK(r->success && r->config.astropy.iers_auto_max_age_has_value &&
          NEAR(r->config.astropy.iers_auto_max_age_days, 30.0));
    r = load_text("a2.ini", "[astropy]\niers_auto_max_age_days = NONE\n");
    CHECK(r->success && !r->config.astropy.iers_auto_max_age_has_value);
    r = load_text("a3.ini", "[astropy]\niers_auto_max_age_days = 7.5\n");
    CHECK(r->success && NEAR(r->config.astropy.iers_auto_max_age_days, 7.5));

    /* ConfigParser syntax: ':' delimiter, case-insensitive keys, inline
     * comments, [DEFAULT], continuation lines. */
    r = load_text("s1.ini", "[DEFAULT]\nstaleness_ms = 777\n"
                            "[panel_io]\nPORT : 6000 ; comment\n"
                            "iface = 10.0.0.1#not-a-comment\n"
                            "[wcs_status_receive]\n"
                            "[video]\nsource_labels = A,\n    B\nsource_paths = a,\n\tb\n");
    CHECK(r->success);
    CHECK(r->config.panel_io.port == 6000);
    CHECK(strcmp(r->config.panel_io.iface, "10.0.0.1#not-a-comment") == 0);
    CHECK(r->config.panel_io.staleness_ms == 777);
    CHECK(r->config.wcs_status_receive.staleness_ms == 777);
    CHECK(r->config.cce_status_receive.staleness_ms == 2000); /* no section */
    CHECK(r->config.video.source_count == 2);
    CHECK(strcmp(r->config.video.source_labels[1], "B") == 0);
}

static void test_load_errors(void)
{
    const loadconfig *r;
    r = load_text("e1.ini", "[panel_io]\nport = abc\n");
    CHECK(!r->success && strstr(r->error, "[panel_io] port") != NULL);
    r = load_text("e2.ini", "[app]\nconsole_debug = maybe\n");
    CHECK(!r->success && strstr(r->error, "console_debug") != NULL);
    r = load_text("e3.ini", "[app]\nversion = 1\nVERSION = 2\n");
    CHECK(!r->success && strstr(r->error, "Duplicate configuration option") != NULL);
    r = load_text("e4.ini", "[app]\n[app]\n");
    CHECK(!r->success && strstr(r->error, "Duplicate configuration section") != NULL);
    r = load_text("e5.ini", "version = 1\n");
    CHECK(!r->success);
    r = load_text("e6.ini", "[app]\njust a line\n");
    CHECK(!r->success && strstr(r->error, "line 2") != NULL);
    r = load_text("e7.ini", "[app\n");
    CHECK(!r->success);
    r = load_text("e8.ini", "[panel_io]\nport = 99999999999999\n");
    CHECK(!r->success);
    r = load_text("e9.ini", "[missile]\ninitial_states = 1,x\n");
    CHECK(!r->success);
    {
        char text[500];
        char name[400];
        memset(name, 'n', sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
        snprintf(text, sizeof(text), "[panel_io]\niface = %s\n", name);
        r = load_text("e10.ini", text);
        CHECK(!r->success && strstr(r->error, "iface") != NULL);
    }
}

static void test_video_capacity(void)
{
    char text[4096];
    char labels[1500] = "";
    char paths[2000] = "";
    int i;
    const loadconfig *r;
    char error[256];

    for (i = 0; i < 16; ++i)
    {
        char part[64];
        snprintf(part, sizeof(part), "%sCAM%d", i ? "," : "", i);
        strcat(labels, part);
        snprintf(part, sizeof(part), "%srtsp://10.0.0.%d:554/s", i ? "," : "", i);
        strcat(paths, part);
    }
    snprintf(text, sizeof(text), "[video]\nsource_labels = %s\nsource_paths = %s\n"
             "default_source_index = 15\n", labels, paths);
    r = load_text("v16.ini", text);
    CHECK(r->success);
    CHECK(r->config.video.source_count == 16);
    CHECK(strcmp(r->config.video.source_labels[15], "CAM15") == 0);
    CHECK(strcmp(r->config.video.source_paths[15], "rtsp://10.0.0.15:554/s") == 0);
    CHECK(r->config.video.default_source_index == 15);
    CHECK(app_config_validate(&r->config, error, sizeof(error)));

    strcat(labels, ",CAM16");
    strcat(paths, ",rtsp://10.0.0.16:554/s");
    snprintf(text, sizeof(text), "[video]\nsource_labels = %s\nsource_paths = %s\n",
             labels, paths);
    r = load_text("v17.ini", text);
    CHECK(!r->success);
    CHECK(strstr(r->error, "source_labels") != NULL);
    CHECK(strstr(r->error, "16") != NULL);

    /* 17 paths only (labels default to 4) is also a clean error. */
    snprintf(text, sizeof(text), "[video]\nsource_paths = %s\n", paths);
    r = load_text("v17b.ini", text);
    CHECK(!r->success && strstr(r->error, "source_paths") != NULL);
}

typedef void (*Mutator)(AppConfig *config);

static void m_port0(AppConfig *c) { c->panel_io.port = 0; }
static void m_port_big(AppConfig *c) { c->camera_telemetry.port = 65536; }
static void m_group_unicast(AppConfig *c) { strcpy(c->drive_telemetry.group_ip, "10.0.0.1"); }
static void m_group_text(AppConfig *c) { strcpy(c->imu_telemetry.group_ip, "imu.local"); }
static void m_iface_bad(AppConfig *c) { strcpy(c->wcs_status_receive.iface, "eth0"); }
static void m_stale0(AppConfig *c) { c->panel_io.staleness_ms = 0; }
static void m_stale_neg(AppConfig *c) { c->cce_status_receive.staleness_ms = -5; }
static void m_frame_timeout(AppConfig *c) { c->video.frame_timeout_sec = 0.0; }
static void m_open_nan(AppConfig *c) { c->video.open_timeout_sec = NAN; }
static void m_frozen_neg(AppConfig *c) { c->video.frozen_frame_timeout_sec = -1.0; }
static void m_adsb_port(AppConfig *c) { c->adsb.udp_port = -1; }
static void m_adsb_age(AppConfig *c) { c->adsb.max_track_age_sec = 0.0; }
static void m_adsb_geometry(AppConfig *c) { strcpy(c->adsb.geometry_mode, "flat"); }
static void m_adsb_opacity(AppConfig *c) { c->adsb.ppi_opacity = 2.0; }
static void m_radar_port(AppConfig *c) { c->radar.port = 70000; }
static void m_radar_poll(AppConfig *c) { c->radar.poll_interval_sec = 0.0; }
static void m_radar_timeout(AppConfig *c) { c->radar.request_timeout_sec = -1.0; }
static void m_radar_alt(AppConfig *c) { strcpy(c->radar.altitude_reference, "wgs84"); }
static void m_radar_path(AppConfig *c) { strcpy(c->radar.path, "tracks"); }
static void m_ttl(AppConfig *c) { c->tracker_telemetry_publish.ttl = 300; }
static void m_tracker_port(AppConfig *c) { c->tracker.udp_port = 0; }
static void m_sources0(AppConfig *c) { c->video.source_count = 0; }
static void m_sources17(AppConfig *c) { c->video.source_count = 17; }
static void m_display_mode(AppConfig *c) { strcpy(c->gui.display_mode, "tv"); }

static void test_validate(const char *path)
{
    static const struct
    {
        Mutator mutate;
        const char *expected;
    } cases[] = {
        {m_port0, "[panel_io] port"},
        {m_port_big, "[camera_telemetry] port"},
        {m_group_unicast, "[drive_telemetry] group_ip"},
        {m_group_text, "[imu_telemetry] group_ip"},
        {m_iface_bad, "[wcs_status_receive] iface"},
        {m_stale0, "[panel_io] staleness_ms"},
        {m_stale_neg, "[cce_status_receive] staleness_ms"},
        {m_frame_timeout, "[video] frame_timeout_sec"},
        {m_open_nan, "[video] open_timeout_sec"},
        {m_frozen_neg, "[video] frozen_frame_timeout_sec"},
        {m_adsb_port, "[adsb] udp_port"},
        {m_adsb_age, "[adsb] max_track_age_sec"},
        {m_adsb_geometry, "[adsb] geometry_mode"},
        {m_adsb_opacity, "[adsb] ppi_opacity"},
        {m_radar_port, "[radar] port"},
        {m_radar_poll, "[radar] poll_interval_sec"},
        {m_radar_timeout, "[radar] request_timeout_sec"},
        {m_radar_alt, "[radar] altitude_reference"},
        {m_radar_path, "[radar] path"},
        {m_ttl, "[tracker_telemetry_publish] ttl"},
        {m_tracker_port, "[tracker] udp_port"},
        {m_sources0, "[video] source_labels"},
        {m_sources17, "[video] source_labels"},
        {m_display_mode, "[gui] display_mode"},
    };
    static AppConfig base;
    static AppConfig copy;
    char error[256];
    size_t i;

    g_loaded = load_app_config(path);
    CHECK(g_loaded.success);
    base = g_loaded.config;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        copy = base;
        cases[i].mutate(&copy);
        error[0] = '\0';
        CHECK(!app_config_validate(&copy, error, sizeof(error)));
        if (strstr(error, cases[i].expected) == NULL)
        {
            fprintf(stderr, "case %zu: expected '%s', got '%s'\n", i,
                    cases[i].expected, error);
            ++failures;
        }
    }
    CHECK(!app_config_validate(NULL, error, sizeof(error)));
    CHECK(app_config_validate(&base, NULL, 0));
    copy = base;
    m_port0(&copy);
    CHECK(!app_config_validate(&copy, NULL, 0));
}

int main(int argc, char **argv)
{
    const char *shipped = argc > 1 ? argv[1] : "config/config.ini";
    char command[300];
    snprintf(g_dir, sizeof(g_dir), "/tmp/test_config_%ld", (long)getpid());
    if (mkdir(g_dir, 0755) != 0)
        return 2;

    test_shipped_config(shipped);
    test_defaults();
    test_fallback_rules();
    test_load_errors();
    test_video_capacity();
    test_validate(shipped);

    snprintf(command, sizeof(command), "rm -rf '%s'", g_dir);
    if (system(command) != 0)
        fprintf(stderr, "warning: cleanup failed\n");
    if (failures != 0)
    {
        fprintf(stderr, "test_config_loader: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_config_loader: PASS\n");
    return 0;
}
