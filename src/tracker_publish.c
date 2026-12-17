/* main.py tracker telemetry publishing path:
 *   CameraMulticastTelemetryReceiver(on_tracker_snapshot=
 *       TrackerControlProcessor(TrackerTelemetryPublisher).process_snapshot)
 * The C receiver's snapshot is converted to tracker_control.h's input type,
 * TrackerControlProcessor builds the RelativeAngleMeasurement, and a worker
 * thread publishes the latest one (modules/tracker_telemetry_publisher.py
 * _worker_loop) as measurement_to_payload() JSON.
 *
 * This is the only unit that sees all three headers; their clashing type
 * names are renamed locally (types only, so linking is unaffected). */
#include "tracker_publish.h"            /* config_loader.h: TrackerOutputSettings */
#define TrackerOutputSettings TcTrackerOutputSettings
#include "tracker_control.h"
#undef TrackerOutputSettings
#define TrackerTelemetrySnapshot MtTrackerTelemetrySnapshot
#include "multicast_telemetry.h"
#undef TrackerTelemetrySnapshot

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

struct TrackerPublish
{
    TrackerControlProcessor processor;
    TrackerMeasurementMailbox mailbox;
    int sock;
    struct sockaddr_in destination;
    pthread_t thread;
    bool thread_started;
    pthread_mutex_t lock;
    pthread_cond_t wake;
    bool wake_pending, stop;
    TrackerPublishStats stats;
};

static double wall_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1e6;
}

/* TrackerTelemetryPublisher.submit_measurement(): mailbox + wake the worker. */
static bool submit_measurement(void *context, const RelativeAngleMeasurement *measurement)
{
    TrackerPublish *publish = context;
    uint64_t version;
    if (!tracker_measurement_mailbox_submit(&publish->mailbox, measurement, &version))
        return false;
    pthread_mutex_lock(&publish->lock);
    publish->wake_pending = true;
    pthread_cond_signal(&publish->wake);
    pthread_mutex_unlock(&publish->lock);
    return true;
}

/* _send_measurement(): measurement_to_payload() compact JSON in one datagram. */
static bool send_measurement(TrackerPublish *publish, const RelativeAngleMeasurement *measurement)
{
    char *data = NULL;
    size_t length = 0U;
    FILE *stream = open_memstream(&data, &length);
    bool ok;
    if (stream == NULL)
        return false;
    ok = tracker_measurement_to_payload_json(measurement, stream);
    ok = fclose(stream) == 0 && ok;
    ok = ok && sendto(publish->sock, data, length, 0, (const struct sockaddr *)&publish->destination,
                      sizeof(publish->destination)) == (ssize_t)length;
    free(data);
    return ok;
}

/* _worker_loop(): publish the latest pending measurement; wait up to 0.5 s
 * when there is none; retry after 50 ms when a send fails. */
static void *worker(void *argument)
{
    TrackerPublish *publish = argument;
    for (;;)
    {
        RelativeAngleMeasurement measurement;
        bool has_measurement = false;
        uint64_t version = 0U;
        pthread_mutex_lock(&publish->lock);
        bool stop = publish->stop;
        pthread_mutex_unlock(&publish->lock);
        if (stop)
            break;
        if (!tracker_measurement_mailbox_take_pending(&publish->mailbox, &measurement,
                                                      &has_measurement, &version) ||
            !has_measurement)
        {
            struct timespec deadline;
            clock_gettime(CLOCK_REALTIME, &deadline);
            deadline.tv_nsec += 500000000L;
            if (deadline.tv_nsec >= 1000000000L)
            {
                deadline.tv_sec += 1;
                deadline.tv_nsec -= 1000000000L;
            }
            pthread_mutex_lock(&publish->lock);
            if (!publish->wake_pending && !publish->stop)
                (void)pthread_cond_timedwait(&publish->wake, &publish->lock, &deadline);
            publish->wake_pending = false;
            pthread_mutex_unlock(&publish->lock);
            continue;
        }
        bool sent = send_measurement(publish, &measurement);
        pthread_mutex_lock(&publish->lock);
        if (sent)
        {
            ++publish->stats.sent;
            publish->stats.has_last_send = true;
            publish->stats.last_send_wall_ms = wall_ms();
        }
        else
            ++publish->stats.send_errors;
        pthread_mutex_unlock(&publish->lock);
        if (sent)
            (void)tracker_measurement_mailbox_mark_published(&publish->mailbox, version);
        else
        {
            struct timespec pause = {0, 50000000L};
            nanosleep(&pause, NULL);
        }
    }
    return NULL;
}

TrackerPublish *tracker_publish_create(const AppConfig *config, char *error, size_t error_capacity)
{
    const TrackerTelemetryPublishSettings *cfg = &config->tracker_telemetry_publish;
    const TrackerOutputSettings *output = &config->tracker_output;
    /* The [tracker_output] fields TrackerControlProcessor uses. */
    TcTrackerOutputSettings settings = {
        output->pixel_deadband_px, output->pixel_hold_band_px, output->angular_deadband_deg,
        output->max_pan_error_deg, output->max_tilt_error_deg, output->max_measurement_jump_deg,
        output->reject_impossible_angular_jump, output->tracker_pan_invert,
        output->tracker_tilt_invert};
    TrackerPublish *publish = calloc(1U, sizeof(*publish));
    int ttl = cfg->ttl < 0 ? 0 : (cfg->ttl > 255 ? 255 : cfg->ttl);
    unsigned char loop = cfg->loopback ? 1U : 0U;
    if (publish == NULL)
    {
        (void)snprintf(error, error_capacity, "out of memory");
        return NULL;
    }
    publish->sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    memset(&publish->destination, 0, sizeof(publish->destination));
    publish->destination.sin_family = AF_INET;
    publish->destination.sin_port = htons((uint16_t)cfg->port);
    /* TrackerTelemetryPublisher.__post_init__(): TTL, loopback, outgoing iface. */
    if (publish->sock < 0 ||
        inet_pton(AF_INET, cfg->group_ip, &publish->destination.sin_addr) != 1 ||
        setsockopt(publish->sock, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl)) != 0 ||
        setsockopt(publish->sock, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop)) != 0)
    {
        (void)snprintf(error, error_capacity, "socket setup for %s:%d failed: %s", cfg->group_ip,
                       cfg->port, strerror(errno));
        goto fail;
    }
    if (cfg->iface[0] != '\0')
    {
        struct in_addr interface_address;
        if (inet_pton(AF_INET, cfg->iface, &interface_address) != 1 ||
            setsockopt(publish->sock, IPPROTO_IP, IP_MULTICAST_IF, &interface_address,
                       sizeof(interface_address)) != 0)
        {
            (void)snprintf(error, error_capacity, "IP_MULTICAST_IF %s failed", cfg->iface);
            goto fail;
        }
    }
    if (!tracker_measurement_mailbox_init(&publish->mailbox))
    {
        (void)snprintf(error, error_capacity, "tracker mailbox initialisation failed");
        goto fail;
    }
    if (!tracker_control_processor_init(&publish->processor, submit_measurement, publish, &settings))
    {
        tracker_measurement_mailbox_destroy(&publish->mailbox);
        (void)snprintf(error, error_capacity, "tracker control initialisation failed");
        goto fail;
    }
    pthread_mutex_init(&publish->lock, NULL);
    pthread_cond_init(&publish->wake, NULL);
    publish->thread_started = pthread_create(&publish->thread, NULL, worker, publish) == 0;
    if (!publish->thread_started)
    {
        (void)snprintf(error, error_capacity, "publisher thread start failed");
        tracker_publish_destroy(publish);
        return NULL;
    }
    return publish;
fail:
    if (publish->sock >= 0)
        close(publish->sock);
    free(publish);
    return NULL;
}

static TrackerInputIdentifier identifier(MtValue value)
{
    TrackerInputIdentifier out = {TRACKER_ID_INTEGER, {.integer = 0}};
    double number;
    if (value.present && value.json != NULL && value.json->type == MT_JSON_STRING)
    {
        out.kind = TRACKER_ID_STRING;
        out.value.string = value.json->as.text;
    }
    else if (value.present && mt_json_as_double(value.json, &number))
        out.value.integer = (int64_t)number;
    return out;
}

static double optional_double(MtValue value)
{
    double number = 0.0;
    return value.present && mt_json_as_double(value.json, &number) ? number : 0.0;
}

/* The receiver's snapshot -> tracker_control.h input, field by field. */
void tracker_publish_process(TrackerPublish *publish, const void *raw, int64_t md_rx_wallclock_us,
                             int64_t md_rx_monotonic_us)
{
    const MtTrackerTelemetrySnapshot *s = raw;
    TrackerTelemetrySnapshot in;
    if (publish == NULL || s == NULL)
        return;
    memset(&in, 0, sizeof(in));
    if (s->tracker_valid.present && s->tracker_valid.json != NULL &&
        s->tracker_valid.json->type == MT_JSON_BOOL)
    {
        in.has_tracker_valid = true;
        in.tracker_valid = s->tracker_valid.json->as.boolean;
    }
    in.active = s->active;
    in.track_cam_id = s->track_cam_id;
    in.tracker_ret_x = s->tracker_ret_x;
    in.tracker_ret_y = s->tracker_ret_y;
    in.tracker_bb_w = s->tracker_bb_w;
    in.tracker_bb_h = s->tracker_bb_h;
    in.thermal_ret_x = s->thermal_ret_x;
    in.thermal_ret_y = s->thermal_ret_y;
    in.low_light_ret_x = s->low_light_ret_x;
    in.low_light_ret_y = s->low_light_ret_y;
    in.day_ret_x = s->day_ret_x;
    in.day_ret_y = s->day_ret_y;
    in.thermal_fov_deg = s->thermal_fov_deg;
    in.low_light_fov_deg = s->low_light_fov_deg;
    in.day_fov_deg = s->day_fov_deg;
    in.tracker_confidence = optional_double(s->tracker_confidence);
    in.camera_source_sequence_synthetic = s->camera_source_sequence_synthetic;
    in.camera_source_sequence = s->camera_source_sequence;
    in.tracker_frame_id = (int64_t)optional_double(s->tracker_frame_id);
    in.owl_packet_sequence = s->owl_packet_sequence;
    in.owl_boot_id = identifier(s->owl_boot_id);
    in.source_event_id = identifier(s->source_event_id);
    in.camera_timestamp_us = s->camera_timestamp_us;
    in.camera_to_owl_raw_offset_us = s->camera_to_owl_raw_offset_us;
    in.camera_to_owl_min_offset_us = s->camera_to_owl_min_offset_us;
    in.camera_to_owl_excess_delay_us = s->camera_to_owl_excess_delay_us;
    in.camera_clock_drift_ppm = s->camera_clock_drift_ppm;
    in.owl_rx_wallclock_us = s->owl_rx_wallclock_us;
    in.owl_tx_wallclock_us = s->owl_tx_wallclock_us;
    in.owl_timestamp_us = s->owl_timestamp_us;
    in.camera_timestamp_parse_valid = s->camera_timestamp_parse_valid;
    in.camera_timestamp_range_valid = s->camera_timestamp_range_valid;
    in.camera_timestamp_clock_valid = s->camera_timestamp_clock_valid;
    in.timestamp_sequence_valid = s->timestamp_sequence_valid;
    in.tracker_camera_key = s->tracker_camera_key.present && s->tracker_camera_key.json != NULL &&
        s->tracker_camera_key.json->type == MT_JSON_STRING ? s->tracker_camera_key.json->as.text : "";
    if (tracker_control_processor_process_snapshot(&publish->processor, &in, md_rx_wallclock_us,
                                                   md_rx_monotonic_us))
    {
        pthread_mutex_lock(&publish->lock);
        ++publish->stats.processed;
        pthread_mutex_unlock(&publish->lock);
    }
}

void tracker_publish_get_stats(TrackerPublish *publish, TrackerPublishStats *out)
{
    memset(out, 0, sizeof(*out));
    if (publish == NULL)
        return;
    pthread_mutex_lock(&publish->lock);
    *out = publish->stats;
    pthread_mutex_unlock(&publish->lock);
}

void tracker_publish_destroy(TrackerPublish *publish)
{
    if (publish == NULL)
        return;
    if (publish->thread_started)
    {
        pthread_mutex_lock(&publish->lock);
        publish->stop = true;
        pthread_cond_signal(&publish->wake);
        pthread_mutex_unlock(&publish->lock);
        pthread_join(publish->thread, NULL);
    }
    tracker_control_processor_destroy(&publish->processor);
    tracker_measurement_mailbox_destroy(&publish->mailbox);
    pthread_cond_destroy(&publish->wake);
    pthread_mutex_destroy(&publish->lock);
    if (publish->sock >= 0)
        close(publish->sock);
    free(publish);
}
