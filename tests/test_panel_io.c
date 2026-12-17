/*
 * Standalone test for src/panel_io.c (receive/diagnostic side only).
 *
 * Build:
 *   gcc -std=c11 -Wall -Wextra -pthread -Iinclude -D_DEFAULT_SOURCE \
 *       -D_POSIX_C_SOURCE=200809L tests/test_panel_io.c src/panel_io.c \
 *       -lm -o /tmp/test_panel_io
 */
#include "panel_io.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

#define TEST_GROUP "239.255.42.77"

static int64_t monotonic_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void sleep_ms(int ms)
{
    struct timespec delay = {ms / 1000, (long)(ms % 1000) * 1000000L};
    while (nanosleep(&delay, &delay) != 0)
        ;
}

static PanelIoIngestResult ingest(PanelIoController *c, const char *text)
{
    return PanelIoController_ingest_datagram(c, text, strlen(text));
}

static const char *VALID =
    "{\"channel\":\" button_led \",\"type\":\"button_led_snapshot\","
    "\"buttons\":{\"Fire Arm\":{\"id\":1,\"value\":true},"
    "\" mode \":{\"id\":\"2\",\"value\":\"3\"},"
    "\"bad\":{\"id\":\"x\",\"value\":1},"
    "\"noval\":{\"id\":4},"
    "\"notobj\":5},"
    "\"switches\":{\"S1\":{\"id\":10,\"value\":2.9},"
    "\"S2\":{\"id\":11,\"value\":null}},"
    "\"knobs\":{\"K\\u00e9\":{\"id\":20,\"value\":-7}}}";

static void test_lifecycle_without_start(void)
{
    PanelIoController c;
    PanelIoController zero;
    memset(&zero, 0, sizeof(zero));
    PanelIoController_stop(&zero);       /* never initialised: no-op */
    PanelIoController_destroy(&zero);
    PanelIoController_stop(NULL);
    PanelIoController_destroy(NULL);

    CHECK(PanelIoController_init_default(&c));
    PanelIoController_stop(&c);
    PanelIoController_stop(&c);          /* idempotent */
    PanelIoController_destroy(&c);
    PanelIoController_destroy(&c);       /* idempotent */
}

static void test_parsing_and_stats(void)
{
    PanelIoController c;
    PanelSnapshot snap;
    PanelIoStats stats;
    const PanelElementState *e;
    int64_t now;

    CHECK(PanelIoController_init(&c, TEST_GROUP, 50999, "  ", 1500));
    CHECK(strcmp(c.iface, "") == 0);

    CHECK(PanelIoController_snapshot(&c, &snap));
    CHECK(!snap.connected);
    CHECK(snap.description != NULL &&
          strncmp(snap.description, "WAITING " TEST_GROUP ":50999", 28) == 0);
    PanelSnapshot_destroy(&snap);
    CHECK(PanelIoController_age_ms(&c, PanelIoController_now_ms()) == -1);
    CHECK(!PanelIoController_is_connected(&c, PanelIoController_now_ms()));

    CHECK(ingest(&c, VALID) == PANEL_IO_INGEST_ACCEPTED);
    CHECK(PanelIoController_snapshot(&c, &snap));
    CHECK(snap.connected);
    CHECK(strncmp(snap.description, "CONNECTED ", 10) == 0);
    CHECK(snap.inputs_by_id_count == 6);
    e = PanelSnapshot_get_by_id(&snap, 1);
    CHECK(e != NULL && e->value == 1 && strcmp(e->name, "Fire Arm") == 0);
    e = PanelSnapshot_get_by_name(&snap, "  fire arm ");
    CHECK(e != NULL && e->id == 1);
    e = PanelSnapshot_get_by_name(&snap, "MODE");
    CHECK(e != NULL && e->id == 2 && e->value == 3);
    CHECK(PanelSnapshot_get_by_id(&snap, 4) != NULL &&
          PanelSnapshot_get_by_id(&snap, 4)->value == 0);
    CHECK(PanelSnapshot_get_by_id(&snap, 10)->value == 2);
    CHECK(PanelSnapshot_get_by_id(&snap, 11)->value == 0);
    e = PanelSnapshot_get_by_id(&snap, 20);
    CHECK(e != NULL && e->value == -7 && strcmp(e->name, "K\xc3\xa9") == 0);
    CHECK(PanelSnapshot_get_by_name(&snap, "bad") == NULL);
    CHECK(PanelSnapshot_get_by_name(&snap, "notobj") == NULL);
    PanelSnapshot_destroy(&snap);
    PanelSnapshot_destroy(&snap);        /* safe twice */

    /* Ignored: valid JSON, wrong channel/type. */
    CHECK(ingest(&c, "{\"channel\":\"other\",\"type\":\"button_led_snapshot\"}")
          == PANEL_IO_INGEST_IGNORED);
    CHECK(ingest(&c, "{\"channel\":\"button_led\",\"type\":\"button_led\"}")
          == PANEL_IO_INGEST_IGNORED);
    CHECK(ingest(&c, "{\"channel\":5,\"type\":\"button_led_snapshot\"}")
          == PANEL_IO_INGEST_IGNORED);

    /* Malformed. */
    CHECK(ingest(&c, "{") == PANEL_IO_INGEST_PARSE_ERROR);
    CHECK(ingest(&c, "not json") == PANEL_IO_INGEST_PARSE_ERROR);
    CHECK(ingest(&c, "[1,2]") == PANEL_IO_INGEST_PARSE_ERROR);
    CHECK(ingest(&c, "{}x") == PANEL_IO_INGEST_PARSE_ERROR);
    CHECK(ingest(&c, "{\"a\":\"\xff\"}") == PANEL_IO_INGEST_PARSE_ERROR);
    CHECK(ingest(&c, "{\"a\":01}") == PANEL_IO_INGEST_PARSE_ERROR);
    CHECK(PanelIoController_ingest_datagram(&c, NULL, 0) ==
          PANEL_IO_INGEST_PARSE_ERROR);
    CHECK(PanelIoController_ingest_datagram(&c, NULL, 4) ==
          PANEL_IO_INGEST_INVALID_ARGUMENT);
    CHECK(PanelIoController_ingest_datagram(NULL, "{}", 2) ==
          PANEL_IO_INGEST_INVALID_ARGUMENT);
    {
        /* Nesting deeper than the parser limit must be rejected safely. */
        char deep[600];
        size_t i;
        size_t n = 0;
        deep[n++] = '{';
        memcpy(deep + n, "\"a\":", 4);
        n += 4;
        for (i = 0; i < 250; ++i)
            deep[n++] = '[';
        for (i = 0; i < 250; ++i)
            deep[n++] = ']';
        deep[n++] = '}';
        CHECK(PanelIoController_ingest_datagram(&c, deep, n) ==
              PANEL_IO_INGEST_PARSE_ERROR);
    }

    /* Malformed input must not have disturbed the last good state. */
    CHECK(PanelIoController_snapshot(&c, &snap));
    CHECK(snap.inputs_by_id_count == 6);
    PanelSnapshot_destroy(&snap);

    now = PanelIoController_now_ms();
    CHECK(PanelIoController_get_stats(&c, now, &stats));
    CHECK(stats.rx_datagrams == 1 + 3 + 8);
    CHECK(stats.rx_snapshots == 1);
    CHECK(stats.rx_ignored == 3);
    CHECK(stats.rx_parse_errors == 8);
    CHECK(stats.rx_socket_errors == 0);
    CHECK(stats.input_count == 6);
    CHECK(stats.connected);
    CHECK(stats.age_ms >= 0 && stats.age_ms < 1000);
    CHECK(!stats.running);
    CHECK(stats.last_error[0] != '\0');
    CHECK(stats.has_last_error_time_ms);
    {
        char text[256];
        CHECK(PanelIoController_last_error(&c, text, sizeof(text)));
        CHECK(strstr(text, "Malformed") != NULL);
    }

    /* Staleness helper vs explicit clock. */
    CHECK(PanelIoController_is_connected(&c, stats.last_rx_time_ms + 1500));
    CHECK(!PanelIoController_is_connected(&c, stats.last_rx_time_ms + 1501));
    CHECK(PanelIoController_age_ms(&c, stats.last_rx_time_ms + 42) == 42);

    PanelIoController_reset_stats(&c);
    CHECK(PanelIoController_get_stats(&c, now, &stats));
    CHECK(stats.rx_datagrams == 0 && stats.rx_parse_errors == 0 &&
          stats.last_error[0] == '\0' && stats.input_count == 6);
    CHECK(!PanelIoController_last_error(&c, NULL, 0));
    CHECK(!PanelIoController_get_stats(&c, now, NULL));
    CHECK(!PanelIoController_get_stats(NULL, now, &stats));

    PanelIoController_destroy(&c);
}

static void test_staleness_real_time(void)
{
    PanelIoController c;
    PanelSnapshot snap;
    CHECK(PanelIoController_init(&c, TEST_GROUP, 50998, "", 100));
    CHECK(ingest(&c, VALID) == PANEL_IO_INGEST_ACCEPTED);
    CHECK(PanelIoController_is_connected(&c, PanelIoController_now_ms()));
    sleep_ms(180);
    CHECK(!PanelIoController_is_connected(&c, PanelIoController_now_ms()));
    CHECK(PanelIoController_snapshot(&c, &snap));
    CHECK(!snap.connected);
    CHECK(strncmp(snap.description, "STALE ", 6) == 0);
    CHECK(snap.inputs_by_id_count == 6); /* stale keeps last inputs */
    PanelSnapshot_destroy(&snap);
    CHECK(ingest(&c, VALID) == PANEL_IO_INGEST_ACCEPTED);
    CHECK(PanelIoController_is_connected(&c, PanelIoController_now_ms()));
    PanelIoController_destroy(&c);
}

/* ---- concurrent snapshots vs ingest ---- */

typedef struct
{
    PanelIoController *controller;
    atomic_int stop;
    int inconsistent;
    atomic_long snapshots;
} ReaderArgs;

static void *reader_thread(void *opaque)
{
    ReaderArgs *args = (ReaderArgs *)opaque;
    while (!args->stop)
    {
        PanelSnapshot snap;
        PanelIoStats stats;
        if (!PanelIoController_snapshot(args->controller, &snap))
        {
            ++args->inconsistent;
            continue;
        }
        if (snap.inputs_by_id_count != 0)
        {
            size_t i;
            int first = snap.inputs_by_id[0].value;
            if (snap.inputs_by_id_count != 3 || snap.inputs_by_name_count != 3)
                ++args->inconsistent;
            for (i = 0; i < snap.inputs_by_id_count; ++i)
                if (snap.inputs_by_id[i].value != first ||
                    snap.inputs_by_name[i].value != first ||
                    snap.inputs_by_id[i].name == NULL)
                    ++args->inconsistent;
        }
        PanelSnapshot_destroy(&snap);
        (void)PanelIoController_get_stats(args->controller,
                                          PanelIoController_now_ms(), &stats);
        ++args->snapshots;
    }
    return NULL;
}

static void test_concurrent_snapshots(void)
{
    PanelIoController c;
    pthread_t threads[4];
    ReaderArgs args[4];
    int i;
    PanelIoStats stats;
    CHECK(PanelIoController_init(&c, TEST_GROUP, 50997, "", 1500));
    for (i = 0; i < 4; ++i)
    {
        args[i].controller = &c;
        args[i].stop = 0;
        args[i].inconsistent = 0;
        args[i].snapshots = 0;
        CHECK(pthread_create(&threads[i], NULL, reader_thread, &args[i]) == 0);
    }
    for (i = 0; i < 3000; ++i)
    {
        char text[256];
        snprintf(text, sizeof(text),
                 "{\"channel\":\"button_led\",\"type\":\"button_led_snapshot\","
                 "\"buttons\":{\"A\":{\"id\":1,\"value\":%d}},"
                 "\"switches\":{\"B\":{\"id\":2,\"value\":%d}},"
                 "\"knobs\":{\"C\":{\"id\":3,\"value\":%d}}}", i, i, i);
        CHECK(ingest(&c, text) == PANEL_IO_INGEST_ACCEPTED);
        if (i % 7 == 0)
            CHECK(ingest(&c, "{broken") == PANEL_IO_INGEST_PARSE_ERROR);
    }
    /* Slow schedulers (valgrind) may not have run every reader yet. */
    for (i = 0; i < 4; ++i)
    {
        int waited = 0;
        while (atomic_load(&args[i].snapshots) == 0 && waited++ < 5000)
            sleep_ms(1);
    }
    for (i = 0; i < 4; ++i)
    {
        args[i].stop = 1;
        pthread_join(threads[i], NULL);
        CHECK(args[i].inconsistent == 0);
        CHECK(args[i].snapshots > 0);
    }
    CHECK(PanelIoController_get_stats(&c, PanelIoController_now_ms(), &stats));
    CHECK(stats.rx_snapshots == 3000);
    CHECK(stats.rx_parse_errors == 429);
    PanelIoController_destroy(&c);
}

/* ---- start/stop and real UDP ---- */

static void test_start_failures(void)
{
    PanelIoController c;
    char text[256];
    CHECK(PanelIoController_init(&c, "10.1.2.3", 50996, "", 1500));
    CHECK(!PanelIoController_start(&c));
    CHECK(c.rx_sock == PANEL_INVALID_SOCKET && c.tx_sock == PANEL_INVALID_SOCKET);
    CHECK(!c.running && !c.rx_thread_started);
    CHECK(PanelIoController_last_error(&c, text, sizeof(text)));
    CHECK(strstr(text, "group") != NULL);
    PanelIoController_stop(&c);
    PanelIoController_destroy(&c);

    CHECK(PanelIoController_init(&c, TEST_GROUP, 70000, "", 1500));
    CHECK(!PanelIoController_start(&c));
    PanelIoController_destroy(&c);

    CHECK(PanelIoController_init(&c, TEST_GROUP, 50996, "not-an-ip", 1500));
    CHECK(!PanelIoController_start(&c));
    CHECK(c.rx_sock == PANEL_INVALID_SOCKET);
    PanelIoController_destroy(&c);

    CHECK(!PanelIoController_init(&c, "239.255.255.255.255.255", 1, "", 1));
    CHECK(c.error[0] != '\0');
    PanelIoController_destroy(&c);
    CHECK(!PanelIoController_start(NULL));
}

static int send_datagram(int port, const char *iface, const char *text)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in target;
    unsigned char loop = 1;
    unsigned char ttl = 0;
    int ok;
    if (sock < 0)
        return 0;
    (void)setsockopt(sock, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));
    (void)setsockopt(sock, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    if (iface != NULL)
    {
        struct in_addr address;
        inet_pton(AF_INET, iface, &address);
        (void)setsockopt(sock, IPPROTO_IP, IP_MULTICAST_IF, &address,
                         sizeof(address));
    }
    memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    target.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, TEST_GROUP, &target.sin_addr);
    ok = sendto(sock, text, strlen(text), 0, (struct sockaddr *)&target,
                sizeof(target)) >= 0;
    close(sock);
    return ok;
}

static void test_start_stop_cycles_and_udp(void)
{
    PanelIoController c;
    int port = 40000 + (int)(getpid() % 20000);
    int cycle;
    int64_t worst = 0;
    PanelIoStats stats;

    CHECK(PanelIoController_init(&c, TEST_GROUP, port, "", 1500));
    if (!PanelIoController_start(&c))
    {
        char text[256];
        PanelIoController_last_error(&c, text, sizeof(text));
        printf("SKIP: multicast receive unavailable (%s)\n", text);
        PanelIoController_destroy(&c);
        return;
    }
    CHECK(PanelIoController_start(&c)); /* already running: no-op true */
    PanelIoController_stop(&c);
    PanelIoController_stop(&c);

    for (cycle = 0; cycle < 25; ++cycle)
    {
        int64_t begin;
        int64_t elapsed;
        CHECK(PanelIoController_start(&c));
        CHECK(c.running && c.rx_thread_started);
        if (cycle % 5 == 0)
            sleep_ms(30); /* let the thread block inside recvfrom */
        begin = monotonic_ms();
        PanelIoController_stop(&c);
        elapsed = monotonic_ms() - begin;
        if (elapsed > worst)
            worst = elapsed;
        CHECK(elapsed < 500);
        CHECK(!c.running && !c.rx_thread_started);
        CHECK(c.rx_sock == PANEL_INVALID_SOCKET);
    }
    printf("start/stop: 25 cycles, worst stop %lld ms\n", (long long)worst);

    /* Real datagrams over multicast loopback (best effort). */
    CHECK(PanelIoController_start(&c));
    {
        int received = 0;
        int attempt;
        for (attempt = 0; attempt < 20 && !received; ++attempt)
        {
            (void)send_datagram(port, attempt % 2 ? "127.0.0.1" : NULL, VALID);
            (void)send_datagram(port, attempt % 2 ? "127.0.0.1" : NULL, "garbage");
            sleep_ms(50);
            PanelIoController_get_stats(&c, PanelIoController_now_ms(), &stats);
            received = stats.rx_snapshots > 0;
        }
        if (!received)
            printf("SKIP: multicast loopback delivered no datagrams\n");
        else
        {
            PanelSnapshot snap;
            sleep_ms(100);
            PanelIoController_get_stats(&c, PanelIoController_now_ms(), &stats);
            CHECK(stats.connected);
            CHECK(stats.running);
            CHECK(stats.rx_datagrams >= 2);
            CHECK(stats.rx_parse_errors >= 1);
            CHECK(PanelIoController_snapshot(&c, &snap));
            CHECK(snap.connected && snap.inputs_by_id_count == 6);
            PanelSnapshot_destroy(&snap);
            printf("udp: %llu datagrams, %llu snapshots, %llu parse errors\n",
                   (unsigned long long)stats.rx_datagrams,
                   (unsigned long long)stats.rx_snapshots,
                   (unsigned long long)stats.rx_parse_errors);
        }
    }
    PanelIoController_destroy(&c); /* destroy while running */

    /* Interface join fallback: TEST-NET address is not local. */
    CHECK(PanelIoController_init(&c, TEST_GROUP, port, "192.0.2.1", 1500));
    if (PanelIoController_start(&c))
    {
        CHECK(PanelIoController_get_stats(&c, PanelIoController_now_ms(), &stats));
        CHECK(stats.iface_join_fallback);
        CHECK(strstr(stats.last_error, "INADDR_ANY") != NULL);
        PanelIoController_stop(&c);
    }
    else
        printf("SKIP: iface fallback join not possible here\n");
    PanelIoController_destroy(&c);
}

int main(void)
{
    test_lifecycle_without_start();
    test_parsing_and_stats();
    test_staleness_real_time();
    test_concurrent_snapshots();
    test_start_failures();
    test_start_stop_cycles_and_udp();
    if (failures != 0)
    {
        fprintf(stderr, "test_panel_io: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_panel_io: PASS\n");
    return 0;
}
