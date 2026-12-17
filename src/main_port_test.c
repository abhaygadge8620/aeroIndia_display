
#include "main_port_test.h"
#include "main_runtime.c"
#include <assert.h>

int main(void)
{
    MainResolution resolution;
    MainTrackerSnapshot tracker = {
        .tracker_track_cam_id = 2,
        .thermal_ret_x = 320,
        .thermal_ret_y = 256,
        .low_light_ret_x = 960,
        .low_light_ret_y = 540,
        .day_ret_x = 1920,
        .day_ret_y = 1080,
        .thermal_fov_deg = 25.0,
        .low_light_fov_deg = 40.0,
        .day_fov_deg = 60.0
    };
    assert(strcmp(main_resolve_active_camera_key("DAY1", ""), "low_light") == 0);
    assert(strcmp(main_resolve_active_camera_key("DAY2", ""), "day") == 0);
    assert(strcmp(main_resolve_effective_camera_key(
        "SDI", "/dev/video0", 2, "thermal"), "low_light") == 0);
    assert(main_get_coordinate_resolution("SDI", "/dev/video0", &tracker,
        "thermal", (MainResolution){640, 480}, &resolution));
    assert(resolution.width == 1920 && resolution.height == 1080);

    double x, y, relative_azimuth, relative_altitude;
    assert(main_project_adsb_target_to_frame(0.0, 0.0, 0.0, 0.0, 0.0,
        0.0, 0.0, 0.0, 60.0, main_horizontal_to_vertical_fov_deg(
        60.0, (MainResolution){2048, 1080}), (MainResolution){2048, 1080},
        &x, &y, &relative_azimuth, &relative_altitude));
    assert(fabs(x - 1024.0) < 1e-9 && fabs(y - 540.0) < 1e-9);
    assert(fabs(relative_azimuth) < 1e-9 &&
           fabs(relative_altitude) < 1e-9);

    MainArticleStatus article[] = {
        {"M1.4", "AVL"}, {"M1.2", "NONE"}
    };
    MainCceSnapshot cce = {
        .articles = {{"M1.4", "AVL"}, {"M1.2", "NONE"}},
        .article_count = 2,
        .selected_article_location = "M1.2",
        .selected_article_status = "ACTIVE",
        .bcu_counts = {1, -1, 0, 2},
        .has_cce_snapshot = true,
        .fcs_requested_mode = "COMBAT",
        .fcs_confirmed_mode = "STANDBY"
    };
    MainCceStatuses statuses;
    bool requested_unconfirmed;
    (void)article;
    assert(main_build_cce_statuses(&cce, true, &statuses));
    assert(strcmp(statuses.article_statuses[0].status, "AVL") == 0);
    assert(strcmp(statuses.article_statuses[1].status, "ACTIVE") == 0);
    assert(strcmp(statuses.bcu_statuses[1].status, "----") == 0);
    assert(strcmp(main_engagement_status_from_cce(&cce, true,
        &requested_unconfirmed), "CMBT") == 0);
    assert(requested_unconfirmed);

    MainPanelInput panel_inputs[] = {
        {1, "TARGET_SPEED_FAST", 1, true},
        {2, "CHASE_HEAD", 1, true},
        {3, "COMBAT", 0, true},
        {4, "LAUNCH_KEY_EN", 1, true}
    };
    MainPanelSnapshot panel = {panel_inputs, 4};
    assert(strcmp(main_panel_skr_tgt_spd(&panel), "FAST") == 0);
    assert(strcmp(main_panel_skr_chase(&panel), "HEAD") == 0);
    assert(strcmp(main_panel_engagement_status(&panel), "STBY") == 0);
    assert(strcmp(main_panel_launch_status(&panel), "ARMD") == 0);

    MainValue heading_items[] = {
        {.type = MAIN_VALUE_NUMBER, .as.number = 1.0},
        {.type = MAIN_VALUE_NUMBER, .as.number = 2.0},
        {.type = MAIN_VALUE_NUMBER, .as.number = 3.0}
    };
    MainValue angles = {
        .type = MAIN_VALUE_ARRAY,
        .as.array = {heading_items, 3}
    };
    MainObjectEntry pure_entries[] = {{"angles_deg", &angles}};
    MainValue pure_ins = {
        .type = MAIN_VALUE_OBJECT,
        .as.object = {pure_entries, 1}
    };
    MainObjectEntry root_entries[] = {{"pure_ins", &pure_ins}};
    MainValue root = {
        .type = MAIN_VALUE_OBJECT,
        .as.object = {root_entries, 1}
    };
    MainNavigationOverride override_config = {
        .heading_override_enabled = true,
        .gps_override_enabled = true,
        .heading_deg = -10.0,
        .latitude_deg = 12.5,
        .longitude_deg = -45.25,
        .altitude_m = 700.0
    };
    MainValue *overridden;
    bool owns_override;
    assert(main_apply_nav_override(&root, &override_config, &overridden,
                                    &owns_override));
    assert(owns_override);
    MainValue *heading = main_resolve_mapping_path(overridden,
                                                    "pure_ins.angles_deg.2");
    assert(heading != NULL && heading->type == MAIN_VALUE_NUMBER &&
           fabs(heading->as.number - 350.0) < 1e-9);
    assert(main_resolve_mapping_path(overridden, "gps_para.wgs84.lat") != NULL);
    assert(main_resolve_mapping_path(&root, "pure_ins.angles_deg.2")->as.number
           == 3.0);
    main_value_free(overridden);

    MainValue number = {.type = MAIN_VALUE_NUMBER, .as.number = -12.34};
    char formatted[64];
    assert(main_format_imu_hud_value(&number, "signed_deg", formatted,
        sizeof(formatted)));
    assert(strcmp(formatted, "-12.3\xc2\xb0") == 0);

    MainVideoSource rtsp = {"RTSP", "rtsp://host/camera", NULL};
    MainVideoConfig video_config = {
        .v4l2_width = 0,
        .v4l2_height = 0,
        .open_timeout_sec = 2.5,
        .frame_timeout_sec = 2.0,
        .frozen_frame_timeout_sec = 3.0,
        .retry_interval_sec = 1.0,
        .v4l2_fourcc = "MJPG"
    };
    MainVideoOpenOptions options;
    assert(main_video_open_options(&rtsp, &video_config, &options));
    assert(options.low_latency && options.drain_grabs == 4 &&
           options.requested_fourcc[0] == '\0');
    assert(strcmp(main_source_retry_backoff_sec(0.0) == 0.1
        ? "ok" : "bad", "ok") == 0);
    char source_key[128];
    assert(main_make_source_key(&rtsp, source_key, sizeof(source_key)));
    assert(strcmp(source_key, "RTSP|'rtsp://host/camera'") == 0);

    MainBgrImage frame;
    assert(main_build_video_unavailable_frame(2, 1, "title", NULL, 0,
        NULL, &frame));
    assert(frame.width == 2 && frame.height == 1);
    assert(frame.pixels[0] == 24 && frame.pixels[1] == 18 &&
           frame.pixels[2] == 18);
    main_free_video_unavailable_frame(&frame);
    return 0;
}
