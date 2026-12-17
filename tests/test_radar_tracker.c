/*
 * Standalone tests for src/radar_tracker.c.
 *
 * Build:
 *   gcc -std=c11 -Wall -Wextra -pthread -Iinclude -D_DEFAULT_SOURCE \
 *       -D_POSIX_C_SOURCE=200809L tests/test_radar_tracker.c \
 *       src/radar_tracker.c -lm -o /tmp/test_radar
 *
 * Exit status 0 = all checks passed.  Runs a small HTTP server on a pthread
 * bound to 127.0.0.1 with an ephemeral port.
 */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "radar_tracker.h"

#include <poll.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                       \
    do                                                                    \
    {                                                                     \
        ++g_checks;                                                       \
        if (!(cond))                                                      \
        {                                                                 \
            ++g_failures;                                                 \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,        \
                    __LINE__, #cond);                                     \
        }                                                                 \
    } while (0)

#define CHECK_NEAR(a, b, tol) CHECK(fabs((double)(a) - (double)(b)) <= (tol))

static double mono_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void sleep_sec(double seconds)
{
    struct timespec t;
    t.tv_sec = (time_t)seconds;
    t.tv_nsec = (long)((seconds - (double)t.tv_sec) * 1e9);
    while (nanosleep(&t, &t) != 0 && errno == EINTR)
    {
    }
}

static bool ingest(RadarTrackerModule *t, const char *json, double now)
{
    return RadarTrackerModule_ingest_payload(
        t, (const unsigned char *)json, strlen(json), true, now);
}

static const RadarTrack *find_target(const RadarSnapshot *s, const char *id)
{
    size_t i;
    for (i = 0U; i < s->target_count; ++i)
        if (strcmp(s->targets[i].drone_id, id) == 0)
            return &s->targets[i];
    return NULL;
}

/* Own position used throughout. */
#define OWN_LAT 37.0
#define OWN_LON (-122.0)
#define OWN_ALT 10.0

static void set_own(RadarTrackerModule *t)
{
    RadarTrackerModule_set_own_gps(t, true, OWN_LAT, true, OWN_LON, true,
                                   OWN_ALT, true, 45.0);
}

/* ------------------------------------------------------------------ */
/* 1. Payload parsing and field mapping                                */
/* ------------------------------------------------------------------ */

static const char *PAYLOAD_MIXED =
    "{\"tracks\":["
    /* A: full record, string type, numeric timestamp, AGL altitude */
    "{\"drone_id\":\"A\",\"target_name\":\"  Alpha \",\"target_type\":\"uav\","
    "\"received_data_timestamp\":1000,"
    "\"position\":{\"latitude\":37.01,\"longitude\":-122.0,\"altitude\":100}},"
    /* B: numeric id, string coordinates, no altitude, null name */
    "{\"drone_id\":42,\"target_name\":null,\"target_type\":{\"k\":1},"
    "\"position\":{\"latitude\":\"37.0\",\"longitude\":\" -121.99 \"}},"
    /* rejected: missing position, empty id, null id, null latitude,
       empty-string longitude, position not an object, non-object entry */
    "{\"drone_id\":\"C\"},"
    "{\"drone_id\":\"  \",\"position\":{\"latitude\":1,\"longitude\":2}},"
    "{\"drone_id\":null,\"position\":{\"latitude\":1,\"longitude\":2}},"
    "{\"drone_id\":\"F\",\"position\":{\"latitude\":null,\"longitude\":2}},"
    "{\"drone_id\":\"G\",\"position\":{\"latitude\":37,\"longitude\":\"\"}},"
    "{\"drone_id\":\"H\",\"position\":[37,-122]},"
    "5,"
    /* far: valid but beyond max_radius_km (100 km) */
    "{\"drone_id\":\"FAR\",\"position\":{\"latitude\":40.0,\"longitude\":-122.0}}"
    "],\"extra\":[1,2,{\"x\":null}]}";

static void test_ingest_and_snapshot(void)
{
    RadarTrackerModule t;
    RadarSnapshot s;
    const RadarTrack *a;
    const RadarTrack *b;
    const double T = 1700000000.0;
    char *json;

    CHECK(RadarTrackerModule_init(&t, " 127.0.0.1 ", 8080, "//tracks", 0.5,
                                  1.0, 5.0, 100.0, "AGL"));
    CHECK(strcmp(t.url, "http://127.0.0.1:8080/tracks") == 0);
    CHECK(!t.altitude_reference_msl);
    RadarTrackerModule_configure_display_smoothing(&t, true, 0.0, true, 1.0,
                                                   true, 2.0);

    /* Without own GPS: tracks are stored but have no geometry -> hidden. */
    CHECK(ingest(&t, PAYLOAD_MIXED, T));
    CHECK(t.track_count == 3U); /* A, 42, FAR */
    CHECK(RadarTrackerModule_get_snapshot_at(&t, T, &s));
    CHECK(s.target_count == 0U);
    CHECK(!s.has_own_lat);
    RadarSnapshot_destroy(&s);

    set_own(&t);
    CHECK(ingest(&t, PAYLOAD_MIXED, T + 0.1)); /* A has same timestamp */
    /* A carried the same received_data_timestamp: repeated report ignored,
       so A still has no geometry. 42 and FAR got geometry. */
    CHECK(RadarTrackerModule_get_snapshot_at(&t, T + 0.1, &s));
    CHECK(s.target_count == 1U);
    CHECK(find_target(&s, "42") != NULL);
    RadarSnapshot_destroy(&s);

    /* New timestamp for A -> accepted. */
    CHECK(ingest(&t,
        "{\"tracks\":[{\"drone_id\":\"A\",\"target_name\":\"  Alpha \","
        "\"target_type\":\"uav\",\"received_data_timestamp\":1001,"
        "\"position\":{\"latitude\":37.01,\"longitude\":-122.0,"
        "\"altitude\":100}}]}", T + 0.2));
    CHECK(RadarTrackerModule_get_snapshot_at(&t, T + 0.2, &s));
    CHECK(s.target_count == 2U);
    CHECK(s.has_own_lat && s.own_lat == OWN_LAT);
    CHECK(s.has_own_course_deg && s.own_course_deg == 45.0);
    CHECK_NEAR(s.timestamp, T + 0.2, 1e-9);
    a = find_target(&s, "A");
    b = find_target(&s, "42");
    CHECK(a != NULL && b != NULL);
    if (a != NULL && b != NULL)
    {
        /* Sorted by range: 42 (~0.89 km east) before A (~1.11 km north). */
        CHECK(&s.targets[0] == b);
        CHECK(strcmp(a->target_name, "Alpha") == 0);
        CHECK(a->target_type_json != NULL &&
              strcmp(a->target_type_json, "\"uav\"") == 0);
        CHECK(a->radar_time_ms.present && a->radar_time_ms.value == 1001.0);
        CHECK(a->alt_m.present && a->alt_m.value == 100.0);
        CHECK(a->alt_ft.present && fabs(a->alt_ft.value - 100.0 / 0.3048) < 1e-9);
        CHECK_NEAR(a->range_km, 1.1132, 0.01);
        CHECK(a->bearing_deg < 0.5 || a->bearing_deg > 359.5);
        CHECK_NEAR(a->tilt_deg, atan2(100.0, 1110.0) * 180.0 / RADAR_PI, 0.2);
        CHECK(a->in_range);
        CHECK(a->last_update == T + 0.2);
        CHECK(!a->stale);

        CHECK(strcmp(b->target_name, "") == 0);
        CHECK(b->target_type_json != NULL &&
              strcmp(b->target_type_json, "{\"k\":1}") == 0);
        CHECK(!b->alt_m.present && !b->alt_ft.present);
        CHECK(b->tilt_deg == 0.0);
        CHECK_NEAR(b->bearing_deg, 90.0, 0.2);
        CHECK_NEAR(b->range_km, 0.889, 0.01);
        CHECK(b->lat.present && b->lat.value == 37.0);
        CHECK(b->lon.present && b->lon.value == -121.99);
        /* Slots: nearest first. */
        CHECK(b->slot == 0 && a->slot == 1);
    }
    CHECK(find_target(&s, "FAR") == NULL);
    json = RadarSnapshot_to_json(&s);
    CHECK(json != NULL && strstr(json, "\"drone_id\":\"A\"") != NULL &&
          strstr(json, "\"diagnostics\":{\"poll_count\":0") != NULL);
    free(json);
    RadarSnapshot_destroy(&s);

    /* Malformed / degenerate payloads. */
    {
        size_t before = t.track_count;
        CHECK(!ingest(&t, "{\"tracks\":[", T + 0.3));
        CHECK(!ingest(&t, "{\"tracks\":[{\"drone_id\":\"X\",}]}", T + 0.3));
        CHECK(!ingest(&t, "not json", T + 0.3));
        CHECK(!ingest(&t, "", T + 0.3));
        CHECK(!ingest(&t, "{\"tracks\":[]} trailing", T + 0.3));
        CHECK(ingest(&t, "{\"tracks\":[]}", T + 0.3));
        CHECK(ingest(&t, "{\"tracks\":{}}", T + 0.3));
        CHECK(ingest(&t, "{}", T + 0.3));
        CHECK(ingest(&t, "[1,2,3]", T + 0.3)); /* valid JSON, ignored */
        CHECK(ingest(&t, "null", T + 0.3));
        CHECK(t.track_count == before);
        CHECK(!RadarTrackerModule_ingest_payload(&t, NULL, 5U, false, 0.0));
    }

    /* MSL reference: altitude is absolute, so 10 m == own altitude. */
    {
        RadarTrackerModule m;
        CHECK(RadarTrackerModule_init(&m, "h", 1, "x", 0.5, 1.0, 5.0, 100.0,
                                      " msl "));
        CHECK(m.altitude_reference_msl);
        set_own(&m);
        CHECK(ingest(&m, "{\"tracks\":[{\"drone_id\":\"M\",\"position\":"
                         "{\"latitude\":37.01,\"longitude\":-122.0,"
                         "\"altitude\":10}}]}", T));
        CHECK(m.track_count == 1U && fabs(m.tracks[0].tilt_deg) < 0.1);
        RadarTrackerModule_destroy(&m);
        RadarTrackerModule_destroy(&m); /* idempotent */
    }

    /* Smoothing / velocity: second report 1 s later 100 m further north. */
    CHECK(ingest(&t,
        "{\"tracks\":[{\"drone_id\":\"A\",\"received_data_timestamp\":1002,"
        "\"position\":{\"latitude\":37.0109,\"longitude\":-122.0,"
        "\"altitude\":100}}]}", T + 1.2));
    {
        RadarTrack *row = NULL;
        size_t i;
        for (i = 0U; i < t.track_count; ++i)
            if (strcmp(t.tracks[i].drone_id, "A") == 0)
                row = &t.tracks[i];
        CHECK(row != NULL);
        if (row != NULL)
        {
            /* position EMA alpha 0.3 => moved ~30 m; velocity 0.22*30 m/s */
            CHECK(row->vel_north_mps > 5.0 && row->vel_north_mps < 8.0);
            CHECK(fabs(row->vel_east_mps) < 0.5);
            CHECK(row->geometry_time == T + 1.2);
        }
    }

    /* Expiry: max_track_age_sec = 5, drop_after_sec = 2. */
    CHECK(RadarTrackerModule_get_snapshot_at(&t, T + 1.2 + 1.5, &s));
    a = find_target(&s, "A");
    CHECK(a != NULL);
    if (a != NULL)
    {
        CHECK(a->stale); /* age 1.5 > prediction_hold 1.0 */
        CHECK_NEAR(a->last_update_age_sec, 1.5, 1e-6);
        CHECK_NEAR(a->prediction_age_sec, 1.0, 1e-6);
    }
    CHECK(find_target(&s, "42") == NULL); /* age 2.6 > drop_after 2.0 */
    RadarSnapshot_destroy(&s);

    CHECK(RadarTrackerModule_purge_stale(&t, true, T + 5.05) == 0U);
    CHECK(t.track_count == 3U);
    /* 42 and FAR last updated T+0.1 -> expire at > T+5.1 */
    CHECK(RadarTrackerModule_purge_stale(&t, true, T + 5.15) == 2U);
    CHECK(t.track_count == 1U);
    CHECK(t.slot_ids[0] == NULL && t.slot_ids[1] != NULL);
    CHECK(RadarTrackerModule_purge_stale(&t, true, T + 1.2 + 5.01) == 1U);
    CHECK(t.track_count == 0U);
    CHECK(t.slot_ids[1] == NULL);
    CHECK(RadarTrackerModule_get_snapshot_at(&t, T + 7.0, &s));
    CHECK(s.target_count == 0U);
    RadarSnapshot_destroy(&s);

    /* No HTTP activity: stats are zero, not fresh. */
    {
        RadarRxStats st;
        CHECK(RadarTrackerModule_get_rx_stats(&t, &st));
        CHECK(st.poll_count == 0U && !st.has_last_rx && !st.link_ok);
        CHECK(!RadarTrackerModule_is_fresh(&t, 1000.0));
    }
    RadarTrackerModule_destroy(&t);

    /* Slot cap: 12 targets in range -> exactly 10 slotted, nearest first. */
    {
        RadarTrackerModule m;
        char buffer[4096];
        size_t used = 0U;
        int i;
        int slotted = 0;
        CHECK(RadarTrackerModule_init_default(&m));
        set_own(&m);
        used += (size_t)snprintf(buffer + used, sizeof(buffer) - used,
                                 "{\"tracks\":[");
        for (i = 0; i < 12; ++i)
            used += (size_t)snprintf(buffer + used, sizeof(buffer) - used,
                "%s{\"drone_id\":\"S%02d\",\"position\":{\"latitude\":%.4f,"
                "\"longitude\":-122.0}}", i ? "," : "", i, 37.0 + 0.01 * (i + 1));
        (void)snprintf(buffer + used, sizeof(buffer) - used, "]}");
        CHECK(ingest(&m, buffer, T));
        CHECK(RadarTrackerModule_get_snapshot_at(&m, T, &s));
        CHECK(s.target_count == 12U);
        for (i = 0; i < (int)s.target_count; ++i)
        {
            if (s.targets[i].slot >= 0)
                ++slotted;
            if (i >= 10)
                CHECK(s.targets[i].slot == -1);
        }
        CHECK(slotted == 10);
        RadarSnapshot_destroy(&s);
        RadarTrackerModule_destroy(&m);
    }
}

/* ------------------------------------------------------------------ */
/* 2. Tiny HTTP server                                                 */
/* ------------------------------------------------------------------ */

enum
{
    MODE_CL,
    MODE_CHUNKED,
    MODE_500,
    MODE_BADJSON,
    MODE_TRUNCATED,
    MODE_DRIP,
    MODE_STALL,
    MODE_REDIRECT
};

typedef struct
{
    int listen_fd;
    int port;
    pthread_t thread;
    atomic_int mode;
    atomic_bool stop;
    atomic_int requests;
    atomic_bool stalling;
    atomic_int stall_hold_ms; /* how long the client kept a stalled conn */
} TestServer;

static const char *BODY_CL =
    "{\"tracks\":["
    "{\"drone_id\":\"H1\",\"position\":{\"latitude\":37.005,"
    "\"longitude\":-122.0,\"altitude\":50}},"
    "{\"drone_id\":\"H2\",\"position\":{\"latitude\":37.0,"
    "\"longitude\":-121.995}},"
    "{\"drone_id\":\"bad\"}]}";

static const char *BODY_CHUNKED =
    "{\"tracks\":["
    "{\"drone_id\":\"C1\",\"position\":{\"latitude\":37.002,\"longitude\":-122.0}},"
    "{\"drone_id\":\"C2\",\"position\":{\"latitude\":37.003,\"longitude\":-122.0}},"
    "{\"drone_id\":\"C3\",\"position\":{\"latitude\":37.004,\"longitude\":-122.0}},"
    "{\"drone_id\":\"C4\",\"position\":{\"latitude\":37.006,\"longitude\":-122.0}}"
    "]}";

static const char *BODY_DRIP =
    "{\"tracks\":[{\"drone_id\":\"D1\",\"position\":{\"latitude\":37.001,"
    "\"longitude\":-122.0}}]}";

static void send_all(int fd, const char *data, size_t length)
{
    while (length > 0U)
    {
        ssize_t n = send(fd, data, length, MSG_NOSIGNAL);
        if (n <= 0)
            return;
        data += n;
        length -= (size_t)n;
    }
}

static void send_str(int fd, const char *text)
{
    send_all(fd, text, strlen(text));
}

static void read_request(int fd)
{
    char buffer[4096];
    size_t used = 0U;
    double end = mono_now() + 2.0;
    while (used + 1U < sizeof(buffer) && mono_now() < end)
    {
        struct pollfd p = {fd, POLLIN, 0};
        ssize_t n;
        if (poll(&p, 1U, 50) <= 0)
            continue;
        n = recv(fd, buffer + used, sizeof(buffer) - 1U - used, 0);
        if (n <= 0)
            return;
        used += (size_t)n;
        buffer[used] = '\0';
        if (strstr(buffer, "\r\n\r\n") != NULL)
            return;
    }
}

static void respond_cl(int fd, const char *status, const char *body)
{
    char header[256];
    (void)snprintf(header, sizeof(header),
                   "HTTP/1.1 %s\r\nContent-Type: application/json\r\n"
                   "Content-Length: %zu\r\nConnection: close\r\n\r\n",
                   status, strlen(body));
    send_str(fd, header);
    send_str(fd, body);
}

static void serve_one(TestServer *server, int fd)
{
    int mode = atomic_load(&server->mode);
    read_request(fd);
    atomic_fetch_add(&server->requests, 1);
    switch (mode)
    {
    case MODE_CL:
        respond_cl(fd, "200 OK", BODY_CL);
        break;
    case MODE_CHUNKED:
    {
        /* Transfer-Encoding deliberately the LAST header line. */
        size_t length = strlen(BODY_CHUNKED);
        size_t offset = 0U;
        send_str(fd, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                     "Connection: close\r\nTransfer-Encoding: chunked\r\n\r\n");
        while (offset < length)
        {
            char line[32];
            size_t n = length - offset < 37U ? length - offset : 37U;
            (void)snprintf(line, sizeof(line), "%zx;ext=1\r\n", n);
            send_str(fd, line);
            send_all(fd, BODY_CHUNKED + offset, n);
            send_str(fd, "\r\n");
            offset += n;
        }
        send_str(fd, "0\r\nX-Trailer: yes\r\n\r\n");
        /* Keep the socket open: completion must be detected from framing,
           not from EOF.  Wait for the client to close. */
        {
            struct pollfd p = {fd, POLLIN, 0};
            (void)poll(&p, 1U, 2000);
        }
        break;
    }
    case MODE_500:
        respond_cl(fd, "500 Internal Server Error", "{\"error\":\"boom\"}");
        break;
    case MODE_BADJSON:
        respond_cl(fd, "200 OK", "{\"tracks\":[{\"drone_id\":");
        break;
    case MODE_TRUNCATED:
        send_str(fd, "HTTP/1.1 200 OK\r\nContent-Length: 500\r\n"
                     "Connection: close\r\n\r\n{\"tracks\":[]}");
        break;
    case MODE_DRIP:
    {
        char response[512];
        int n = snprintf(response, sizeof(response),
                         "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n%s",
                         strlen(BODY_DRIP), BODY_DRIP);
        int i;
        for (i = 0; i < n; i += 7)
        {
            send_all(fd, response + i, (size_t)(n - i < 7 ? n - i : 7));
            sleep_sec(0.002);
        }
        /* no close until client closes: Content-Length framing */
        {
            struct pollfd p = {fd, POLLIN, 0};
            (void)poll(&p, 1U, 2000);
        }
        break;
    }
    case MODE_STALL:
    {
        /* Send nothing; measure how long the client holds the connection. */
        double start = mono_now();
        struct pollfd p = {fd, POLLIN, 0};
        atomic_store(&server->stalling, true);
        while (!atomic_load(&server->stop) && mono_now() - start < 3.0)
        {
            char c;
            p.revents = 0;
            if (poll(&p, 1U, 10) > 0 && recv(fd, &c, 1U, MSG_DONTWAIT) <= 0)
                break;
        }
        atomic_store(&server->stall_hold_ms,
                     (int)((mono_now() - start) * 1000.0));
        atomic_store(&server->stalling, false);
        break;
    }
    case MODE_REDIRECT:
        send_str(fd, "HTTP/1.1 302 Found\r\nContent-Length: 0\r\n"
                     "Location: /moved\r\n\r\n");
        atomic_store(&server->mode, MODE_CL);
        break;
    default:
        break;
    }
    close(fd);
}

static void *server_main(void *context)
{
    TestServer *server = (TestServer *)context;
    while (!atomic_load(&server->stop))
    {
        struct pollfd p = {server->listen_fd, POLLIN, 0};
        int fd;
        if (poll(&p, 1U, 20) <= 0)
            continue;
        fd = accept(server->listen_fd, NULL, NULL);
        if (fd < 0)
            continue;
        serve_one(server, fd);
    }
    return NULL;
}

static bool server_start(TestServer *server)
{
    struct sockaddr_in address;
    socklen_t length = sizeof(address);
    int one = 1;
    memset(server, 0, sizeof(*server));
    atomic_init(&server->mode, MODE_CL);
    atomic_init(&server->stop, false);
    atomic_init(&server->requests, 0);
    atomic_init(&server->stalling, false);
    atomic_init(&server->stall_hold_ms, -1);
    server->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server->listen_fd < 0)
        return false;
    (void)setsockopt(server->listen_fd, SOL_SOCKET, SO_REUSEADDR, &one,
                     sizeof(one));
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (bind(server->listen_fd, (struct sockaddr *)&address,
             sizeof(address)) != 0 ||
        listen(server->listen_fd, 16) != 0 ||
        getsockname(server->listen_fd, (struct sockaddr *)&address,
                    &length) != 0)
    {
        close(server->listen_fd);
        return false;
    }
    server->port = ntohs(address.sin_port);
    return pthread_create(&server->thread, NULL, server_main, server) == 0;
}

static void server_stop(TestServer *server)
{
    atomic_store(&server->stop, true);
    (void)pthread_join(server->thread, NULL);
    close(server->listen_fd);
}

typedef bool (*StatsPredicate)(const RadarRxStats *stats, const void *arg);

static bool wait_stats(RadarTrackerModule *t, StatsPredicate predicate,
                       const void *arg, double timeout, RadarRxStats *out)
{
    double end = mono_now() + timeout;
    RadarRxStats stats;
    memset(&stats, 0, sizeof(stats));
    for (;;)
    {
        bool ok = RadarTrackerModule_get_rx_stats(t, &stats);
        if (ok && predicate(&stats, arg))
        {
            if (out != NULL)
                *out = stats;
            return true;
        }
        if (mono_now() > end)
        {
            if (out != NULL)
                *out = stats;
            return false;
        }
        sleep_sec(0.01);
    }
}

static bool pred_success_above(const RadarRxStats *s, const void *arg)
{
    return s->success_count > *(const uint64_t *)arg;
}

static bool pred_http_error_above(const RadarRxStats *s, const void *arg)
{
    return s->http_error_count > *(const uint64_t *)arg;
}

static bool pred_parse_error_above(const RadarRxStats *s, const void *arg)
{
    return s->parse_error_count > *(const uint64_t *)arg;
}

static bool pred_timeout_above(const RadarRxStats *s, const void *arg)
{
    return s->timeout_count > *(const uint64_t *)arg;
}

static bool pred_records(const RadarRxStats *s, const void *arg)
{
    return s->link_ok && s->last_payload_records == *(const size_t *)arg;
}

/* Wait for two successful polls after switching mode so the latest stats
   certainly reflect the new mode. */
static bool wait_two_success(RadarTrackerModule *t, RadarRxStats *out)
{
    RadarRxStats now;
    uint64_t base;
    (void)RadarTrackerModule_get_rx_stats(t, &now);
    base = now.success_count + 1U;
    return wait_stats(t, pred_success_above, &base, 5.0, out);
}

#define REQ_TIMEOUT 0.3

static void test_http_end_to_end(void)
{
    TestServer server;
    RadarTrackerModule t;
    RadarRxStats st;
    RadarSnapshot s;
    uint64_t base;
    char *json;

    CHECK(server_start(&server));
    CHECK(RadarTrackerModule_init(&t, "127.0.0.1", server.port, "/tracks",
                                  0.05, REQ_TIMEOUT, 5.0, 100.0, "agl"));
    set_own(&t);
    CHECK(!RadarTrackerModule_is_fresh(&t, 10.0));
    CHECK(RadarTrackerModule_start(&t));
    CHECK(RadarTrackerModule_start(&t)); /* already running: no-op */

    /* Content-Length */
    CHECK(wait_two_success(&t, &st));
    CHECK(st.link_ok && st.has_last_rx);
    CHECK(st.last_http_status == 200);
    CHECK(st.last_payload_records == 3U);
    CHECK(st.last_payload_accepted == 2U);
    CHECK(st.last_payload_bytes == strlen(BODY_CL));
    CHECK(st.last_rx_age_sec >= 0.0 && st.last_rx_age_sec < 2.0);
    CHECK(RadarTrackerModule_is_fresh(&t, 2.0));
    CHECK(!RadarTrackerModule_is_fresh(&t, -1.0));
    CHECK(RadarTrackerModule_get_snapshot(&t, &s));
    CHECK(s.connected);
    CHECK(strcmp(s.last_error, "") == 0);
    CHECK(s.has_last_rx_age_sec && s.last_rx_age_sec < 2.0);
    CHECK(find_target(&s, "H1") != NULL && find_target(&s, "H2") != NULL);
    CHECK(s.rx_stats.success_count >= 2U);
    CHECK(s.timestamp > 1.6e9); /* wall clock */
    CHECK(s.timestamp_monotonic > 0.0);
    json = RadarSnapshot_to_json(&s);
    CHECK(json != NULL && strstr(json, "\"H1\"") != NULL &&
          strstr(json, "\"last_http_status\":200") != NULL);
    free(json);
    RadarSnapshot_destroy(&s);

    /* Chunked (Transfer-Encoding as last header, extension, trailer,
       server keeps the connection open after the last chunk). */
    atomic_store(&server.mode, MODE_CHUNKED);
    {
        size_t want = 4U;
        CHECK(wait_stats(&t, pred_records, &want, 5.0, &st));
        CHECK(st.last_payload_accepted == 4U);
        CHECK(st.last_payload_bytes == strlen(BODY_CHUNKED));
    }
    CHECK(wait_two_success(&t, &st));
    CHECK(st.last_payload_records == 4U);
    CHECK(RadarTrackerModule_get_snapshot(&t, &s));
    CHECK(find_target(&s, "C3") != NULL);
    RadarSnapshot_destroy(&s);

    /* Partial reads: 7-byte dribble with Content-Length, no EOF. */
    atomic_store(&server.mode, MODE_DRIP);
    {
        size_t want = 1U;
        CHECK(wait_stats(&t, pred_records, &want, 5.0, &st));
    }

    /* HTTP 500 */
    atomic_store(&server.mode, MODE_500);
    base = st.http_error_count;
    CHECK(wait_stats(&t, pred_http_error_above, &base, 5.0, &st));
    CHECK(st.last_http_status == 500);
    CHECK(!st.link_ok);
    CHECK(!RadarTrackerModule_is_fresh(&t, 100.0));
    CHECK(RadarTrackerModule_get_snapshot(&t, &s));
    CHECK(!s.connected);
    CHECK(strstr(s.last_error, "500") != NULL);
    /* tracks survive (age < max_track_age_sec) */
    CHECK(find_target(&s, "C1") != NULL);
    RadarSnapshot_destroy(&s);

    /* Invalid JSON in a 200 response */
    atomic_store(&server.mode, MODE_BADJSON);
    base = st.parse_error_count;
    CHECK(wait_stats(&t, pred_parse_error_above, &base, 5.0, &st));
    CHECK(!st.link_ok && st.last_http_status == 200);
    CHECK(RadarTrackerModule_get_snapshot(&t, &s));
    CHECK(strstr(s.last_error, "Invalid JSON") != NULL);
    RadarSnapshot_destroy(&s);

    /* Truncated Content-Length body followed by EOF */
    atomic_store(&server.mode, MODE_TRUNCATED);
    base = st.http_error_count;
    CHECK(wait_stats(&t, pred_http_error_above, &base, 5.0, &st));
    CHECK(RadarTrackerModule_get_snapshot(&t, &s));
    CHECK(strstr(s.last_error, "Truncated") != NULL);
    RadarSnapshot_destroy(&s);

    /* Redirect (302 relative Location) then success. */
    atomic_store(&server.mode, MODE_REDIRECT);
    CHECK(wait_two_success(&t, &st));
    CHECK(st.last_payload_records == 3U);

    /* Stall: request must time out after ~REQ_TIMEOUT. */
    atomic_store(&server.mode, MODE_STALL);
    base = st.timeout_count;
    CHECK(wait_stats(&t, pred_timeout_above, &base, 5.0, &st));
    CHECK(!st.link_ok);
    CHECK(RadarTrackerModule_get_snapshot(&t, &s));
    CHECK(strstr(s.last_error, "timed out") != NULL);
    RadarSnapshot_destroy(&s);
    {
        double end = mono_now() + 3.0;
        int held;
        while (atomic_load(&server.stall_hold_ms) < 0 && mono_now() < end)
            sleep_sec(0.01);
        held = atomic_load(&server.stall_hold_ms);
        fprintf(stderr, "  stalled request held for %d ms (timeout %.0f ms)\n",
                held, REQ_TIMEOUT * 1000.0);
        /* the connection may have waited briefly in the accept backlog */
        CHECK(held >= (int)(REQ_TIMEOUT * 1000.0) - 100);
        CHECK(held <= (int)(REQ_TIMEOUT * 1000.0) + 500);
    }

    /* stop() while a request is stalled must be prompt. */
    {
        double end = mono_now() + 3.0;
        double t0;
        double elapsed;
        while (!atomic_load(&server.stalling) && mono_now() < end)
            sleep_sec(0.005);
        CHECK(atomic_load(&server.stalling));
        sleep_sec(0.05);
        t0 = mono_now();
        RadarTrackerModule_stop(&t);
        elapsed = mono_now() - t0;
        fprintf(stderr, "  stop() during stalled request took %.1f ms\n",
                elapsed * 1000.0);
        CHECK(elapsed < REQ_TIMEOUT + 0.5);
        CHECK(!t.rx_thread_started);
    }
    RadarTrackerModule_stop(&t); /* idempotent */
    RadarTrackerModule_destroy(&t);
    RadarTrackerModule_destroy(&t);

    /* Long poll interval: stop() must interrupt the sleep. */
    atomic_store(&server.mode, MODE_CL);
    CHECK(RadarTrackerModule_init(&t, "127.0.0.1", server.port, "tracks",
                                  30.0, REQ_TIMEOUT, 5.0, 100.0, "agl"));
    CHECK(RadarTrackerModule_start(&t));
    base = 0U;
    CHECK(wait_stats(&t, pred_success_above, &base, 5.0, &st));
    sleep_sec(0.3);
    CHECK(RadarTrackerModule_get_rx_stats(&t, &st));
    CHECK(st.poll_count == 1U); /* now sleeping for 30 s */
    {
        double t0 = mono_now();
        RadarTrackerModule_stop(&t);
        CHECK(mono_now() - t0 < 0.5);
    }
    RadarTrackerModule_destroy(&t);

    /* Connection refused: closed port. */
    {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in a;
        socklen_t len = sizeof(a);
        int dead_port;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        CHECK(bind(fd, (struct sockaddr *)&a, sizeof(a)) == 0);
        CHECK(getsockname(fd, (struct sockaddr *)&a, &len) == 0);
        dead_port = ntohs(a.sin_port);
        close(fd);
        CHECK(RadarTrackerModule_init(&t, "127.0.0.1", dead_port, "/", 0.05,
                                      REQ_TIMEOUT, 5.0, 100.0, "agl"));
        CHECK(RadarTrackerModule_start(&t));
        base = 1U;
        CHECK(wait_stats(&t, pred_http_error_above, &base, 5.0, &st));
        CHECK(st.success_count == 0U && st.timeout_count == 0U);
        CHECK(RadarTrackerModule_get_snapshot(&t, &s));
        CHECK(!s.connected && strstr(s.last_error, "connect") != NULL);
        CHECK(!s.has_last_rx_age_sec);
        RadarSnapshot_destroy(&s);
        RadarTrackerModule_destroy(&t); /* destroy without explicit stop */
    }

    /* ---- concurrency + start/stop cycles ---- */
    server_stop(&server);
}

/* ------------------------------------------------------------------ */
/* 3. Concurrency                                                      */
/* ------------------------------------------------------------------ */

typedef struct
{
    RadarTrackerModule *tracker;
    atomic_bool *stop;
    int iterations;
    int errors;
} ReaderArgs;

static void *reader_main(void *context)
{
    ReaderArgs *args = (ReaderArgs *)context;
    while (!atomic_load(args->stop))
    {
        RadarSnapshot s;
        RadarRxStats st;
        size_t i;
        char *json;
        if (!RadarTrackerModule_get_snapshot(args->tracker, &s))
        {
            ++args->errors;
            continue;
        }
        for (i = 0U; i < s.target_count; ++i)
            if (s.targets[i].drone_id == NULL ||
                s.targets[i].target_name == NULL ||
                !(s.targets[i].range_km >= 0.0))
                ++args->errors;
        if (s.url == NULL || s.last_error == NULL)
            ++args->errors;
        json = RadarSnapshot_to_json(&s);
        if (json == NULL)
            ++args->errors;
        free(json);
        RadarSnapshot_destroy(&s);
        if (!RadarTrackerModule_get_rx_stats(args->tracker, &st))
            ++args->errors;
        (void)RadarTrackerModule_is_fresh(args->tracker, 1.0);
        ++args->iterations;
        sleep_sec(0.0002); /* GUI-like reader, not a lock-hogging spin */
    }
    return NULL;
}

static void test_concurrency(void)
{
    TestServer server;
    RadarTrackerModule t;
    pthread_t readers[4];
    ReaderArgs args[4];
    atomic_bool stop;
    int i;
    double end;
    int k = 0;
    RadarRxStats st;

    CHECK(server_start(&server));
    CHECK(RadarTrackerModule_init(&t, "127.0.0.1", server.port, "/tracks",
                                  0.05, REQ_TIMEOUT, 5.0, 100.0, "agl"));
    set_own(&t);
    CHECK(RadarTrackerModule_start(&t));
    atomic_init(&stop, false);
    for (i = 0; i < 4; ++i)
    {
        args[i].tracker = &t;
        args[i].stop = &stop;
        args[i].iterations = 0;
        args[i].errors = 0;
        CHECK(pthread_create(&readers[i], NULL, reader_main, &args[i]) == 0);
    }
    /* Writer: interleave manual ingests, GPS changes and server modes. */
    end = mono_now() + 1.5;
    while (mono_now() < end)
    {
        char payload[256];
        (void)snprintf(payload, sizeof(payload),
            "{\"tracks\":[{\"drone_id\":\"W%d\",\"position\":{\"latitude\":"
            "%.5f,\"longitude\":-122.0}}]}", k % 15, 37.0 + 0.001 * (k % 15));
        (void)RadarTrackerModule_ingest_payload(
            &t, (const unsigned char *)payload, strlen(payload), false, 0.0);
        RadarTrackerModule_set_own_gps(&t, true, OWN_LAT + 1e-6 * (k % 7),
                                       true, OWN_LON, true, OWN_ALT, false,
                                       0.0);
        if (k % 50 == 0)
            atomic_store(&server.mode, (k / 50) % 2 ? MODE_CHUNKED : MODE_CL);
        if (k % 20 == 0)
            (void)RadarTrackerModule_purge_stale(&t, false, 0.0);
        ++k;
        sleep_sec(0.001);
    }
    atomic_store(&stop, true);
    for (i = 0; i < 4; ++i)
    {
        (void)pthread_join(readers[i], NULL);
        CHECK(args[i].errors == 0);
        CHECK(args[i].iterations > 10);
    }
    CHECK(RadarTrackerModule_get_rx_stats(&t, &st));
    CHECK(st.success_count > 3U);
    fprintf(stderr, "  concurrency: reader iterations %d/%d/%d/%d, "
            "polls %llu, ok %llu\n", args[0].iterations, args[1].iterations,
            args[2].iterations, args[3].iterations,
            (unsigned long long)st.poll_count,
            (unsigned long long)st.success_count);
    RadarTrackerModule_stop(&t);
    RadarTrackerModule_destroy(&t);

    /* ---- start/stop cycles ---- */
    {
        double worst = 0.0;
        int cycles = 0;
        /* Fresh instance every cycle. */
        for (i = 0; i < 25; ++i)
        {
            double t0;
            double dt;
            if (!RadarTrackerModule_init(&t, "127.0.0.1", server.port,
                                         "/tracks", 0.05, REQ_TIMEOUT, 5.0,
                                         100.0, "agl"))
            {
                CHECK(false);
                break;
            }
            set_own(&t);
            CHECK(RadarTrackerModule_start(&t));
            if (i % 5 == 0)
                (void)wait_two_success(&t, NULL);
            t0 = mono_now();
            RadarTrackerModule_stop(&t);
            dt = mono_now() - t0;
            if (dt > worst)
                worst = dt;
            RadarTrackerModule_stop(&t);
            RadarTrackerModule_destroy(&t);
            ++cycles;
        }
        /* Same instance restarted repeatedly. */
        CHECK(RadarTrackerModule_init(&t, "127.0.0.1", server.port, "/tracks",
                                      0.05, REQ_TIMEOUT, 5.0, 100.0, "agl"));
        for (i = 0; i < 25; ++i)
        {
            double t0;
            double dt;
            CHECK(RadarTrackerModule_start(&t));
            sleep_sec(0.002 * (i % 4));
            t0 = mono_now();
            RadarTrackerModule_stop(&t);
            dt = mono_now() - t0;
            if (dt > worst)
                worst = dt;
            ++cycles;
        }
        RadarTrackerModule_destroy(&t);
        fprintf(stderr, "  %d start/stop cycles, worst stop %.1f ms\n",
                cycles, worst * 1000.0);
        CHECK(cycles == 50);
        CHECK(worst < REQ_TIMEOUT + 0.5);
    }

    /* Start on a module that was never initialised fails without a thread;
       stop/destroy on it are harmless. */
    {
        RadarTrackerModule z;
        memset(&z, 0, sizeof(z));
        CHECK(!RadarTrackerModule_start(&z));
        CHECK(!z.rx_thread_started);
        RadarTrackerModule_stop(&z);
        RadarTrackerModule_destroy(&z);
        CHECK(!RadarTrackerModule_start(NULL));
        RadarTrackerModule_stop(NULL);
        RadarTrackerModule_destroy(NULL);
        CHECK(!RadarTrackerModule_is_fresh(NULL, 1.0));
        CHECK(!RadarTrackerModule_get_rx_stats(NULL, NULL));
    }
    server_stop(&server);
}

int main(void)
{
    fprintf(stderr, "[1] ingest/snapshot/expiry\n");
    test_ingest_and_snapshot();
    fprintf(stderr, "[2] HTTP end-to-end\n");
    test_http_end_to_end();
    fprintf(stderr, "[3] concurrency and start/stop cycles\n");
    test_concurrency();
    fprintf(stderr, "%d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0)
        fprintf(stderr, "PASS\n");
    return g_failures == 0 ? 0 : 1;
}
