/* Standalone tests for the camera / IMU / drive multicast receivers.
 *
 * Build:
 *   gcc -std=c11 -Wall -Wextra -pthread -Iinclude -D_DEFAULT_SOURCE \
 *       -D_POSIX_C_SOURCE=200809L tests/test_multicast_telemetry.c \
 *       src/multicast_telemetry.c -lm -o /tmp/test_mt
 *
 * Returns 0 when every CHECK passes. The real-socket loopback multicast part
 * prints "SKIP: ..." (and does not fail) when the environment cannot deliver
 * multicast over loopback.
 */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "multicast_telemetry.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
    ++g_checks; \
    if (!(cond)) { ++g_failures; fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

#define CHECK_NEAR(a, b, eps) CHECK(fabs((double)(a) - (double)(b)) <= (eps))

/* Groups used by the unit tests. Port 0 binds an ephemeral port, so these
 * receivers never see real traffic: only *_process_datagram feeds them. */
#define T_GROUP "239.255.77.1"

static void sleep_ms(unsigned int ms)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000U);
    ts.tv_nsec = (long)(ms % 1000U) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

static double mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

/* ---- wire-format builders (see multicast_telemetry.py) -------------------- */

static void put_be16(unsigned char *p, unsigned int v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static void put_be32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}
static void put_be64(unsigned char *p, uint64_t v)
{
    put_be32(p, (uint32_t)(v >> 32)); put_be32(p + 4, (uint32_t)v);
}

/* Legacy transport header "!IHHIQI" (24 bytes): magic, version, topic_id,
 * seq, ts_ms, payload_len, followed by the JSON payload. */
static size_t build_transport(unsigned char *out, size_t cap, const char *json)
{
    size_t n = strlen(json);
    if (24U + n > cap) return 0U;
    put_be32(out, 0x4C435531U);   /* "LCU1" */
    put_be16(out + 4, 1U);         /* version */
    put_be16(out + 6, 7U);         /* topic id */
    put_be32(out + 8, 42U);        /* seq */
    put_be64(out + 12, UINT64_C(1700000000000)); /* ts_ms */
    put_be32(out + 20, (uint32_t)n);
    memcpy(out + 24, json, n);
    return 24U + n;
}

/* UMC header "!IBBHHIQI" (26 bytes): magic, version, flags, header_len,
 * topic_len, payload_len, ts_ms, seq; then topic bytes; payload starts at
 * header_len (= 26 + topic_len here). */
static size_t build_umc(unsigned char *out, size_t cap, const char *topic, const char *json)
{
    size_t tl = strlen(topic), n = strlen(json), hl = 26U + tl;
    if (hl + n > cap) return 0U;
    put_be32(out, 0x554D4331U);   /* "UMC1" */
    out[4] = 1U; out[5] = 0U;
    put_be16(out + 6, (unsigned int)hl);
    put_be16(out + 8, (unsigned int)tl);
    put_be32(out + 10, (uint32_t)n);
    put_be64(out + 14, UINT64_C(1700000000000));
    put_be32(out + 22, 99U);
    memcpy(out + 26, topic, tl);
    memcpy(out + hl, json, n);
    return hl + n;
}

static void feed_cam(CameraMulticastTelemetryReceiver *r, const char *json)
{
    mt_camera_process_datagram(r, (const unsigned char *)json, strlen(json));
}
static void feed_imu(ImuMulticastReceiver *r, const char *json)
{
    mt_imu_process_datagram(r, (const unsigned char *)json, strlen(json));
}
static void feed_drive(DriveMulticastTelemetryReceiver *r, const char *json)
{
    mt_drive_process_datagram(r, (const unsigned char *)json, strlen(json));
}

static double json_num(const MtJson *obj, const char *key)
{
    double d = NAN;
    (void)mt_json_as_double(mt_json_object_get(obj, key), &d);
    return d;
}

static const char *value_text(const MtValue *v)
{
    if (!v->present || v->json == NULL) return NULL;
    if (v->json->type == MT_JSON_STRING || v->json->type == MT_JSON_NUMBER) return v->json->as.text;
    return NULL;
}

/* ---- camera --------------------------------------------------------------- */

static atomic_int g_cam_callbacks;
static void cam_cb(const TrackerTelemetrySnapshot *s, int64_t wall, int64_t mono, void *ud)
{
    (void)s; (void)wall; (void)mono; (void)ud;
    atomic_fetch_add(&g_cam_callbacks, 1);
}

static const char *CAM_JSON =
    "{\"type\":\"tracker_telemetry\",\"seq\":77,\"camera_id\":5,\"track_cam_id\":1,"
    "\"tracker_enable_mode\":1,\"tracker_ret_x\":320,\"tracker_ret_y\":240,"
    "\"tracker_bb_w\":40,\"tracker_bb_h\":30,\"tracker_pan_err\":-3,\"tracker_tilt_err\":4,"
    "\"track_mode\":2,\"track_type\":3,\"detection_mode\":1,"
    "\"thermal_ret_x\":321,\"thermal_ret_y\":241,\"thermal_fov_deg\":12.5,"
    "\"day_ret_x\":960,\"day_ret_y\":540,\"day_fov_deg\":3.25,\"lrf_range\":1234.5,"
    "\"pan_deg\":10.25,\"tilt_deg\":-1.5,\"camera_timestamp_us\":1700000000123456,"
    "\"owl_tx_wallclock_us\":1700000000200000,\"camera_source_sequence\":9001,"
    "\"owl_boot_id\":\"boot-abc\",\"tracker_valid\":\"OK\",\"tracker_status\":\"TRACKING\","
    "\"tracker_confidence\":0.875,\"camera_timestamp_parse_valid\":true}";

static void test_camera_parsing(void)
{
    CameraMulticastTelemetryReceiver r;
    TrackerTelemetrySnapshot s;
    MtReceiverStats st;
    unsigned char buf[4096];
    size_t n;
    const char *txt;

    atomic_store(&g_cam_callbacks, 0);
    CHECK(mt_camera_init(&r, T_GROUP, 0, 1000, "", true, cam_cb, NULL) == 0);
    mt_camera_get_stats(&r, &st);
    CHECK(st.socket_ok);
    CHECK(!st.running);
    CHECK(st.rx_count == 0U);
    CHECK(!mt_camera_is_fresh(&r, 0, false, 0.0));

    /* 1. raw JSON */
    feed_cam(&r, CAM_JSON);
    mt_camera_get_snapshot(&r, &s);
    CHECK(s.active);
    CHECK(s.camera_id == 5 && s.track_cam_id == 1);
    CHECK(s.tracker_ret_x == 320 && s.tracker_ret_y == 240);
    CHECK(s.tracker_bb_w == 40 && s.tracker_bb_h == 30);
    CHECK(s.tracker_pan_err == -3 && s.tracker_tilt_err == 4);
    CHECK(s.track_mode == 2 && s.track_type == 3 && s.detection_mode == 1);
    CHECK(s.thermal_ret_x == 321 && s.thermal_ret_y == 241);
    CHECK_NEAR(s.thermal_fov_deg, 12.5, 1e-9);
    CHECK(s.day_ret_x == 960 && s.day_ret_y == 540);
    CHECK_NEAR(s.day_fov_deg, 3.25, 1e-9);
    CHECK_NEAR(s.lrf_range_m, 1234.5, 1e-9);           /* lrf_range fallback */
    CHECK_NEAR(s.pan_deg, 10.25, 1e-9);
    CHECK_NEAR(s.tilt_deg, -1.5, 1e-9);
    CHECK(s.camera_timestamp_us == INT64_C(1700000000123456));
    CHECK(s.owl_tx_wallclock_us == INT64_C(1700000000200000));
    CHECK(s.camera_source_sequence == 9001);
    CHECK(s.owl_packet_sequence == 77);                 /* from "seq" */
    CHECK(!s.camera_source_sequence_synthetic);         /* absent -> False as in Python */
    txt = value_text(&s.owl_boot_id); CHECK(txt != NULL && strcmp(txt, "boot-abc") == 0);
    CHECK(s.tracker_valid.present && s.tracker_valid.json != NULL &&
          s.tracker_valid.json->type == MT_JSON_BOOL && s.tracker_valid.json->as.boolean);
    txt = value_text(&s.tracker_status); CHECK(txt != NULL && strcmp(txt, "TRACKING") == 0);
    CHECK(s.tracker_confidence.present);
    CHECK(s.camera_timestamp_parse_valid);
    CHECK(s.updated_ms > 0.0);
    CHECK(fabs(mt_now_ms() - s.updated_ms) < 5000.0);   /* same (wall) clock */
    mt_tracker_snapshot_free(&s);
    CHECK(atomic_load(&g_cam_callbacks) == 1);

    /* 2. legacy transport header, nested under "body" */
    n = build_transport(buf, sizeof(buf),
        "{\"type\":\"other\",\"body\":{\"type\":\"camera_telemetry\",\"tracker_x\":11,\"tracker_y\":12,"
        "\"tracker_width\":0,\"tracker_height\":0,\"camera_id\":2}}");
    CHECK(n > 0U);
    mt_camera_process_datagram(&r, buf, n);
    mt_camera_get_snapshot(&r, &s);
    CHECK(s.tracker_ret_x == 11 && s.tracker_ret_y == 12);
    CHECK(s.camera_id == 2 && s.track_cam_id == 2);     /* track_cam_id falls back to camera_id */
    CHECK(s.active);                                    /* ret_x > 0 */
    CHECK(s.lrf_range_m == 0.0);
    mt_tracker_snapshot_free(&s);

    /* 3. UMC header with topic */
    n = build_umc(buf, sizeof(buf), "owl/tracker_telemetry",
        "{\"type\":\"camera_telem\",\"tracker_ret_x\":0,\"tracker_ret_y\":0,\"low_light_ret_x\":5,"
        "\"low_light_fov_deg\":7.5}");
    CHECK(n > 0U);
    mt_camera_process_datagram(&r, buf, n);
    mt_camera_get_snapshot(&r, &s);
    CHECK(!s.active);
    CHECK(s.low_light_ret_x == 5);
    CHECK_NEAR(s.low_light_fov_deg, 7.5, 1e-9);
    mt_tracker_snapshot_free(&s);

    /* 4. ignored: own publish source, wrong type */
    feed_cam(&r, "{\"type\":\"tracker_telemetry\",\"source\":\"main_display_tracker_tx\",\"tracker_ret_x\":999}");
    feed_cam(&r, "{\"type\":\"continuous\",\"tracker_ret_x\":999}");
    mt_camera_get_snapshot(&r, &s);
    CHECK(s.tracker_ret_x == 0 && s.low_light_ret_x == 5);
    mt_tracker_snapshot_free(&s);

    /* 5. malformed */
    feed_cam(&r, "{\"type\":\"tracker_telemetry\",\"tracker_ret_x\":");
    feed_cam(&r, "not json at all");
    {
        unsigned char bad[30];
        memset(bad, 0, sizeof(bad));
        put_be32(bad, 0x554D4331U);                     /* UMC magic, payload_len 0 */
        mt_camera_process_datagram(&r, bad, sizeof(bad));
    }

    mt_camera_get_stats(&r, &st);
    CHECK(st.rx_count == 8U);
    CHECK(st.accepted_count == 3U);
    CHECK(st.ignored_count == 2U);
    CHECK(st.parse_errors == 3U);
    CHECK(st.last_error[0] != '\0');
    CHECK(strstr(st.last_error, "parse") != NULL);
    CHECK(st.last_rx_ms >= st.last_accept_ms && st.last_accept_ms > 0.0);
    CHECK(atomic_load(&g_cam_callbacks) == 3);

    /* freshness */
    {
        double now = mt_now_ms();
        CHECK(mt_camera_is_fresh(&r, 0, false, 0.0));
        CHECK(mt_camera_is_fresh(&r, 0, true, now + 900.0));    /* configured 1000 ms */
        CHECK(!mt_camera_is_fresh(&r, 0, true, now + 1500.0));
        CHECK(mt_camera_is_fresh(&r, 5000, true, now + 1500.0));
        CHECK(!mt_updated_ms_is_fresh(0.0, 1000, true, now));
    }
    mt_camera_dispose(&r);
}

static void test_camera_staleness(void)
{
    CameraMulticastTelemetryReceiver r;
    TrackerTelemetrySnapshot s;
    const char *txt;
    CHECK(mt_camera_init(&r, T_GROUP, 0, 60, NULL, true, NULL, NULL) == 0);
    feed_cam(&r, CAM_JSON);
    CHECK(mt_camera_is_fresh(&r, 0, false, 0.0));
    mt_camera_get_snapshot(&r, &s);
    CHECK(s.active && s.tracker_bb_w == 40);
    mt_tracker_snapshot_free(&s);
    sleep_ms(150U);
    CHECK(!mt_camera_is_fresh(&r, 0, false, 0.0));          /* true -> false after staleness */
    mt_camera_get_snapshot(&r, &s);
    CHECK(!s.active && s.tracker_bb_w == 0 && s.tracker_ret_x == 0);
    txt = value_text(&s.tracker_status); CHECK(txt != NULL && strcmp(txt, "STALE") == 0);
    CHECK(s.tracker_age_ms.present && s.tracker_age_ms.json != NULL &&
          atoi(s.tracker_age_ms.json->as.text) >= 100);
    mt_tracker_snapshot_free(&s);
    mt_camera_dispose(&r);
}

/* ---- IMU ------------------------------------------------------------------ */

static void test_imu(void)
{
    ImuMulticastReceiver r;
    MtReceiverStats st;
    MtJson *snap;
    const MtJson *topics;
    double updated = -1.0;
    unsigned char buf[4096];
    size_t n;

    CHECK(mt_imu_init(&r, T_GROUP, 0, "") == 0);
    CHECK(!mt_imu_is_fresh(&r, 0, false, 0.0));
    snap = mt_imu_get_snapshot_ex(&r, &updated);
    CHECK(snap != NULL && updated == 0.0);
    mt_json_free(snap);

    /* UMC with topic path: leaf, lower-cased, becomes the key */
    n = build_umc(buf, sizeof(buf), " ins/NAV_PARA1 ",
        "{\"euler_deg\":[1.5,-2.5,270.25],\"wgs84\":{\"lat\":12.345,\"lon\":77.5}}");
    CHECK(n > 0U);
    mt_imu_process_datagram(&r, buf, n);
    snap = mt_imu_get_snapshot_ex(&r, &updated);
    CHECK(snap != NULL);
    CHECK(updated > 0.0 && fabs(mt_now_ms() - updated) < 5000.0);
    CHECK_NEAR(json_num(snap, "roll"), 1.5, 1e-9);
    CHECK_NEAR(json_num(snap, "pitch"), -2.5, 1e-9);
    CHECK_NEAR(json_num(snap, "heading"), 270.25, 1e-9);
    CHECK_NEAR(json_num(snap, "lat"), 12.345, 1e-9);
    CHECK_NEAR(json_num(snap, "lon"), 77.5, 1e-9);
    CHECK_NEAR(json_num(snap, "updated_ms"), updated, 1e-3);
    {
        const MtJson *lt = mt_json_object_get(snap, "last_topic");
        CHECK(lt != NULL && lt->type == MT_JSON_STRING && strcmp(lt->as.text, "nav_para1") == 0);
    }
    mt_json_free(snap);

    /* raw JSON with "topic" field, nested body */
    feed_imu(&r, "{\"topic\":\"nav/gps_para\",\"body\":{\"wgs84\":{\"lat\":1.25,\"lon\":2.5},"
                 "\"cog_deg\":90.5,\"sog_kn\":12.0}}");
    /* legacy transport header with topic field */
    n = build_transport(buf, sizeof(buf), "{\"topic\":\"pure_ins\",\"angles_deg\":[0.5,0.25,180.0]}");
    mt_imu_process_datagram(&r, buf, n);

    snap = mt_imu_get_snapshot(&r);
    CHECK(snap != NULL);
    CHECK_NEAR(json_num(snap, "lat"), 1.25, 1e-9);           /* gps_para overrides nav_para1 */
    CHECK_NEAR(json_num(snap, "cog"), 90.5, 1e-9);
    CHECK_NEAR(json_num(snap, "sog"), 12.0, 1e-9);
    CHECK_NEAR(json_num(snap, "roll"), 0.5, 1e-9);           /* pure_ins overrides euler */
    CHECK_NEAR(json_num(snap, "heading"), 180.0, 1e-9);
    topics = mt_json_object_get(snap, "topics");
    CHECK(topics != NULL && topics->type == MT_JSON_OBJECT && topics->as.object.count == 3U);
    CHECK(mt_json_object_get(topics, "nav_para1") != NULL);
    CHECK(mt_json_object_get(topics, "gps_para") != NULL);
    CHECK(mt_json_object_get(topics, "pure_ins") != NULL);
    mt_json_free(snap);

    /* malformed */
    feed_imu(&r, "[1,2,3]");
    feed_imu(&r, "{\"broken\":");

    mt_imu_get_stats(&r, &st);
    CHECK(st.rx_count == 5U);
    CHECK(st.accepted_count == 3U);
    CHECK(st.parse_errors == 2U);
    CHECK(st.last_error[0] != '\0');

    {
        double now = mt_now_ms();
        CHECK(mt_imu_is_fresh(&r, 0, false, 0.0));
        CHECK(mt_imu_is_fresh(&r, 200, true, now + 100.0));
        CHECK(!mt_imu_is_fresh(&r, 200, true, now + 400.0));
        CHECK(!mt_imu_is_fresh(&r, 0, true, now + MT_DEFAULT_DIAG_STALENESS_MS + 500.0));
    }
    sleep_ms(80U);
    CHECK(!mt_imu_is_fresh(&r, 40, false, 0.0));             /* true -> false in real time */
    mt_imu_dispose(&r);
}

/* ---- drive ---------------------------------------------------------------- */

static void test_drive(void)
{
    DriveMulticastTelemetryReceiver r;
    TelemetrySnapshot s;
    DriveAxisStateSnapshot pan, tilt;
    MtReceiverStats st;
    unsigned char buf[4096];
    size_t n;
    char *json;

    CHECK(mt_drive_init(&r, T_GROUP, 0, 1, 2, "") == 0);
    CHECK(!mt_drive_is_fresh(&r, 0, false, 0.0));

    /* unsegmented: angle_feedback is centi-degrees */
    feed_drive(&r, "{\"type\":\"continuous\",\"axis\":2,\"angle_feedback\":12345}");
    mt_drive_get_snapshot(&r, &s);
    CHECK_NEAR(s.pan_deg, 123.45, 1e-9);
    CHECK(s.updated_ms > 0.0);
    /* axis as string, pos_mm fallback, inside "body", via transport header */
    n = build_transport(buf, sizeof(buf),
        "{\"type\":\"continuous\",\"body\":{\"axis\":\"TILT\",\"pos_mm\":-7.5}}");
    mt_drive_process_datagram(&r, buf, n);
    mt_drive_get_snapshot(&r, &s);
    CHECK_NEAR(s.tilt_deg, -7.5, 1e-9);
    CHECK_NEAR(s.pan_deg, 123.45, 1e-9);

    /* v2 segmented bundle (3 segments) for pan via UMC */
    n = build_umc(buf, sizeof(buf), "lcu/continuous",
        "{\"type\":\"continuous\",\"axis\":2,\"segment\":\"command_meta\",\"feedback_sequence\":10,"
        "\"segment_index\":1,\"segment_count\":3,\"schema_version\":2,\"cmd\":1}");
    mt_drive_process_datagram(&r, buf, n);
    feed_drive(&r, "{\"type\":\"continuous\",\"axis\":2,\"segment\":\"state\",\"feedback_sequence\":10,"
                   "\"segment_index\":2,\"segment_count\":3,\"schema_version\":2,\"angle_feedback\":5000}");
    mt_drive_get_snapshot(&r, &s);
    CHECK_NEAR(s.pan_deg, 123.45, 1e-9);                      /* incomplete bundle: no update */
    feed_drive(&r, "{\"type\":\"continuous\",\"axis\":2,\"segment\":\"sample\",\"feedback_sequence\":10,"
                   "\"segment_index\":3,\"segment_count\":3,\"schema_version\":2,\"angle_feedback\":-4500,"
                   "\"feedback_sample_wallclock_us\":1}");
    mt_drive_get_snapshot(&r, &s);
    CHECK_NEAR(s.pan_deg, -45.0, 1e-9);                       /* later segment wins in merge */

    /* v3 (2 segments, schema inferred from segment_count) for tilt */
    feed_drive(&r, "{\"type\":\"continuous\",\"axis\":1,\"segment\":\"meta\",\"feedback_sequence\":5,"
                   "\"segment_index\":1,\"segment_count\":2}");
    mt_drive_get_snapshot(&r, &s);
    CHECK_NEAR(s.tilt_deg, -7.5, 1e-9);
    feed_drive(&r, "{\"type\":\"continuous\",\"axis\":1,\"segment\":\"sample_state\",\"feedback_sequence\":5,"
                   "\"segment_index\":2,\"segment_count\":2,\"angle_feedback\":250}");
    mt_drive_get_snapshot(&r, &s);
    CHECK_NEAR(s.tilt_deg, 2.5, 1e-9);

    /* ignored: wrong type, unknown axis, inconsistent segment metadata */
    feed_drive(&r, "{\"type\":\"command\",\"axis\":2,\"angle_feedback\":1}");
    feed_drive(&r, "{\"type\":\"continuous\",\"axis\":7,\"angle_feedback\":1}");
    feed_drive(&r, "{\"type\":\"continuous\",\"axis\":2,\"segment\":\"sample\",\"feedback_sequence\":11,"
                   "\"segment_index\":4,\"segment_count\":3,\"angle_feedback\":1}");
    /* malformed */
    feed_drive(&r, "{\"type\":\"continuous\",\"axis\":2,\"angle_feedback\":}");

    mt_drive_get_snapshot(&r, &s);
    CHECK_NEAR(s.pan_deg, -45.0, 1e-9);
    CHECK_NEAR(s.tilt_deg, 2.5, 1e-9);
    mt_drive_get_axis_states(&r, &pan, &tilt);
    CHECK_NEAR(pan.target_deg, -45.0, 1e-9);
    CHECK_NEAR(tilt.target_deg, 2.5, 1e-9);
    CHECK(pan.last_update_ms > 0.0 && tilt.last_update_ms > 0.0);
    json = mt_drive_axis_state_as_json(&pan);
    CHECK(json != NULL && strstr(json, "\"target_deg\":-45") != NULL);
    free(json);

    mt_drive_get_stats(&r, &st);
    CHECK(st.rx_count == 11U);
    CHECK(st.accepted_count == 4U);
    CHECK(st.ignored_count == 6U);   /* 3 incomplete-bundle segments + 3 not applicable */
    CHECK(st.parse_errors == 1U);

    {
        double now = mt_now_ms();
        CHECK(mt_drive_is_fresh(&r, 0, false, 0.0));
        CHECK(!mt_drive_is_fresh(&r, 100, true, now + 1000.0));
        CHECK(mt_updated_ms_is_fresh(tilt.last_update_ms, 100, true, tilt.last_update_ms + 50.0));
    }
    sleep_ms(80U);
    CHECK(!mt_drive_is_fresh(&r, 40, false, 0.0));
    mt_drive_dispose(&r);
}

/* ---- concurrency ---------------------------------------------------------- */

typedef struct {
    CameraMulticastTelemetryReceiver *cam;
    ImuMulticastReceiver *imu;
    DriveMulticastTelemetryReceiver *drive;
    atomic_bool *stop;
    atomic_int *ready;
    long iterations;
    int bad;
} ReaderCtx;

static void *reader_main(void *arg)
{
    ReaderCtx *c = (ReaderCtx *)arg;
    while (!atomic_load(c->stop)) {
        TrackerTelemetrySnapshot ts;
        TelemetrySnapshot ds;
        DriveAxisStateSnapshot pan, tilt;
        MtReceiverStats st;
        MtJson *j;
        double up;
        mt_camera_get_snapshot(c->cam, &ts);
        if (ts.tracker_bb_w != 0 && ts.tracker_bb_w != 40) ++c->bad;
        mt_tracker_snapshot_free(&ts);
        (void)mt_camera_is_fresh(c->cam, 0, false, 0.0);
        mt_camera_get_stats(c->cam, &st);
        if (st.accepted_count > st.rx_count) ++c->bad;
        j = mt_imu_get_snapshot_ex(c->imu, &up);
        if (j == NULL) ++c->bad;
        mt_json_free(j);
        (void)mt_imu_is_fresh(c->imu, 0, false, 0.0);
        mt_imu_get_stats(c->imu, &st);
        mt_drive_get_snapshot(c->drive, &ds);
        mt_drive_get_axis_states(c->drive, &pan, &tilt);
        (void)mt_drive_is_fresh(c->drive, 0, false, 0.0);
        mt_drive_get_stats(c->drive, &st);
        if (st.accepted_count > st.rx_count) ++c->bad;
        if (c->iterations++ == 0) atomic_fetch_add(c->ready, 1);
    }
    return NULL;
}

static void test_concurrency(void)
{
    enum { READERS = 3, ROUNDS = 1500 };
    CameraMulticastTelemetryReceiver cam;
    ImuMulticastReceiver imu;
    DriveMulticastTelemetryReceiver drive;
    pthread_t th[READERS];
    ReaderCtx ctx[READERS];
    atomic_bool stop;
    atomic_int ready;
    MtReceiverStats st;
    int i;
    char buf[256];

    CHECK(mt_camera_init(&cam, T_GROUP, 0, 1000, "", true, NULL, NULL) == 0);
    CHECK(mt_imu_init(&imu, T_GROUP, 0, "") == 0);
    CHECK(mt_drive_init(&drive, T_GROUP, 0, 1, 2, "") == 0);
    /* receive threads also running (idle sockets) to exercise start/stop with readers */
    CHECK(mt_camera_start(&cam) == 0);
    CHECK(mt_imu_start(&imu) == 0);
    CHECK(mt_drive_start(&drive) == 0);
    atomic_init(&stop, false);
    atomic_init(&ready, 0);
    for (i = 0; i < READERS; ++i) {
        ctx[i].cam = &cam; ctx[i].imu = &imu; ctx[i].drive = &drive;
        ctx[i].stop = &stop; ctx[i].ready = &ready; ctx[i].iterations = 0; ctx[i].bad = 0;
        CHECK(pthread_create(&th[i], NULL, reader_main, &ctx[i]) == 0);
    }
    while (atomic_load(&ready) < READERS) sleep_ms(1U);   /* all readers active before writing */
    for (i = 0; i < ROUNDS; ++i) {
        feed_cam(&cam, CAM_JSON);
        (void)snprintf(buf, sizeof(buf), "{\"topic\":\"nav_para1\",\"euler_deg\":[%d,0,0]}", i);
        feed_imu(&imu, buf);
        (void)snprintf(buf, sizeof(buf),
            "{\"type\":\"continuous\",\"axis\":2,\"segment\":\"sample_state\",\"feedback_sequence\":%d,"
            "\"segment_index\":%d,\"segment_count\":2,\"angle_feedback\":%d}", i, 1 + (i % 2), i);
        feed_drive(&drive, buf);
        if (i % 100 == 0) feed_cam(&cam, "garbage");
    }
    atomic_store(&stop, true);
    for (i = 0; i < READERS; ++i) {
        (void)pthread_join(th[i], NULL);
        CHECK(ctx[i].bad == 0);
        CHECK(ctx[i].iterations > 0);
    }
    mt_camera_get_stats(&cam, &st);
    CHECK(st.rx_count == (uint64_t)ROUNDS + ROUNDS / 100);
    CHECK(st.accepted_count == (uint64_t)ROUNDS);
    CHECK(st.parse_errors == (uint64_t)ROUNDS / 100);
    CHECK(st.running && st.socket_ok);
    mt_imu_get_stats(&imu, &st);
    CHECK(st.rx_count == (uint64_t)ROUNDS && st.accepted_count == (uint64_t)ROUNDS);
    mt_drive_get_stats(&drive, &st);
    CHECK(st.rx_count == (uint64_t)ROUNDS && st.accepted_count == (uint64_t)ROUNDS);
    printf("concurrency: reader iterations %ld/%ld/%ld\n",
           ctx[0].iterations, ctx[1].iterations, ctx[2].iterations);
    mt_camera_dispose(&cam);
    mt_imu_dispose(&imu);
    mt_drive_dispose(&drive);
}

/* ---- lifecycle ------------------------------------------------------------ */

static void test_lifecycle(void)
{
    enum { CYCLES = 25 };
    int i;
    double worst_stop = 0.0;
    MtReceiverStats st;

    for (i = 0; i < CYCLES; ++i) {
        CameraMulticastTelemetryReceiver cam;
        ImuMulticastReceiver imu;
        DriveMulticastTelemetryReceiver drive;
        double t0, dt;
        CHECK(mt_camera_init(&cam, T_GROUP, 0, 300, "", true, NULL, NULL) == 0);
        CHECK(mt_imu_init(&imu, T_GROUP, 0, "") == 0);
        CHECK(mt_drive_init(&drive, T_GROUP, 0, 1, 2, "") == 0);
        CHECK(mt_camera_start(&cam) == 0);
        CHECK(mt_camera_start(&cam) == 0);                  /* second start: no-op */
        CHECK(mt_imu_start(&imu) == 0);
        CHECK(mt_drive_start(&drive) == 0);
        if (i % 5 == 0) sleep_ms(20U);
        feed_cam(&cam, CAM_JSON);
        t0 = mono_ms(); mt_camera_stop(&cam); dt = mono_ms() - t0;
        if (dt > worst_stop) worst_stop = dt;
        t0 = mono_ms(); mt_imu_stop(&imu); dt = mono_ms() - t0;
        if (dt > worst_stop) worst_stop = dt;
        t0 = mono_ms(); mt_drive_stop(&drive); dt = mono_ms() - t0;
        if (dt > worst_stop) worst_stop = dt;
        mt_camera_get_stats(&cam, &st);
        CHECK(!st.running && !st.socket_ok);
        CHECK(cam.base.socket_fd == MT_INVALID_SOCKET && !cam.base.thread_valid);
        mt_camera_stop(&cam);                               /* idempotent */
        if (i % 3 == 0) {                                   /* restart after stop reopens socket */
            CHECK(mt_camera_start(&cam) == 0);
            mt_camera_get_stats(&cam, &st);
            CHECK(st.running && st.socket_ok);
            CHECK(cam.base.socket_fd != MT_INVALID_SOCKET);
            mt_camera_stop(&cam);
        }
        mt_camera_dispose(&cam);
        mt_camera_dispose(&cam);                            /* dispose twice: no-op */
        mt_camera_stop(&cam);                               /* stop after dispose: no-op */
        mt_imu_dispose(&imu);
        mt_drive_dispose(&drive);
    }
    printf("lifecycle: %d cycles x 3 receivers, worst single stop() = %.1f ms\n", CYCLES, worst_stop);
    CHECK(worst_stop < 600.0);

    /* init failure: invalid group -> -1, reason available, dispose safe */
    {
        CameraMulticastTelemetryReceiver cam;
        ImuMulticastReceiver imu;
        DriveMulticastTelemetryReceiver drive;
        TrackerTelemetrySnapshot ts;
        CHECK(mt_camera_init(&cam, "not-an-address", 0, 300, "", true, NULL, NULL) != 0);
        mt_camera_get_stats(&cam, &st);
        CHECK(!st.socket_ok && !st.running && st.last_error[0] != '\0');
        printf("init failure reason: %s\n", st.last_error);
        CHECK(mt_camera_start(&cam) != 0);
        CHECK(!mt_camera_is_fresh(&cam, 0, false, 0.0));
        mt_camera_get_snapshot(&cam, &ts);
        CHECK(ts.updated_ms == 0.0);
        mt_tracker_snapshot_free(&ts);
        feed_cam(&cam, CAM_JSON);                           /* ignored, no crash */
        mt_camera_stop(&cam);
        mt_camera_dispose(&cam);
        CHECK(mt_imu_init(&imu, "300.1.1.1", 0, "") != 0);
        CHECK(mt_imu_get_snapshot(&imu) == NULL);
        mt_imu_dispose(&imu);
        CHECK(mt_drive_init(&drive, T_GROUP, 70000, 1, 2, "") != 0);
        mt_drive_get_stats(&drive, &st);
        CHECK(strstr(st.last_error, "port") != NULL);
        mt_drive_dispose(&drive);
    }

    /* start failure after a stop: socket cannot be re-created -> -1, no thread, no socket */
    {
        DriveMulticastTelemetryReceiver drive;
        char *saved;
        CHECK(mt_drive_init(&drive, T_GROUP, 0, 1, 2, "") == 0);
        CHECK(mt_drive_start(&drive) == 0);
        mt_drive_stop(&drive);
        saved = drive.base.group_addr;
        drive.base.group_addr = (char *)"bogus-group";       /* white-box: force re-open failure */
        CHECK(mt_drive_start(&drive) != 0);
        CHECK(!drive.base.thread_valid);
        CHECK(drive.base.socket_fd == MT_INVALID_SOCKET);
        mt_drive_get_stats(&drive, &st);
        CHECK(!st.running && !st.socket_ok && st.last_error[0] != '\0');
        drive.base.group_addr = saved;
        CHECK(mt_drive_start(&drive) == 0);                 /* recovers */
        mt_drive_get_stats(&drive, &st);
        CHECK(st.running && st.socket_ok);
        mt_drive_dispose(&drive);
    }

    /* iface given as an interface name that does not exist: falls back, warns */
    {
        ImuMulticastReceiver imu;
        CHECK(mt_imu_init(&imu, T_GROUP, 0, "nosuchif0") == 0);
        mt_imu_get_stats(&imu, &st);
        CHECK(st.socket_ok);
        CHECK(strstr(st.last_error, "warning") != NULL);
        mt_imu_dispose(&imu);
    }
}

/* ---- real UDP multicast over loopback ------------------------------------- */

static int open_sender(const char *iface_ip)
{
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    unsigned char loop = 1, ttl = 1;
    if (fd < 0) return -1;
    (void)setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));
    (void)setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    if (iface_ip != NULL && *iface_ip != '\0') {
        struct in_addr a;
        if (inet_pton(AF_INET, iface_ip, &a) == 1)
            (void)setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &a, sizeof(a));
    }
    return fd;
}

static bool send_to_group(int fd, const char *group, int port, const unsigned char *data, size_t n)
{
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, group, &to.sin_addr) != 1) return false;
    return sendto(fd, data, n, 0, (struct sockaddr *)&to, sizeof(to)) == (ssize_t)n;
}

/* Returns 1 = received, 0 = not received (skip), -1 = setup failure. */
static int loopback_attempt(const char *iface, int port_base)
{
    const char *cam_group = "239.255.77.4", *imu_group = "239.255.77.2", *drv_group = "239.255.77.3";
    int cam_port = port_base, imu_port = port_base + 1, drv_port = port_base + 2;
    CameraMulticastTelemetryReceiver cam;
    ImuMulticastReceiver imu;
    DriveMulticastTelemetryReceiver drive;
    MtReceiverStats cs, is, ds;
    unsigned char buf[2048];
    size_t n;
    int fd, k, result = 0;
    double t0;

    if (mt_camera_init(&cam, cam_group, cam_port, 1000, iface, true, NULL, NULL) != 0) return -1;
    if (mt_imu_init(&imu, imu_group, imu_port, iface) != 0) { mt_camera_dispose(&cam); return -1; }
    if (mt_drive_init(&drive, drv_group, drv_port, 1, 2, iface) != 0) {
        mt_camera_dispose(&cam); mt_imu_dispose(&imu); return -1;
    }
    if (mt_camera_start(&cam) != 0 || mt_imu_start(&imu) != 0 || mt_drive_start(&drive) != 0) {
        mt_camera_dispose(&cam); mt_imu_dispose(&imu); mt_drive_dispose(&drive); return -1;
    }
    fd = open_sender(iface);
    if (fd < 0) { mt_camera_dispose(&cam); mt_imu_dispose(&imu); mt_drive_dispose(&drive); return -1; }

    t0 = mono_ms();
    for (k = 0; k < 15; ++k) {
        n = build_transport(buf, sizeof(buf), CAM_JSON);
        (void)send_to_group(fd, cam_group, cam_port, buf, n);
        n = build_umc(buf, sizeof(buf), "ins/nav_para1", "{\"euler_deg\":[3.0,4.0,5.0]}");
        (void)send_to_group(fd, imu_group, imu_port, buf, n);
        n = strlen("{\"type\":\"continuous\",\"axis\":1,\"angle_feedback\":4200}");
        (void)send_to_group(fd, drv_group, drv_port,
                            (const unsigned char *)"{\"type\":\"continuous\",\"axis\":1,\"angle_feedback\":4200}", n);
        sleep_ms(100U);
        mt_camera_get_stats(&cam, &cs); mt_imu_get_stats(&imu, &is); mt_drive_get_stats(&drive, &ds);
        if (cs.accepted_count > 0U && is.accepted_count > 0U && ds.accepted_count > 0U) { result = 1; break; }
    }
    if (result == 1) {
        TrackerTelemetrySnapshot ts;
        TelemetrySnapshot d;
        MtJson *j;
        mt_camera_get_snapshot(&cam, &ts);
        CHECK(ts.tracker_bb_w == 40 && ts.track_cam_id == 1);
        mt_tracker_snapshot_free(&ts);
        j = mt_imu_get_snapshot(&imu);
        CHECK(j != NULL);
        CHECK_NEAR(json_num(j, "heading"), 5.0, 1e-9);
        mt_json_free(j);
        mt_drive_get_snapshot(&drive, &d);
        CHECK_NEAR(d.tilt_deg, 42.0, 1e-9);
        CHECK(mt_camera_is_fresh(&cam, 0, false, 0.0));
        CHECK(mt_imu_is_fresh(&imu, 0, false, 0.0));
        CHECK(mt_drive_is_fresh(&drive, 0, false, 0.0));
        printf("loopback multicast (iface \"%s\"): received after %.0f ms; rx cam/imu/drive = %llu/%llu/%llu\n",
               iface, mono_ms() - t0, (unsigned long long)cs.rx_count,
               (unsigned long long)is.rx_count, (unsigned long long)ds.rx_count);
    } else {
        printf("loopback multicast (iface \"%s\"): cam/imu/drive accepted = %llu/%llu/%llu\n", iface,
               (unsigned long long)cs.accepted_count, (unsigned long long)is.accepted_count,
               (unsigned long long)ds.accepted_count);
    }
    close(fd);
    t0 = mono_ms();
    mt_camera_stop(&cam); mt_imu_stop(&imu); mt_drive_stop(&drive);
    CHECK(mono_ms() - t0 < 1000.0);
    mt_camera_dispose(&cam); mt_imu_dispose(&imu); mt_drive_dispose(&drive);
    return result;
}

static void test_loopback_multicast(void)
{
    int port_base = 46000 + (int)(getpid() % 1000) * 3;
    int r = loopback_attempt("127.0.0.1", port_base);
    if (r != 1) r = loopback_attempt("", port_base);
    if (r == 1) printf("loopback multicast: PASS\n");
    else printf("SKIP: multicast loopback not available in this environment (result %d)\n", r);
}

int main(void)
{
    test_camera_parsing();
    test_camera_staleness();
    test_imu();
    test_drive();
    test_concurrency();
    test_lifecycle();
    test_loopback_multicast();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) printf("ALL TESTS PASSED\n");
    return g_failures == 0 ? 0 : 1;
}
