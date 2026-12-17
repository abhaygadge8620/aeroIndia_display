/*
 * Standalone test for src/telemetry_structs.c.
 *
 * Build:
 *   gcc -std=c11 -Wall -Wextra -pthread -Iinclude -D_DEFAULT_SOURCE \
 *       -D_POSIX_C_SOURCE=200809L tests/test_telemetry_structs.c \
 *       src/telemetry_structs.c -lm -o /tmp/test_telemetry_structs
 */
#include "telemetry_structs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, \
                    #condition);                                            \
            ++failures;                                                     \
        }                                                                   \
    } while (0)

static TelemetryData sample(void)
{
    TelemetryData d;
    telemetry_data_init(&d);
    d.telemetry_version = 3;
    d.lrf_range_m = 1234;
    d.thermal_reticle_x = 320;
    d.thermal_reticle_y = 256;
    d.thermal_fov_index = 2;
    d.thermal_fov_deg = 12.5;
    d.thermal_nuc_cap = true;
    d.low_light_reticle_x = 960;
    d.low_light_reticle_y = 540;
    d.low_light_fov_index = 1;
    d.low_light_fov_deg = 0.1 + 0.2; /* needs 17 digits to round-trip */
    d.day_reticle_x = 1000;
    d.day_reticle_y = 500;
    d.day_fov_index = 4;
    d.day_fov_deg = 63.7;
    d.tracker_enabled = true;
    d.tracker_x = 10;
    d.tracker_y = -20;
    d.tracker_width = 64;
    d.tracker_height = 48;
    d.tracker_pan_error = -7;
    d.tracker_tilt_error = 9;
    d.pan_deg = 181.25;
    d.tilt_deg = -12.0;
    d.tracker_pan_offset_deg = 0.015;
    d.tracker_tilt_offset_deg = -0.0042;
    d.system_temp_c = 41.5;
    d.gps_latitude = 19.23904;
    d.gps_lat_dir = "S";
    d.gps_longitude = 84.88654;
    d.gps_long_dir = "W";
    d.gps_altitude_m = 6.0;
    d.gps_satellites = 11;
    d.gps_quality = 2;
    d.power_low_light_cam = "ON";
    d.power_day_cam = "OFF";
    d.power_thermal_cam = "ON";
    d.power_plcb = "ON";
    d.power_lrf = "OFF";
    d.total_power_w = 87;
    return d;
}

static bool same_data(const TelemetryData *a, const TelemetryData *b)
{
    return a->telemetry_version == b->telemetry_version &&
           a->lrf_range_m == b->lrf_range_m &&
           a->thermal_reticle_x == b->thermal_reticle_x &&
           a->thermal_reticle_y == b->thermal_reticle_y &&
           a->thermal_fov_index == b->thermal_fov_index &&
           a->thermal_fov_deg == b->thermal_fov_deg &&
           a->thermal_nuc_cap == b->thermal_nuc_cap &&
           a->low_light_reticle_x == b->low_light_reticle_x &&
           a->low_light_reticle_y == b->low_light_reticle_y &&
           a->low_light_fov_index == b->low_light_fov_index &&
           a->low_light_fov_deg == b->low_light_fov_deg &&
           a->day_reticle_x == b->day_reticle_x &&
           a->day_reticle_y == b->day_reticle_y &&
           a->day_fov_index == b->day_fov_index &&
           a->day_fov_deg == b->day_fov_deg &&
           a->tracker_enabled == b->tracker_enabled &&
           a->tracker_x == b->tracker_x && a->tracker_y == b->tracker_y &&
           a->tracker_width == b->tracker_width &&
           a->tracker_height == b->tracker_height &&
           a->tracker_pan_error == b->tracker_pan_error &&
           a->tracker_tilt_error == b->tracker_tilt_error &&
           a->pan_deg == b->pan_deg && a->tilt_deg == b->tilt_deg &&
           a->tracker_pan_offset_deg == b->tracker_pan_offset_deg &&
           a->tracker_tilt_offset_deg == b->tracker_tilt_offset_deg &&
           a->system_temp_c == b->system_temp_c &&
           a->gps_latitude == b->gps_latitude &&
           strcmp(a->gps_lat_dir, b->gps_lat_dir) == 0 &&
           a->gps_longitude == b->gps_longitude &&
           strcmp(a->gps_long_dir, b->gps_long_dir) == 0 &&
           a->gps_altitude_m == b->gps_altitude_m &&
           a->gps_satellites == b->gps_satellites &&
           a->gps_quality == b->gps_quality &&
           strcmp(a->power_low_light_cam, b->power_low_light_cam) == 0 &&
           strcmp(a->power_day_cam, b->power_day_cam) == 0 &&
           strcmp(a->power_thermal_cam, b->power_thermal_cam) == 0 &&
           strcmp(a->power_plcb, b->power_plcb) == 0 &&
           strcmp(a->power_lrf, b->power_lrf) == 0 &&
           a->total_power_w == b->total_power_w;
}

static char *file_json(const TelemetryData *data, bool *ok)
{
    char *text = NULL;
    size_t size = 0;
    FILE *stream = open_memstream(&text, &size);
    if (stream == NULL)
    {
        *ok = false;
        return NULL;
    }
    *ok = telemetry_data_as_json(data, stream);
    fclose(stream);
    return text;
}

static void test_telemetry_data(void)
{
    TelemetryData d = sample();
    TelemetryData parsed;
    TelemetryData defaults;
    char error[128];
    char buffer[4096];
    char small[16];
    size_t needed;
    bool ok;
    char *from_file;

    telemetry_data_init(&defaults);
    CHECK(telemetry_data_validate(&defaults, error, sizeof(error)));
    CHECK(strcmp(defaults.gps_lat_dir, "N") == 0 &&
          strcmp(defaults.power_lrf, "OFF") == 0);
    CHECK(telemetry_data_validate(&d, error, sizeof(error)));

    needed = telemetry_data_to_json(&d, buffer, sizeof(buffer));
    CHECK(needed > 0 && needed < sizeof(buffer));
    CHECK(strlen(buffer) == needed);
    CHECK(strncmp(buffer, "{\n  \"telemetry_version\": 3,\n", 28) == 0);
    CHECK(strstr(buffer, "\"thermal_nuc_cap\": true,\n") != NULL);
    CHECK(strstr(buffer, "\"gps_lat_dir\": \"S\",\n") != NULL);
    CHECK(strstr(buffer, ",\n  \"power_lrf\": \"OFF\",\n  \"total_power_w\": 87\n}\n") != NULL);

    /* The FILE* variant produces byte-identical text. */
    from_file = file_json(&d, &ok);
    CHECK(ok);
    CHECK(from_file != NULL && strcmp(from_file, buffer) == 0);
    free(from_file);
    CHECK(!telemetry_data_as_json(NULL, stdout));
    CHECK(!telemetry_data_as_json(&d, NULL));

    /* snprintf semantics. */
    CHECK(telemetry_data_to_json(&d, NULL, 0) == needed);
    CHECK(telemetry_data_to_json(&d, small, sizeof(small)) == needed);
    CHECK(strlen(small) == sizeof(small) - 1 && strncmp(small, buffer, 15) == 0);
    CHECK(telemetry_data_to_json(NULL, small, sizeof(small)) == 0 && small[0] == '\0');

    /* Round trip. */
    CHECK(telemetry_data_from_json(buffer, strlen(buffer), &parsed));
    CHECK(same_data(&d, &parsed));
    CHECK(parsed.low_light_fov_deg == 0.1 + 0.2);

    /* Missing keys keep defaults; unknown keys are ignored. */
    CHECK(telemetry_data_from_json("{\"lrf_range_m\": 5, \"extra\": [1, {\"a\": null}]}",
                                   strlen("{\"lrf_range_m\": 5, \"extra\": [1, {\"a\": null}]}"),
                                   &parsed));
    CHECK(parsed.lrf_range_m == 5 && parsed.telemetry_version == 0 &&
          strcmp(parsed.gps_long_dir, "E") == 0);

    /* Rejected inputs. */
    {
        static const char *bad[] = {
            "{", "", "[]", "{\"telemetry_version\": \"3\"}",
            "{\"telemetry_version\": 1.5}", "{\"gps_lat_dir\": \"Q\"}",
            "{\"power_lrf\": null}", "{\"thermal_nuc_cap\": 1}",
            "{\"lrf_range_m\": 1} x", "{\"lrf_range_m\": 01}",
            "{\"a\": \"\\x\"}", "{\"pan_deg\": 1e999}",
            "{\"lrf_range_m\": 99999999999}",
        };
        size_t i;
        for (i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
        {
            TelemetryData untouched = sample();
            CHECK(!telemetry_data_from_json(bad[i], strlen(bad[i]), &untouched));
            CHECK(untouched.lrf_range_m == 1234); /* output untouched */
        }
        CHECK(!telemetry_data_from_json(NULL, 0, &parsed));
        CHECK(!telemetry_data_from_json("{}", 2, NULL));
    }

    /* Validation failures. */
    {
        TelemetryData x = sample();
        x.thermal_fov_deg = NAN;
        CHECK(!telemetry_data_validate(&x, error, sizeof(error)));
        CHECK(strstr(error, "thermal_fov_deg") != NULL);
        /* Non-finite numbers are written as null and read back as NaN. */
        needed = telemetry_data_to_json(&x, buffer, sizeof(buffer));
        CHECK(strstr(buffer, "\"thermal_fov_deg\": null,") != NULL);
        CHECK(telemetry_data_from_json(buffer, needed, &parsed));
        CHECK(isnan(parsed.thermal_fov_deg));
        CHECK(!telemetry_data_validate(&parsed, NULL, 0));

        x = sample();
        x.gps_lat_dir = "X";
        CHECK(!telemetry_data_validate(&x, error, sizeof(error)) &&
              strstr(error, "gps_lat_dir") != NULL);
        x = sample();
        x.power_plcb = NULL;
        CHECK(!telemetry_data_validate(&x, error, sizeof(error)) &&
              strstr(error, "power_plcb") != NULL);
        x = sample();
        x.gps_quality = 12;
        CHECK(!telemetry_data_validate(&x, error, sizeof(error)) &&
              strstr(error, "gps_quality") != NULL);
        x = sample();
        x.gps_latitude = 91.0;
        CHECK(!telemetry_data_validate(&x, error, sizeof(error)));
        x = sample();
        x.tracker_width = -1;
        CHECK(!telemetry_data_validate(&x, error, sizeof(error)));
        x = sample();
        x.system_temp_c = INFINITY;
        CHECK(!telemetry_data_validate(&x, error, sizeof(error)));
        CHECK(!telemetry_data_validate(NULL, error, sizeof(error)));
    }
}

static void test_transport_header(void)
{
    TelemetryTransportHeader h;
    TelemetryTransportHeader back;
    unsigned char bytes[24];
    char json[256];
    char error[128];

    telemetry_transport_header_init(&h);
    CHECK(telemetry_transport_header_validate(&h, error, sizeof(error)));
    h.topic_id = 0x1234;
    h.seq = 0xA1B2C3D4u;
    h.timestamp_ms = 0x0102030405060708ull;
    h.payload_len = 300;
    CHECK(telemetry_transport_header_encode(&h, bytes, sizeof(bytes)));
    CHECK(memcmp(bytes, "LCU1", 4) == 0);
    CHECK(bytes[4] == 0 && bytes[5] == 1 && bytes[6] == 0x12 && bytes[7] == 0x34);
    CHECK(bytes[12] == 0x01 && bytes[19] == 0x08);
    CHECK(bytes[22] == 0x01 && bytes[23] == 0x2C);
    CHECK(telemetry_transport_header_decode(bytes, sizeof(bytes), &back));
    CHECK(back.magic == h.magic && back.version == h.version &&
          back.topic_id == h.topic_id && back.seq == h.seq &&
          back.timestamp_ms == h.timestamp_ms &&
          back.payload_len == h.payload_len);
    CHECK(!telemetry_transport_header_decode(bytes, 23, &back));
    CHECK(!telemetry_transport_header_encode(&h, bytes, 23));

    CHECK(telemetry_transport_header_to_json(&h, json, sizeof(json)) < sizeof(json));
    CHECK(strcmp(json, "{\"magic\":1279481137,\"version\":1,\"topic_id\":4660,"
                       "\"seq\":2712847316,\"timestamp_ms\":72623859790382856,"
                       "\"payload_len\":300}") == 0);

    h.payload_len = 1377;
    CHECK(!telemetry_transport_header_validate(&h, error, sizeof(error)) &&
          strstr(error, "payload_len") != NULL);
    h.payload_len = 10;
    h.magic = 0;
    CHECK(!telemetry_transport_header_validate(&h, error, sizeof(error)) &&
          strstr(error, "magic") != NULL);
    h.magic = TELEMETRY_TRANSPORT_MAGIC;
    h.version = 2;
    CHECK(!telemetry_transport_header_validate(&h, error, sizeof(error)));
}

static void test_drive_structs(void)
{
    char json[1024];
    char error[128];
    double degrees;

    {
        TelemetryDriveAxisState s;
        TelemetryDriveAxisState back;
        telemetry_drive_axis_state_init(&s);
        CHECK(telemetry_drive_axis_state_validate(&s, error, sizeof(error)));
        s.has_motion_params = true;
        s.velocity = 12.5;
        s.accel = 100.0;
        s.decel = 90.0;
        s.target_deg = -45.125;
        s.target_pos = 1e-3;
        s.last_update_ms = 4000000000u;
        CHECK(telemetry_drive_axis_state_to_json(&s, json, sizeof(json)) < sizeof(json));
        CHECK(telemetry_drive_axis_state_from_json(json, strlen(json), &back));
        CHECK(back.has_motion_params && back.velocity == 12.5 &&
              back.target_deg == -45.125 && back.target_pos == 1e-3 &&
              back.last_update_ms == 4000000000u);
        s.velocity = NAN;
        CHECK(!telemetry_drive_axis_state_validate(&s, error, sizeof(error)) &&
              strstr(error, "velocity") != NULL);
        CHECK(!telemetry_drive_axis_state_from_json("{\"last_update_ms\":-1}", 21, &back));
    }
    {
        TelemetryDrivePeriodic p;
        TelemetryDrivePeriodic back;
        telemetry_drive_periodic_init(&p);
        p.axis = 1;
        p.drive_connected = true;
        p.motor_current = 2.75;
        p.dc_bus = 48.0;
        p.fault.raw_code = 0x8001;
        p.fault.system_ok = true;
        p.fault.motion_complete = true;
        CHECK(telemetry_drive_periodic_validate(&p, error, sizeof(error)));
        CHECK(telemetry_drive_periodic_to_json(&p, json, sizeof(json)) < sizeof(json));
        CHECK(strstr(json, "\"fault_raw\":32769,\"fault_bits\":{\"short_circuit\":false,"
                           "\"system_ok\":true") != NULL);
        CHECK(telemetry_drive_periodic_from_json(json, strlen(json), &back));
        CHECK(back.axis == 1 && back.drive_connected && back.motor_current == 2.75 &&
              back.fault.raw_code == 0x8001 && back.fault.system_ok &&
              back.fault.motion_complete && !back.fault.over_temp);
        CHECK(!telemetry_drive_periodic_from_json("{\"fault_bits\":3}", 16, &back));
        p.dc_bus = -5.0;
        CHECK(!telemetry_drive_periodic_validate(&p, error, sizeof(error)));
        CHECK(telemetry_drive_fault_status_to_json(&p.fault, json, sizeof(json)) < sizeof(json));
        CHECK(strncmp(json, "{\"raw_code\":32769,\"short_circuit\":false", 39) == 0);
    }
    {
        TelemetryDriveContinuous c;
        TelemetryDriveContinuous back;
        const char *python_style =
            "{\"type\":\"continuous\",\"axis\":2,\"actual_pos_mm\":10.5,"
            "\"angle_feedback\":-1234,\"angle_feedback_register\":\"R\\\"x\\u00e9\","
            "\"rpm\":1500.0,\"io_status\":65535}";
        telemetry_drive_continuous_init(&c);
        CHECK(telemetry_drive_continuous_validate(&c, error, sizeof(error)));
        CHECK(!telemetry_drive_continuous_angle_deg(&c, &degrees));
        CHECK(telemetry_drive_continuous_to_json(&c, json, sizeof(json)) < sizeof(json));
        CHECK(strcmp(json, "{\"axis\":0,\"actual_pos_mm\":0,\"rpm\":0,\"io_status\":0}") == 0);

        CHECK(telemetry_drive_continuous_from_json(python_style, strlen(python_style), &back));
        CHECK(back.axis == 2 && back.has_angle_feedback && back.angle_feedback == -1234.0);
        CHECK(strcmp(back.angle_feedback_register, "R\"x\xc3\xa9") == 0);
        CHECK(!back.has_pos_mm && back.io_status == 65535);
        CHECK(telemetry_drive_continuous_angle_deg(&back, &degrees) && degrees == -12.34);
        CHECK(telemetry_drive_continuous_validate(&back, error, sizeof(error)));

        /* Serialise and parse again: identical. */
        CHECK(telemetry_drive_continuous_to_json(&back, json, sizeof(json)) < sizeof(json));
        CHECK(telemetry_drive_continuous_from_json(json, strlen(json), &c));
        CHECK(c.angle_feedback == back.angle_feedback &&
              strcmp(c.angle_feedback_register, back.angle_feedback_register) == 0 &&
              c.rpm == 1500.0);

        CHECK(!telemetry_drive_continuous_from_json("{\"io_status\":65536}", 19, &back));
        {
            char longer[200];
            snprintf(longer, sizeof(longer), "{\"angle_feedback_register\":\"%070d\"}", 0);
            CHECK(!telemetry_drive_continuous_from_json(longer, strlen(longer), &back));
        }
        back.has_pos_mm = true;
        back.has_angle_feedback = false;
        back.pos_mm = 33.0;
        CHECK(telemetry_drive_continuous_angle_deg(&back, &degrees) && degrees == 33.0);
        back.axis = 99;
        CHECK(!telemetry_drive_continuous_validate(&back, error, sizeof(error)) &&
              strstr(error, "axis") != NULL);
    }
    {
        TelemetryDriveOnce o;
        telemetry_drive_once_init(&o);
        o.axis = 1;
        o.version = 3;
        o.revision = 2;
        o.release = 7;
        CHECK(telemetry_drive_once_validate(&o, error, sizeof(error)));
        CHECK(telemetry_drive_once_to_json(&o, json, sizeof(json)) < sizeof(json));
        CHECK(strcmp(json, "{\"type\":\"once\",\"axis\":1,\"version\":3,"
                           "\"revision\":2,\"release\":7}") == 0);
        o.axis = -1;
        CHECK(!telemetry_drive_once_validate(&o, error, sizeof(error)));
    }
    {
        TelemetryDioStatus d;
        TelemetryDioStatus back;
        telemetry_dio_status_init(&d);
        d.dio_connected = true;
        d.di_bits = 0xBEEF;
        d.do_bits = 3;
        CHECK(telemetry_dio_status_to_json(&d, json, sizeof(json)) < sizeof(json));
        CHECK(strcmp(json, "{\"dio_connected\":true,\"di_bits\":48879,\"do_bits\":3}") == 0);
        CHECK(telemetry_dio_status_from_json(json, strlen(json), &back));
        CHECK(back.dio_connected && back.di_bits == 0xBEEF && back.do_bits == 3);
    }
}

static void test_imu_gps(void)
{
    char json[512];
    char error[128];
    TelemetryImuAttitude a;
    TelemetryImuAttitude back;
    TelemetryGpsFix g;
    TelemetryGpsFix gback;
    const char *merged = "{\"roll\":1.5,\"pitch\":-2.25,\"heading\":359.5,"
                         "\"lat\":19.23904,\"lon\":84.88654,\"cog\":12.0,"
                         "\"topics\":{\"nav_para1\":{\"euler_deg\":[1.5,-2.25,359.5]}}}";

    telemetry_imu_attitude_init(&a);
    CHECK(!a.valid && telemetry_imu_attitude_validate(&a, error, sizeof(error)));
    CHECK(telemetry_imu_attitude_from_json(merged, strlen(merged), &back));
    CHECK(back.valid && back.roll_deg == 1.5 && back.pitch_deg == -2.25 &&
          back.heading_deg == 359.5);
    CHECK(telemetry_imu_attitude_validate(&back, error, sizeof(error)));
    CHECK(telemetry_imu_attitude_to_json(&back, json, sizeof(json)) < sizeof(json));
    CHECK(strcmp(json, "{\"valid\":true,\"roll\":1.5,\"pitch\":-2.25,\"heading\":359.5}") == 0);
    CHECK(telemetry_imu_attitude_from_json("{\"roll\":1}", 10, &a));
    CHECK(!a.valid);
    back.pitch_deg = 95.0;
    CHECK(!telemetry_imu_attitude_validate(&back, error, sizeof(error)) &&
          strstr(error, "pitch") != NULL);

    CHECK(telemetry_gps_fix_from_json(merged, strlen(merged), &g));
    CHECK(g.valid && g.lat_deg == 19.23904 && g.lon_deg == 84.88654);
    CHECK(g.has_cog && g.cog_deg == 12.0 && !g.has_sog && !g.has_alt);
    CHECK(telemetry_gps_fix_validate(&g, error, sizeof(error)));
    CHECK(telemetry_gps_fix_to_json(&g, json, sizeof(json)) < sizeof(json));
    CHECK(strncmp(json, "{\"valid\":true,\"lat\":", 20) == 0);
    CHECK(strstr(json, ",\"lon\":") != NULL);
    CHECK(strstr(json, "alt_m") == NULL && strstr(json, "sog") == NULL);
    CHECK(strstr(json, ",\"cog\":12}") != NULL);
    CHECK(telemetry_gps_fix_from_json(json, strlen(json), &gback));
    CHECK(gback.valid && gback.lat_deg == g.lat_deg && gback.lon_deg == g.lon_deg &&
          gback.has_cog && !gback.has_sog);
    g.lat_deg = -91.0;
    CHECK(!telemetry_gps_fix_validate(&g, error, sizeof(error)) &&
          strstr(error, "lat") != NULL);
    g.lat_deg = 0.0;
    g.has_sog = true;
    g.sog_kn = -1.0;
    CHECK(!telemetry_gps_fix_validate(&g, error, sizeof(error)) &&
          strstr(error, "sog") != NULL);
    g.valid = false;
    CHECK(telemetry_gps_fix_validate(&g, error, sizeof(error)));
    CHECK(telemetry_gps_fix_from_json("{\"lat\":1}", 9, &g) && !g.valid);
}

int main(void)
{
    test_telemetry_data();
    test_transport_header();
    test_drive_structs();
    test_imu_gps();
    if (failures != 0)
    {
        fprintf(stderr, "test_telemetry_structs: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_telemetry_structs: PASS\n");
    return 0;
}
