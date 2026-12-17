/*
 * Standalone tests for src/adsb_tracker.c.
 * gcc -std=c11 -Wall -Wextra -pthread -Iinclude -D_DEFAULT_SOURCE \
 *     -D_POSIX_C_SOURCE=200809L tests/test_adsb_tracker.c src/adsb_tracker.c \
 *     -lm -o /tmp/test_adsb
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "adsb_tracker.h"

#include <arpa/inet.h>
#include <math.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                        \
    do                                                                     \
    {                                                                      \
        ++g_checks;                                                        \
        if (!(cond))                                                       \
        {                                                                  \
            ++g_failures;                                                  \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,         \
                    __LINE__, #cond);                                      \
        }                                                                  \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                              \
    do                                                                     \
    {                                                                      \
        double check_a_ = (a), check_b_ = (b);                             \
        ++g_checks;                                                        \
        if (!(fabs(check_a_ - check_b_) <= (tol)))                         \
        {                                                                  \
            ++g_failures;                                                  \
            fprintf(stderr, "%s:%d: CHECK_NEAR failed: %s=%.9f %s=%.9f\n", \
                    __FILE__, __LINE__, #a, check_a_, #b, check_b_);       \
        }                                                                  \
    } while (0)

#define PI 3.14159265358979323846
#define HDR "1,1,%s,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000"

/* MSG,<type>,1,1,<hex>,1,<dates> + tail (tail = fields 10..21 each with a
 * leading comma). */
static const char *sbs(char *buffer, size_t capacity, int type,
                       const char *hex, const char *tail)
{
    char head[160];
    size_t commas = 0U;
    const char *p;
    (void)snprintf(head, sizeof(head), "MSG,%d," HDR, type, hex);
    (void)snprintf(buffer, capacity, "%s%s", head, tail);
    for (p = buffer; *p != '\0'; ++p)
        if (*p == ',')
            ++commas;
    if (commas != 21U)
    {
        fprintf(stderr, "bad test line (%zu commas): %s\n", commas, buffer);
        ++g_failures;
    }
    return buffer;
}

/* Realistic dump1090 BaseStation tails (fields 10..21). */
#define TAIL_MSG1 ",RYR1234 ,,,,,,,,0,0,0,0"
#define TAIL_MSG3 ",,35000,,,53.1234,-6.1234,,,0,0,0,0"
#define TAIL_MSG4 ",,,450,270,,,-64,,0,0,0,0"
#define TAIL_MSG5 ",,35025,,,,,,,0,,0,0"
#define TAIL_MSG6 ",,,,,,,,7700,0,0,0,0"
#define TAIL_MSG7 ",,34975,,,,,,,,,,0"
#define TAIL_MSG8 ",,,,,,,,,,,,1"

static const AdsbAircraft *find(const AdsbSnapshot *s, const char *hex)
{
    size_t i;
    for (i = 0U; i < s->aircraft_count; ++i)
        if (strcmp(s->aircraft[i].hex, hex) == 0)
            return &s->aircraft[i];
    return NULL;
}

static const AdsbAircraft *find_row(const AdsbTrackerModule *t,
                                    const char *hex)
{
    size_t i;
    for (i = 0U; i < t->aircraft_count; ++i)
        if (strcmp(t->aircraft[i].hex, hex) == 0)
            return &t->aircraft[i];
    return NULL;
}

/* ------------------------------------------------------------------ */

static void test_parse_and_merge(void)
{
    AdsbTrackerModule t;
    AdsbSnapshot s;
    char line[512];
    const AdsbAircraft *a;
    const double t0 = 1000.0;
    CHECK(AdsbTrackerModule_init_default(&t));

    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 1, "4ca2d6", TAIL_MSG1), true, t0));
    a = find_row(&t, "4CA2D6");
    CHECK(a != NULL);
    if (a != NULL)
    {
        CHECK(a->callsign != NULL && strcmp(a->callsign, "RYR1234") == 0);
        CHECK(!a->alt_ft.present && !a->lat.present && !a->in_range);
        CHECK(a->has_on_ground && !a->on_ground);
        CHECK(strcmp(a->last_subtype, "1") == 0);
        CHECK(a->last_update == t0);
    }
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "4CA2D6", TAIL_MSG3), true, t0 + 1));
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 4, "4CA2D6", TAIL_MSG4), true, t0 + 2));
    a = find_row(&t, "4CA2D6");
    CHECK(a != NULL);
    if (a != NULL)
    {
        CHECK(a->alt_ft.present && a->alt_ft.value == 35000.0);
        CHECK(a->lat.present && a->lat.value == 53.1234);
        CHECK(a->lon.present && a->lon.value == -6.1234);
        CHECK(a->gs_kt.present && a->gs_kt.value == 450.0);
        CHECK(a->track_deg.present && a->track_deg.value == 270.0);
        CHECK(a->vrate_fpm.present && a->vrate_fpm.value == -64.0);
        CHECK(a->callsign != NULL && strcmp(a->callsign, "RYR1234") == 0);
        CHECK(a->squawk == NULL);
        CHECK(!a->has_geometry); /* no own position */
    }
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 5, "4CA2D6", TAIL_MSG5), true, t0 + 3));
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 6, "4CA2D6", TAIL_MSG6), true, t0 + 4));
    a = find_row(&t, "4CA2D6");
    CHECK(a != NULL && a->alt_ft.value == 35025.0);
    CHECK(a != NULL && a->squawk != NULL && strcmp(a->squawk, "7700") == 0);
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 7, "4CA2D6", TAIL_MSG7), true, t0 + 5));
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 8, "4CA2D6", TAIL_MSG8), true, t0 + 6));
    a = find_row(&t, "4CA2D6");
    CHECK(a != NULL);
    if (a != NULL)
    {
        CHECK(a->alt_ft.value == 34975.0);          /* MSG,7 */
        CHECK(a->gs_kt.value == 450.0);             /* kept from MSG,4 */
        CHECK(a->lat.value == 53.1234);             /* kept from MSG,3 */
        CHECK(strcmp(a->squawk, "7700") == 0);      /* kept from MSG,6 */
        CHECK(strcmp(a->callsign, "RYR1234") == 0); /* kept from MSG,1 */
        CHECK(a->has_on_ground && a->on_ground);    /* MSG,8 field 21 = 1 */
        CHECK(strcmp(a->last_subtype, "8") == 0);
        CHECK(a->last_update == t0 + 6);
    }
    CHECK(t.aircraft_count == 1U);
    CHECK(t.lines_parsed == 7U && t.lines_rejected == 0U);

    /* Numeric garbage in fields: line accepted, values ignored (None). */
    CHECK(AdsbTrackerModule_ingest_line(
        &t, "MSG,3,1,1,ABC123,1,d,t,d,t,,abc,,,xx,1_0.5,,,0,0,0,2", true, t0));
    a = find_row(&t, "ABC123");
    CHECK(a != NULL && !a->alt_ft.present && !a->lat.present);
    CHECK(a != NULL && a->lon.present && a->lon.value == 10.5);
    CHECK(a != NULL && !a->has_on_ground); /* "2" not in {"0","1"} */

    /* Short MSG (>= 5 parts) still accepted, like Python. */
    CHECK(AdsbTrackerModule_ingest_line(&t, "MSG,8,1,1,7C6B2D", true, t0));
    CHECK(find_row(&t, "7C6B2D") != NULL);

    /* Python-list payload (ast.literal_eval branch of _coerce_parts). */
    CHECK(AdsbTrackerModule_ingest_line(
        &t,
        "['MSG', '3', '1', '1', '4ca2d7', '1', '', '', '', '', 'TEST1', "
        "12000, None, None, 53.5, -6.5, None, '1200', 0, 0, 0, 0]",
        true, t0));
    a = find_row(&t, "4CA2D7");
    CHECK(a != NULL);
    if (a != NULL)
    {
        CHECK(a->callsign != NULL && strcmp(a->callsign, "TEST1") == 0);
        CHECK(a->alt_ft.present && a->alt_ft.value == 12000.0);
        CHECK(a->lat.value == 53.5 && a->lon.value == -6.5);
        CHECK(a->squawk != NULL && strcmp(a->squawk, "1200") == 0);
        CHECK(a->has_on_ground && !a->on_ground);
    }
    /* float 0.0 -> str "0.0" is not in {"0","1"} (Python semantics) */
    CHECK(AdsbTrackerModule_ingest_line(
        &t, "['MSG','3','1','1','4ca2d8','1','','','','','',1.50,None,None,"
            "None,None,None,None,0,0,0,0.0]",
        true, t0));
    a = find_row(&t, "4CA2D8");
    CHECK(a != NULL && a->alt_ft.value == 1.5 && !a->has_on_ground);

    /* Malformed / non-MSG lines are rejected and counted. */
    {
        static const char *const bad[] = {
            "", "   ", "garbage", "MSG,3,1,1", "MSX,3,1,1,ABC",
            "msg,3,1,1,ABC", "MSG,3,1,1,,1,x", "[MSG",
            "STA,,5,179,400AE7,10103,2008/11/28,14:58:51.153,2008/11/28,"
            "14:58:51.153,RM",
            "AIR,,333,1,4CA2D6,1,2024/01/01,12:00:00.000,2024/01/01,"
            "12:00:00.000", "['MSG', 'x']", ",,,,,,,,,,,,,,,,,,,,,"};
        size_t i;
        uint64_t before = t.lines_rejected;
        size_t count_before = t.aircraft_count;
        for (i = 0U; i < sizeof(bad) / sizeof(bad[0]); ++i)
            CHECK(!AdsbTrackerModule_ingest_line(&t, bad[i], true, t0));
        CHECK(t.lines_rejected == before + sizeof(bad) / sizeof(bad[0]));
        CHECK(t.aircraft_count == count_before);
    }

    /* Datagram: several lines, CRLF, blank lines, invalid UTF-8 bytes. */
    {
        char dgram[2048];
        char l1[512], l2[512];
        size_t accepted;
        uint64_t rej = t.lines_rejected;
        (void)snprintf(dgram, sizeof(dgram), "\xff%s\r\n\r\n%s\r\nnot,sbs\r\n",
                       sbs(l1, sizeof(l1), 3, "AAAAA1", TAIL_MSG3),
                       sbs(l2, sizeof(l2), 4, "AAAAA2", TAIL_MSG4));
        accepted = AdsbTrackerModule_ingest_datagram(&t, dgram, strlen(dgram),
                                                     true, t0 + 6);
        CHECK(accepted == 2U);
        CHECK(t.lines_rejected == rej + 1U);
        CHECK(find_row(&t, "AAAAA1") != NULL && find_row(&t, "AAAAA2") != NULL);
        CHECK(t.datagrams_received == 1U);
        CHECK(AdsbTrackerModule_ingest_datagram(&t, " \r\n", 3U, true, t0) ==
              0U);
        CHECK(t.datagrams_received == 1U); /* blank datagram not counted */
    }

    /* No own position: records listed in snapshot but range unavailable. */
    CHECK(AdsbTrackerModule_get_snapshot_at(&t, true, t0 + 6, &s));
    CHECK(s.aircraft_count == t.aircraft_count);
    CHECK(s.listed_count == 0U);
    a = find(&s, "4CA2D6");
    CHECK(a != NULL && !a->range_available && !a->listed && a->slot == -1);
    CHECK(a != NULL && a->callsign != NULL && a->callsign != t.aircraft[0].callsign);
    AdsbSnapshot_destroy(&s);
    CHECK(s.aircraft == NULL && s.aircraft_count == 0U);
    AdsbTrackerModule_destroy(&t);
    AdsbTrackerModule_destroy(&t); /* idempotent */
}

static void test_expiry(void)
{
    AdsbTrackerModule t;
    char line[512];
    const double t0 = 5000.0;
    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 5.0, 20.0));
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "400AE7", TAIL_MSG3), true, t0));
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "400AE8", TAIL_MSG3), true, t0 + 3.0));
    AdsbTrackerModule_purge_stale(&t, true, t0 + 4.9);
    CHECK(t.aircraft_count == 2U);
    AdsbTrackerModule_purge_stale(&t, true, t0 + 5.0); /* strict > */
    CHECK(t.aircraft_count == 2U);
    AdsbTrackerModule_purge_stale(&t, true, t0 + 5.1);
    CHECK(t.aircraft_count == 1U && find_row(&t, "400AE8") != NULL);
    AdsbTrackerModule_purge_stale(&t, true, t0 + 8.1);
    CHECK(t.aircraft_count == 0U);
    AdsbTrackerModule_destroy(&t);

    /* max_track_age clamped to >= 1.0 like Python */
    CHECK(AdsbTrackerModule_init(&t, NULL, 0, 0.2, 0.0));
    CHECK(t.max_track_age_sec == 1.0 && t.max_radius_km == 0.1);
    CHECK(strcmp(t.udp_host, "0.0.0.0") == 0);
    AdsbTrackerModule_destroy(&t);
}

static void test_radius_and_slots(void)
{
    AdsbTrackerModule t;
    AdsbSnapshot s;
    char line[512];
    const AdsbAircraft *a;
    const double t0 = 100.0;
    int i;
    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 15.0, 20.0));
    AdsbTrackerModule_set_own_gps(&t, true, 53.0, true, -6.0, true, 50.0,
                                  true, 90.0);
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "AAAAAA", ",,3000,,,53.05,-6.0,,,0,0,0,0"),
        true, t0));
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "BBBBBB", ",,3000,,,53.5,-6.0,,,0,0,0,0"),
        true, t0));
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 1, "CCCCCC", TAIL_MSG1), true, t0));
    CHECK(AdsbTrackerModule_get_snapshot_at(&t, true, t0, &s));
    CHECK(s.aircraft_count == 3U && s.listed_count == 1U);
    CHECK(s.has_own_lat && s.own_lat == 53.0 && s.own_course_deg == 90.0);
    CHECK(s.aircraft_count == 3U && strcmp(s.aircraft[0].hex, "AAAAAA") == 0);
    a = find(&s, "AAAAAA");
    CHECK(a != NULL && a->listed && a->in_range && a->range_available);
    CHECK(a != NULL && a->slot == 0);
    CHECK(a != NULL && a->range_km > 5.0 && a->range_km < 6.0);
    CHECK(a != NULL && (a->bearing_deg < 0.01 || a->bearing_deg > 359.99));
    a = find(&s, "BBBBBB");
    CHECK(a != NULL && !a->listed && !a->in_range && a->range_available);
    CHECK(a != NULL && a->range_km > 50.0 && a->slot == -1);
    a = find(&s, "CCCCCC");
    CHECK(a != NULL && !a->listed && !a->has_geometry && !a->range_available);
    CHECK(strcmp(s.aircraft[2].hex, "CCCCCC") == 0); /* no range: last */
    AdsbSnapshot_destroy(&s);

    /* Clearing own GPS: range flagged unavailable. */
    AdsbTrackerModule_set_own_gps(&t, false, 0, false, 0, false, 0, false, 0);
    CHECK(AdsbTrackerModule_get_snapshot_at(&t, true, t0 + 0.1, &s));
    a = find(&s, "AAAAAA");
    CHECK(a != NULL && !a->range_available && !s.has_own_lat);
    AdsbSnapshot_destroy(&s);
    AdsbTrackerModule_destroy(&t);

    /* 12 aircraft in range, farthest first: nearest 10 keep slots 0..9. */
    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 15.0, 50.0));
    AdsbTrackerModule_set_own_gps(&t, true, 53.0, true, -6.0, false, 0,
                                  false, 0);
    for (i = 12; i >= 1; --i)
    {
        char hex[16];
        char tail[96];
        (void)snprintf(hex, sizeof(hex), "F%05d", i);
        (void)snprintf(tail, sizeof(tail), ",,1000,,,%.4f,-6.0,,,0,0,0,0",
                       53.0 + 0.01 * i);
        CHECK(AdsbTrackerModule_ingest_line(
            &t, sbs(line, sizeof(line), 3, hex, tail), true, t0));
    }
    {
        int used[ADSB_SLOT_COUNT] = {0};
        size_t k;
        size_t with_slot = 0U;
        for (k = 0U; k < t.aircraft_count; ++k)
        {
            int slot = t.aircraft[k].slot;
            if (slot >= 0)
            {
                ++with_slot;
                CHECK(slot < (int)ADSB_SLOT_COUNT && used[slot] == 0);
                if (slot < (int)ADSB_SLOT_COUNT)
                    used[slot] = 1;
            }
        }
        CHECK(with_slot == 10U);
        CHECK(find_row(&t, "F00012")->slot == -1);
        CHECK(find_row(&t, "F00011")->slot == -1);
        CHECK(find_row(&t, "F00001")->slot >= 0);
        CHECK(find_row(&t, "F00010")->slot >= 0);
        /* F00012 and F00011 initially took slots 0 and 1, then released. */
        CHECK(find_row(&t, "F00010")->slot == 2);
        CHECK(find_row(&t, "F00002")->slot == 0);
        CHECK(find_row(&t, "F00001")->slot == 1);
    }
    AdsbTrackerModule_destroy(&t);
}

static void test_altitude_shim_and_geometry(void)
{
    AdsbTrackerModule t;
    AdsbSnapshot s;
    char line[512];
    const AdsbAircraft *a;
    const double t0 = 200.0;
    /* hand-computed from Python _baro_to_geo_height_m */
    /* 35000 + (1020-1013.25)*27 + 50 = 35232.25 ft -> 10738.7898 m + 10 */
    CHECK_NEAR(AdsbTracker_baro_to_geo_height_m(35000, 1020, 50, 10, -2000,
                                                60000),
               10748.7898, 1e-9);
    CHECK_NEAR(AdsbTracker_baro_to_geo_height_m(70000, 1013.25, 0, 0, -2000,
                                                60000),
               18288.0, 1e-9);
    CHECK_NEAR(AdsbTracker_baro_to_geo_height_m(-5000, 1013.25, 0, 0, -2000,
                                                60000),
               -609.6, 1e-9);
    CHECK_NEAR(AdsbTracker_baro_to_geo_height_m(10000, 1000.0, -100, -3,
                                                -2000, 60000),
               /* 10000 - 357.75 - 100 = 9542.25 ft */
               9542.25 * 0.3048 - 3.0, 1e-9);

    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 15.0, 20.0));
    AdsbTrackerModule_configure_altitude_shim(&t, true, true, true, 1020.0,
                                              true, 50.0, true, 10.0, true,
                                              60000.0, -2000.0);
    CHECK(t.altitude_shim.clamp_ft_min == -2000.0 &&
          t.altitude_shim.clamp_ft_max == 60000.0);
    AdsbTrackerModule_set_own_gps(&t, true, 53.0, true, -6.0, true, 0.0,
                                  false, 0);
    /* Aircraft directly overhead: up = target_h - own_h = 10748.7898 - 10 */
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "0A0A0A", ",,35000,,,53.0,-6.0,,,0,0,0,0"),
        true, t0));
    CHECK(AdsbTrackerModule_get_snapshot_at(&t, true, t0, &s));
    a = find(&s, "0A0A0A");
    CHECK(a != NULL && a->listed);
    if (a != NULL)
    {
        CHECK_NEAR(a->up_m, 10738.7898, 1e-4);
        CHECK_NEAR(a->range_km, 10.7387898, 1e-7);
        CHECK_NEAR(a->tilt_deg, 90.0, 1e-6);
        CHECK_NEAR(a->east_m, 0.0, 1e-4);
    }
    AdsbSnapshot_destroy(&s);

    /* Shim disabled: alt_ft*0.3048 (no geoid), own_h includes geoid. */
    AdsbTrackerModule_configure_altitude_shim(&t, true, false, false, 0,
                                              false, 0, false, 0, false, 0, 0);
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "0B0B0B", ",,35000,,,53.0,-6.0,,,0,0,0,0"),
        true, t0));
    CHECK_NEAR(find_row(&t, "0B0B0B")->up_m, 35000 * 0.3048 - 10.0, 1e-4);
    AdsbTrackerModule_destroy(&t);

    /* Spherical mode: haversine range, great-circle bearing. */
    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 15.0, 20.0));
    AdsbTrackerModule_set_geometry_mode(&t, "  spherical");
    CHECK(t.geometry_mode == ADSB_GEOMETRY_SPHERICAL);
    AdsbTrackerModule_set_own_gps(&t, true, 53.0, true, -6.0, false, 0,
                                  false, 0);
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "0C0C0C", ",,,,,53.1,-6.0,,,0,0,0,0"),
        true, t0));
    a = find_row(&t, "0C0C0C");
    CHECK(a != NULL);
    if (a != NULL)
    {
        CHECK_NEAR(a->range_km, 6371.0088 * 0.1 * PI / 180.0, 1e-9);
        CHECK(a->bearing_deg < 1e-9 || a->bearing_deg > 360.0 - 1e-9);
        CHECK(a->tilt_deg == 0.0 && a->up_m == 0.0); /* no altitude */
        CHECK(a->in_range);
    }
    AdsbTrackerModule_set_geometry_mode(&t, "ECEF");
    CHECK(t.geometry_mode == ADSB_GEOMETRY_ECEF);
    AdsbTrackerModule_destroy(&t);
}

static void test_motion_prediction_smoothing(void)
{
    AdsbTrackerModule t;
    AdsbSnapshot s;
    char line[512];
    const AdsbAircraft *row;
    const AdsbAircraft *a;
    const double t0 = 300.0;
    double e0, n0, ve;
    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 15.0, 20.0));
    AdsbTrackerModule_set_own_gps(&t, true, 53.0, true, -6.0, false, 0,
                                  false, 0);
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 4, "4D2023", ",,,450,90,,,-64,,0,0,0,0"),
        true, t0));
    CHECK(AdsbTrackerModule_ingest_line(
        &t, sbs(line, sizeof(line), 3, "4D2023", ",,10000,,,53.02,-6.02,,,0,0,0,0"),
        true, t0));
    row = find_row(&t, "4D2023");
    CHECK(row != NULL && row->has_geometry);
    if (row == NULL)
    {
        AdsbTrackerModule_destroy(&t);
        return;
    }
    /* First geometry: velocity = track velocity, no EMA. */
    ve = 450.0 * 0.514444;
    CHECK_NEAR(row->vel_east_mps, ve, 1e-9);
    CHECK_NEAR(row->vel_north_mps, 0.0, 1e-9);
    CHECK_NEAR(row->vel_up_mps, -64.0 * 0.00508, 1e-12);
    e0 = row->east_smooth_m;
    n0 = row->north_smooth_m;

    /* Snapshot 0.5 s later: first display = prediction, dt = 0.5. */
    CHECK(AdsbTrackerModule_get_snapshot_at(&t, true, t0 + 0.5, &s));
    a = find(&s, "4D2023");
    CHECK(a != NULL && a->listed);
    if (a != NULL)
    {
        CHECK_NEAR(a->east_m, e0 + ve * 0.5, 1e-6);
        CHECK_NEAR(a->prediction_age_sec, 0.5, 1e-12);
        CHECK(!a->stale);
    }
    AdsbSnapshot_destroy(&s);
    /* 1.0 s: target = e0 + ve*1.0 (hold 1.0); blend 1-exp(-0.5/0.35). */
    CHECK(AdsbTrackerModule_get_snapshot_at(&t, true, t0 + 1.0, &s));
    a = find(&s, "4D2023");
    if (a != NULL)
    {
        double prev = e0 + ve * 0.5;
        double target = e0 + ve * 1.0;
        double blend = 1.0 - exp(-0.5 / 0.35);
        CHECK_NEAR(a->east_m, prev + (target - prev) * blend, 1e-6);
        CHECK_NEAR(a->north_m, n0, 1e-6);
        CHECK_NEAR(a->prediction_age_sec, 1.0, 1e-12);
    }
    else
        CHECK(a != NULL);
    AdsbSnapshot_destroy(&s);
    /* 1.5 s: stale (age > prediction_hold 1.0), still listed. */
    CHECK(AdsbTrackerModule_get_snapshot_at(&t, true, t0 + 1.5, &s));
    a = find(&s, "4D2023");
    CHECK(a != NULL && a->listed && a->stale);
    AdsbSnapshot_destroy(&s);
    /* 2.5 s: dropped from the list (drop_after 2.0), record retained. */
    CHECK(AdsbTrackerModule_get_snapshot_at(&t, true, t0 + 2.5, &s));
    a = find(&s, "4D2023");
    CHECK(a != NULL && !a->listed && s.listed_count == 0U);
    AdsbSnapshot_destroy(&s);

    /* Second position 1 s later: position EMA 0.30 and velocity blend. */
    {
        double raw_e, raw_n, raw_u;
        double pe = row->east_smooth_m, pn = row->north_smooth_m,
               pu = row->up_smooth_m;
        double pve = row->vel_east_mps;
        double se, de, te, expect_ve;
        CHECK(AdsbTrackerModule_ingest_line(
            &t, sbs(line, sizeof(line), 3, "4D2023",
                    ",,10000,,,53.02,-6.0166,,,0,0,0,0"),
            true, t0 + 1.0));
        /* Recover the raw ENU by computing with a fresh tracker. */
        {
            AdsbTrackerModule u;
            CHECK(AdsbTrackerModule_init(&u, "127.0.0.1", 0, 15.0, 20.0));
            AdsbTrackerModule_set_own_gps(&u, true, 53.0, true, -6.0, false,
                                          0, false, 0);
            CHECK(AdsbTrackerModule_ingest_line(
                &u, sbs(line, sizeof(line), 3, "4D2023",
                        ",,10000,,,53.02,-6.0166,,,0,0,0,0"),
                true, t0));
            raw_e = u.aircraft[0].east_m;
            raw_n = u.aircraft[0].north_m;
            raw_u = u.aircraft[0].up_m;
            AdsbTrackerModule_destroy(&u);
        }
        se = 0.30 * raw_e + 0.70 * pe;
        CHECK_NEAR(row->east_smooth_m, se, 1e-6);
        CHECK_NEAR(row->north_smooth_m, 0.30 * raw_n + 0.70 * pn, 1e-6);
        CHECK_NEAR(row->up_smooth_m, 0.30 * raw_u + 0.70 * pu, 1e-6);
        de = (se - pe) / 1.0;
        te = ve;
        expect_ve = 0.22 * (0.65 * de + 0.35 * te) + 0.78 * pve;
        CHECK_NEAR(row->vel_east_mps, expect_ve, 1e-6);
    }
    AdsbTrackerModule_destroy(&t);
}

/* ------------------------------------------------------------------ */
/* UDP                                                                 */
/* ------------------------------------------------------------------ */

static int send_udp(int port, const char *payload)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in addr;
    ssize_t sent;
    if (fd < 0)
        return -1;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sent = sendto(fd, payload, strlen(payload), 0, (struct sockaddr *)&addr,
                  sizeof(addr));
    (void)close(fd);
    return sent == (ssize_t)strlen(payload) ? 0 : -1;
}

static void sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

static void test_udp_reception(void)
{
    AdsbTrackerModule t;
    AdsbDiagnostics d;
    AdsbSnapshot s;
    char l1[512], l2[512], dgram[1200];
    double deadline;
    bool found = false;
    double stop_start, stop_time;
    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 15.0, 20.0));
    CHECK(AdsbTrackerModule_start(&t));
    CHECK(AdsbTrackerModule_start(&t)); /* already running -> true */
    CHECK(AdsbTrackerModule_get_diagnostics(&t, &d));
    CHECK(d.running && d.socket_ok && d.bound_port > 0);
    CHECK(!d.has_last_rx_age_sec && d.datagrams_received == 0U);
    CHECK(d.timestamp_wall > 1.6e9);
    (void)snprintf(dgram, sizeof(dgram), "%s\r\n%s\r\ngarbage line\r\n",
                   sbs(l1, sizeof(l1), 3, "48ae01", TAIL_MSG3),
                   sbs(l2, sizeof(l2), 1, "48AE02", TAIL_MSG1));
    CHECK(send_udp(d.bound_port, dgram) == 0);
    deadline = AdsbTrackerModule_now() + 2.0;
    while (AdsbTrackerModule_now() < deadline)
    {
        CHECK(AdsbTrackerModule_get_snapshot(&t, &s));
        found = find(&s, "48AE01") != NULL && find(&s, "48AE02") != NULL;
        AdsbSnapshot_destroy(&s);
        if (found)
            break;
        sleep_ms(10);
    }
    CHECK(found);
    CHECK(AdsbTrackerModule_get_diagnostics(&t, &d));
    CHECK(d.datagrams_received == 1U);
    CHECK(d.lines_parsed == 2U && d.lines_rejected == 1U);
    CHECK(d.has_last_rx_age_sec && d.last_rx_age_sec < 2.0);
    CHECK(d.aircraft_count == 2U && d.last_error[0] == '\0');

    stop_start = AdsbTrackerModule_now();
    AdsbTrackerModule_stop(&t);
    stop_time = AdsbTrackerModule_now() - stop_start;
    printf("  stop() returned in %.3f s\n", stop_time);
    CHECK(stop_time < 0.6);
    AdsbTrackerModule_stop(&t); /* idempotent */
    CHECK(AdsbTrackerModule_get_diagnostics(&t, &d));
    CHECK(!d.running && !d.socket_ok && d.bound_port == -1);
    CHECK(d.aircraft_count == 2U); /* records survive stop, like Python */
    AdsbTrackerModule_destroy(&t);

    /* start() failure: clean, no thread. */
    CHECK(AdsbTrackerModule_init(&t, "999.999.999.999", 30003, 15.0, 20.0));
    CHECK(!AdsbTrackerModule_start(&t));
    CHECK(!t.rx_thread_started && !atomic_load(&t.running) && t.socket_fd < 0);
    CHECK(AdsbTrackerModule_get_diagnostics(&t, &d));
    CHECK(d.last_error[0] != '\0' && !d.socket_ok && d.socket_errors == 1U);
    printf("  expected start failure: %s\n", d.last_error);
    AdsbTrackerModule_stop(&t);
    AdsbTrackerModule_destroy(&t);
    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 70000, 15.0, 20.0));
    CHECK(!AdsbTrackerModule_start(&t));
    CHECK(!t.rx_thread_started);
    AdsbTrackerModule_destroy(&t);
}

typedef struct
{
    AdsbTrackerModule *tracker;
    int iterations;
    int failures;
    size_t max_seen;
} ReaderArgs;

static void *reader_thread(void *context)
{
    ReaderArgs *args = (ReaderArgs *)context;
    int i;
    for (i = 0; i < args->iterations; ++i)
    {
        AdsbSnapshot s;
        AdsbDiagnostics d;
        size_t k;
        if (!AdsbTrackerModule_get_snapshot(args->tracker, &s))
        {
            ++args->failures;
            continue;
        }
        for (k = 0U; k < s.aircraft_count; ++k)
            if (s.aircraft[k].hex == NULL || s.aircraft[k].hex[0] != 'C')
                ++args->failures;
        if (s.aircraft_count > args->max_seen)
            args->max_seen = s.aircraft_count;
        AdsbSnapshot_destroy(&s);
        if (!AdsbTrackerModule_get_diagnostics(args->tracker, &d))
            ++args->failures;
    }
    return NULL;
}

static void test_concurrency(void)
{
    AdsbTrackerModule t;
    AdsbDiagnostics d;
    pthread_t threads[4];
    ReaderArgs args[4];
    char line[512];
    int i;
    double deadline;
    CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 15.0, 500.0));
    AdsbTrackerModule_set_own_gps(&t, true, 53.0, true, -6.0, true, 10.0,
                                  false, 0);
    CHECK(AdsbTrackerModule_start(&t));
    CHECK(AdsbTrackerModule_get_diagnostics(&t, &d));
    for (i = 0; i < 4; ++i)
    {
        args[i].tracker = &t;
        args[i].iterations = 300;
        args[i].failures = 0;
        args[i].max_seen = 0U;
        CHECK(pthread_create(&threads[i], NULL, reader_thread, &args[i]) == 0);
    }
    for (i = 0; i < 200; ++i)
    {
        char hex[16];
        char tail[96];
        (void)snprintf(hex, sizeof(hex), "C%05d", i % 50);
        (void)snprintf(tail, sizeof(tail), ",,%d,,,%.4f,-6.0,,,0,0,0,0",
                       1000 + i, 53.0 + 0.001 * (i % 50));
        if (i % 2 == 0)
            CHECK(send_udp(d.bound_port, sbs(line, sizeof(line), 3, hex,
                                             tail)) == 0);
        else
            CHECK(AdsbTrackerModule_ingest_line(
                &t, sbs(line, sizeof(line), 3, hex, tail), false, 0.0));
        if (i % 20 == 0)
            AdsbTrackerModule_set_own_gps(&t, true, 53.0 + 0.0001 * i, true,
                                          -6.0, true, 10.0, false, 0);
    }
    for (i = 0; i < 4; ++i)
    {
        CHECK(pthread_join(threads[i], NULL) == 0);
        CHECK(args[i].failures == 0);
    }
    deadline = AdsbTrackerModule_now() + 2.0;
    do
    {
        CHECK(AdsbTrackerModule_get_diagnostics(&t, &d));
        if (d.lines_parsed >= 200U)
            break;
        sleep_ms(10);
    } while (AdsbTrackerModule_now() < deadline);
    CHECK(d.lines_parsed == 200U); /* loopback UDP: no loss expected */
    CHECK(d.aircraft_count == 50U);
    printf("  concurrency: parsed=%llu datagrams=%llu aircraft=%zu\n",
           (unsigned long long)d.lines_parsed,
           (unsigned long long)d.datagrams_received, d.aircraft_count);
    AdsbTrackerModule_destroy(&t);
}

static void test_start_stop_cycles(void)
{
    int cycle;
    double t_start = AdsbTrackerModule_now();
    for (cycle = 0; cycle < 25; ++cycle)
    {
        AdsbTrackerModule t;
        AdsbDiagnostics d;
        CHECK(AdsbTrackerModule_init(&t, "127.0.0.1", 0, 15.0, 20.0));
        CHECK(AdsbTrackerModule_start(&t));
        if (cycle % 5 == 0)
        {
            char line[512];
            CHECK(AdsbTrackerModule_get_diagnostics(&t, &d));
            CHECK(send_udp(d.bound_port,
                           sbs(line, sizeof(line), 3, "ABCDEF", TAIL_MSG3)) ==
                  0);
        }
        if (cycle % 3 == 0)
        {
            AdsbTrackerModule_stop(&t);
            CHECK(AdsbTrackerModule_start(&t)); /* restart same object */
        }
        AdsbTrackerModule_stop(&t);
        AdsbTrackerModule_stop(&t);
        CHECK(!t.rx_thread_started);
        AdsbTrackerModule_destroy(&t);
        AdsbTrackerModule_destroy(&t);
    }
    printf("  25 start/stop/destroy cycles in %.3f s\n",
           AdsbTrackerModule_now() - t_start);
}

int main(void)
{
    printf("test_parse_and_merge\n");
    test_parse_and_merge();
    printf("test_expiry\n");
    test_expiry();
    printf("test_radius_and_slots\n");
    test_radius_and_slots();
    printf("test_altitude_shim_and_geometry\n");
    test_altitude_shim_and_geometry();
    printf("test_motion_prediction_smoothing\n");
    test_motion_prediction_smoothing();
    printf("test_udp_reception\n");
    test_udp_reception();
    printf("test_concurrency\n");
    test_concurrency();
    printf("test_start_stop_cycles\n");
    test_start_stop_cycles();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
