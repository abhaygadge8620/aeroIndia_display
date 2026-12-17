#ifndef MAIN_DISPLAY_TRACKER_TELEMETRY_PUBLISHER_H
#define MAIN_DISPLAY_TRACKER_TELEMETRY_PUBLISHER_H

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <errno.h>

#include <arpa/inet.h>

#include <netinet/in.h>

#include <pthread.h>

#include <sys/socket.h>

#include <time.h>

#include <unistd.h>

#define TRACKER_PUBLISHER_INVALID_SOCKET (-1)

#define TRACKER_PUBLISHER_REASON_CAPACITY 256U

#define TRACKER_PUBLISHER_ID_CAPACITY 256U

#define TRACKER_PUBLISHER_SOURCE "main_display_tracker_tx"

typedef int TrackerPublisherSocket;

typedef pthread_mutex_t TrackerPublisherMutex;

typedef pthread_cond_t TrackerPublisherCondition;

typedef pthread_t TrackerPublisherThread;

typedef enum
{
    TRACKER_PUBLISHER_ID_INTEGER,
    TRACKER_PUBLISHER_ID_STRING,
    TRACKER_PUBLISHER_ID_NULL
} TrackerPublisherIdentifierKind;

typedef struct
{
    TrackerPublisherIdentifierKind kind;
    union
    {
        int64_t integer;
        char string[TRACKER_PUBLISHER_ID_CAPACITY];
    } value;
} TrackerPublisherIdentifier;

typedef struct
{
    int schema_version;
    int64_t md_measurement_id;
    int64_t camera_source_sequence;
    bool camera_source_sequence_synthetic;
    int64_t owl_packet_sequence;
    TrackerPublisherIdentifier owl_boot_id;
    TrackerPublisherIdentifier source_event_id;
    int64_t camera_timestamp_us;
    int64_t camera_to_owl_raw_offset_us;
    int64_t camera_to_owl_min_offset_us;
    int64_t camera_to_owl_excess_delay_us;
    double camera_clock_drift_ppm;
    int64_t owl_rx_wallclock_us;
    int64_t owl_tx_wallclock_us;
    int64_t md_rx_wallclock_us;
    int64_t md_rx_monotonic_us;
    int64_t md_angle_compute_complete_wallclock_us;
    int64_t md_angle_compute_complete_monotonic_us;
    double raw_pan_error_deg;
    double raw_tilt_error_deg;
    double pan_error_deg;
    double tilt_error_deg;
    double tracker_confidence;
    bool tracker_locked;
    bool tracker_source_valid;
    bool measurement_is_physical;
    bool measurement_is_synthetic;
    bool control_eligible;
    bool camera_timestamp_valid;
    bool camera_timestamp_parse_valid;
    bool camera_timestamp_range_valid;
    bool camera_timestamp_clock_valid;
    bool timestamp_sequence_valid;
    bool owl_timestamp_valid;
    int64_t source_sequence_gap;
    char measurement_rejected_reason[TRACKER_PUBLISHER_REASON_CAPACITY];
} RelativeAngleMeasurement;

typedef struct
{
    TrackerPublisherMutex mutex;
    TrackerPublisherCondition condition;
    bool synchronization_initialized;
    bool thread_started;
    bool stop_requested;
    bool worker_failed;
    bool enabled;
    bool loopback;
    int ttl;
    int port;
    char group_ip[64];
    char iface[64];
    char error[TRACKER_PUBLISHER_REASON_CAPACITY];
    TrackerPublisherSocket socket_handle;
    struct sockaddr_in destination;
    TrackerPublisherThread worker;
    bool has_measurement;
    RelativeAngleMeasurement latest_measurement;
    uint64_t measurement_version;
    uint64_t published_version;
} TrackerTelemetryPublisher;

typedef enum
{
    TRACKER_PUBLISHER_SEND_OK,
    TRACKER_PUBLISHER_SEND_SOCKET_ERROR,
    TRACKER_PUBLISHER_SEND_SERIALIZATION_ERROR
} TrackerPublisherSendResult;

#ifdef __cplusplus
extern "C"
#endif
bool tracker_telemetry_publisher_init(
    TrackerTelemetryPublisher *publisher,
    const char *group_ip,
    int port,
    int ttl,
    const char *iface,
    bool loopback,
    bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_telemetry_publisher_init_default(
    TrackerTelemetryPublisher *publisher,
    const char *group_ip,
    int port);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_telemetry_publisher_submit_measurement(
    TrackerTelemetryPublisher *publisher,
    const RelativeAngleMeasurement *measurement);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_telemetry_publisher_publish(
    TrackerTelemetryPublisher *publisher,
    const void *tracker_snapshot);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_telemetry_publisher_close(TrackerTelemetryPublisher *publisher);

#ifdef __cplusplus
extern "C"
#endif
const char *tracker_telemetry_publisher_last_error(
    const TrackerTelemetryPublisher *publisher);

extern bool tracker_measurement_to_payload_json(
    const RelativeAngleMeasurement *measurement,
    FILE *output);

#endif
