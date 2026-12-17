#ifndef MAIN_DISPLAY_TRACKER_PUBLISH_H
#define MAIN_DISPLAY_TRACKER_PUBLISH_H
/* main.py tracker telemetry publishing: every camera telemetry snapshot goes
 * through TrackerControlProcessor (tracker_control.h) and the latest
 * measurement is published by a worker thread to [tracker_telemetry_publish]
 * like modules/tracker_telemetry_publisher.py.  This header uses plain types:
 * config_loader.h, multicast_telemetry.h and tracker_control.h define
 * conflicting TrackerOutputSettings / TrackerTelemetrySnapshot types. */
#include "config_loader.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct TrackerPublish TrackerPublish;

typedef struct
{
    uint64_t processed;     /* snapshots turned into measurements */
    uint64_t sent;          /* datagrams sent */
    uint64_t send_errors;   /* failed sends (retried after 50 ms) */
    bool has_last_send;
    double last_send_wall_ms;
} TrackerPublishStats;

#ifdef __cplusplus
extern "C" {
#endif

/* NULL with `error` set when the socket cannot be configured.  Only call when
 * [tracker_telemetry_publish] enabled is true. */
TrackerPublish *tracker_publish_create(const AppConfig *config, char *error,
                                       size_t error_capacity);
/* Camera receiver callback body: `snapshot` is the receiver's
 * TrackerTelemetrySnapshot (multicast_telemetry.h). */
void tracker_publish_process(TrackerPublish *publish, const void *snapshot,
                             int64_t md_rx_wallclock_us,
                             int64_t md_rx_monotonic_us);
void tracker_publish_get_stats(TrackerPublish *publish, TrackerPublishStats *out);
/* Stops the worker and closes the socket (NULL is ignored). */
void tracker_publish_destroy(TrackerPublish *publish);

#ifdef __cplusplus
}
#endif
#endif
