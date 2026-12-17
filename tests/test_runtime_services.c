/* Runtime services (main.h): ordered startup/shutdown, independent UDP
 * reception through the real receivers, snapshot freshness and concurrent
 * read-only snapshot access.  Uses tests/integration/synthetic.ini with
 * synthetic datagrams sent from this process over loopback multicast. */
#include "main.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

static double now_sec(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void sleep_sec(double s)
{
    struct timespec d = {(time_t)s, (long)((s - (double)(time_t)s) * 1e9)};
    nanosleep(&d, NULL);
}

static int sender_socket(void)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct in_addr iface;
    unsigned char loop = 1, ttl = 1;
    inet_pton(AF_INET, "127.0.0.1", &iface);
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &iface, sizeof(iface));
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop));
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    return fd;
}

static void send_to(int fd, const char *ip, int port, const char *payload)
{
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons((unsigned short)port);
    inet_pton(AF_INET, ip, &to.sin_addr);
    (void)sendto(fd, payload, strlen(payload), 0, (struct sockaddr *)&to, sizeof(to));
}

static void feed(int fd, const AppConfig *c, double pan)
{
    char text[512];
    snprintf(text, sizeof(text), "{\"type\":\"tracker_telemetry\",\"pan_deg\":%.2f,"
             "\"tilt_deg\":-1.5,\"lrf_range\":850,\"day_fov_deg\":3.25}", pan);
    send_to(fd, c->camera_telemetry.group_ip, c->camera_telemetry.port, text);
    send_to(fd, c->imu_telemetry.group_ip, c->imu_telemetry.port,
            "{\"topic\":\"ins/nav_para1\",\"body\":{\"euler_deg\":[1.5,-2.5,270.25],"
            "\"wgs84\":{\"lat\":19.2,\"lon\":84.8,\"alt_m\":6}}}");
    snprintf(text, sizeof(text), "{\"type\":\"continuous\",\"axis\":2,\"angle_feedback\":%d}",
             (int)(pan * 100));
    send_to(fd, c->drive_telemetry.group_ip, c->drive_telemetry.port, text);
    send_to(fd, c->panel_io.group_ip, c->panel_io.port,
            "{\"channel\":\"button_led\",\"type\":\"button_led_snapshot\","
            "\"buttons\":{\"Menu\":{\"id\":1,\"value\":1}}}");
    send_to(fd, "127.0.0.1", c->adsb.udp_port,
            "MSG,3,1,1,4CA2D6,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,"
            "35000,,,19.25,84.90,,,0,0,0,0\r\n");
}

static atomic_bool stop_readers;

static void *reader(void *context)
{
    MainServices *services = context;
    static MainDiagnostics diagnostics[4];
    static atomic_int slot;
    MainDiagnostics *mine = &diagnostics[atomic_fetch_add(&slot, 1) % 4];
    while (!atomic_load(&stop_readers))
    {
        main_services_snapshot(services, mine);
        VmSharedFrame *frame = main_services_acquire_frame(services);
        vm_shared_frame_unref(frame);
        if (mine->camera.state == MAIN_LINK_OK && !mine->camera_valid)
            ++failures;      /* fresh link must carry values */
        sleep_sec(0.001);    /* still ~100x the GUI's 10 Hz snapshot rate */
    }
    return NULL;
}

/* Freshness is measured from receive time, so wait until every queued
 * datagram has been processed (rx counters stop moving). */
static void wait_receivers_idle(MainServices *services)
{
    MainDiagnostics d;
    uint64_t last = UINT64_MAX;
    for (int stable = 0; stable < 3; )
    {
        main_services_snapshot(services, &d);
        uint64_t total = d.camera.rx_count + d.imu.rx_count + d.drive.rx_count +
                         d.panel.rx_count + d.adsb.rx_count;
        stable = total == last ? stable + 1 : 0;
        last = total;
        sleep_sec(0.1);
    }
}

int main(void)
{
    loadconfig loaded = load_app_config("tests/integration/synthetic.ini");
    char error[256];
    MainDiagnostics d;
    int fd;
    if (!loaded.success)
    {
        fprintf(stderr, "cannot load synthetic.ini: %s\n", loaded.error);
        return 1;
    }
    AppConfig config = loaded.config;
    CHECK(app_config_validate(&config, error, sizeof(error)));
    config.radar.port = 1;            /* nothing listens: proves error reporting */
    config.video.source_count = 1;    /* GStreamer pattern only */
    /* Under valgrind/sanitizers GStreamer is too slow for the timing checks;
     * MAIN_DISPLAY_TEST_NO_VIDEO=1 runs the telemetry services alone. */
    if (getenv("MAIN_DISPLAY_TEST_NO_VIDEO") != NULL)
        config.video.source_count = 0;
    fd = sender_socket();

    /* Repeated startup/shutdown in the required order. */
    for (int cycle = 0; cycle < 5; ++cycle)
    {
        MainServices *services = main_services_create(&config, error, sizeof(error));
        CHECK(services != NULL);
        if (services == NULL)
            return 1;
        CHECK(main_services_start(services, error, sizeof(error)));
        CHECK(main_services_start(services, error, sizeof(error))); /* idempotent */
        main_services_snapshot(services, &d);
        CHECK(d.radar.state != MAIN_LINK_OK && d.adsb.state != MAIN_LINK_ERROR);
        main_services_stop(services);
        main_services_stop(services);                                /* idempotent */
        main_services_destroy(services);
    }

    MainServices *services = main_services_create(&config, error, sizeof(error));
    CHECK(services != NULL && main_services_start(services, error, sizeof(error)));

    /* Before any data: running receivers report NO DATA, never OK. */
    main_services_snapshot(services, &d);
    CHECK(d.camera.state == MAIN_LINK_NO_DATA && !d.camera_valid);
    CHECK(d.imu.state == MAIN_LINK_NO_DATA && d.drive.state == MAIN_LINK_NO_DATA);

    /* Independent reception of each feed. */
    double deadline = now_sec() + 3.0;
    while (now_sec() < deadline)
    {
        feed(fd, &config, 12.5);
        sleep_sec(0.05);
        main_services_poll(services);
        main_services_snapshot(services, &d);
        if (d.camera.state == MAIN_LINK_OK && d.imu.state == MAIN_LINK_OK &&
            d.drive.state == MAIN_LINK_OK && d.panel.state == MAIN_LINK_OK &&
            d.adsb_total > 0)
            break;
    }
    CHECK(d.camera.state == MAIN_LINK_OK && d.camera_valid);
    CHECK(d.camera_pan_deg > 12.4 && d.camera_pan_deg < 12.6);
    CHECK(d.imu.state == MAIN_LINK_OK && d.imu_has_attitude);
    CHECK(d.imu_heading_deg > 270.2 && d.imu_heading_deg < 270.3);
    CHECK(d.imu_has_position);
    CHECK(d.drive.state == MAIN_LINK_OK && d.drive_valid);
    CHECK(d.drive_pan_deg > 12.4 && d.drive_pan_deg < 12.6);
    CHECK(d.panel.state == MAIN_LINK_OK && d.panel_input_count == 1 && d.panel_active_count == 1);
    CHECK(d.adsb.state == MAIN_LINK_OK && d.adsb_total == 1);
    CHECK(d.adsb_listed == 1 && strcmp(d.adsb_tracks[0].id, "4CA2D6") == 0);
    CHECK(d.adsb_tracks[0].has_altitude);
    CHECK(d.radar.state == MAIN_LINK_NO_DATA && d.radar.detail[0] != '\0');
    printf("radar link while unreachable: %s (%s)\n", main_link_state_name(d.radar.state),
           d.radar.detail);

    /* Concurrent read-only snapshots while feeds keep arriving. */
    {
        pthread_t threads[4];
        atomic_store(&stop_readers, false);
        for (int i = 0; i < 4; ++i)
            CHECK(pthread_create(&threads[i], NULL, reader, services) == 0);
        for (int i = 0; i < 30; ++i)
        {
            feed(fd, &config, 10.0 + i);
            sleep_sec(0.03);
        }
        atomic_store(&stop_readers, true);
        for (int i = 0; i < 4; ++i)
            pthread_join(threads[i], NULL);
    }
    wait_receivers_idle(services);

    /* Freshness: camera (300 ms) and IMU (1 s) go stale; drive (2 s) later. */
    sleep_sec(1.3);
    main_services_snapshot(services, &d);
    CHECK(d.camera.state == MAIN_LINK_STALE && !d.camera_valid);
    CHECK(d.imu.state == MAIN_LINK_STALE && !d.imu_valid);
    CHECK(d.drive.state == MAIN_LINK_OK);
    sleep_sec(1.0);
    main_services_snapshot(services, &d);
    CHECK(d.drive.state == MAIN_LINK_STALE && !d.drive_valid);
    CHECK(d.camera.age_sec > 2.0);

    main_services_stop(services);
    main_services_snapshot(services, &d);
    CHECK(d.camera.state == MAIN_LINK_ERROR);   /* stopped receivers are not "OK" */
    main_services_destroy(services);
    close(fd);
    if (failures == 0)
        printf("test_runtime_services: PASS\n");
    return failures == 0 ? 0 : 1;
}
