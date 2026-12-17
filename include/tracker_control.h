#ifndef MAIN_DISPLAY_TRACKER_CONTROL_H
#define MAIN_DISPLAY_TRACKER_CONTROL_H

#define _POSIX_C_SOURCE 200809L

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <ctype.h>

#include <math.h>

#include <time.h>

#include <limits.h>

#include <pthread.h>

#define TRACKER_REJECTED_REASON_CAPACITY 256U

#define TRACKER_CAMERA_KEY_CAPACITY 32U

#define TRACKER_IDENTIFIER_CAPACITY 256U

typedef pthread_mutex_t TrackerMutex;

typedef enum
{
    TRACKER_ID_INTEGER,
    TRACKER_ID_STRING,
    TRACKER_ID_NULL
} TrackerIdentifierKind;

typedef struct
{
    TrackerIdentifierKind kind;
    union
    {
        int64_t integer;
        char string[TRACKER_IDENTIFIER_CAPACITY];
    } value;
} TrackerIdentifier;

typedef struct
{
    TrackerIdentifierKind kind;
    union
    {
        int64_t integer;
        const char *string;
    } value;
} TrackerInputIdentifier;

typedef struct
{
    double pixel_deadband_px;
    double pixel_hold_band_px;
    double angular_deadband_deg;
    double max_pan_error_deg;
    double max_tilt_error_deg;
    double max_measurement_jump_deg;
    bool reject_impossible_angular_jump;
    bool tracker_pan_invert;
    bool tracker_tilt_invert;
} TrackerOutputSettings;

typedef struct
{
    bool has_tracker_valid;
    bool tracker_valid;
    bool active;
    int track_cam_id;
    int tracker_ret_x;
    int tracker_ret_y;
    int tracker_bb_w;
    int tracker_bb_h;
    int thermal_ret_x;
    int thermal_ret_y;
    int low_light_ret_x;
    int low_light_ret_y;
    int day_ret_x;
    int day_ret_y;
    double thermal_fov_deg;
    double low_light_fov_deg;
    double day_fov_deg;
    double tracker_confidence;
    bool camera_source_sequence_synthetic;
    int64_t camera_source_sequence;
    int64_t tracker_frame_id;
    int64_t owl_packet_sequence;
    TrackerInputIdentifier owl_boot_id;
    TrackerInputIdentifier source_event_id;
    int64_t camera_timestamp_us;
    int64_t camera_to_owl_raw_offset_us;
    int64_t camera_to_owl_min_offset_us;
    int64_t camera_to_owl_excess_delay_us;
    double camera_clock_drift_ppm;
    int64_t owl_rx_wallclock_us;
    int64_t owl_tx_wallclock_us;
    int64_t owl_timestamp_us;
    bool camera_timestamp_parse_valid;
    bool camera_timestamp_range_valid;
    bool camera_timestamp_clock_valid;
    bool timestamp_sequence_valid;
    const char *tracker_camera_key;
} TrackerTelemetrySnapshot;

typedef struct
{
    int schema_version;
    int64_t md_measurement_id;
    int64_t camera_source_sequence;
    bool camera_source_sequence_synthetic;
    int64_t owl_packet_sequence;
    TrackerIdentifier owl_boot_id;
    TrackerIdentifier source_event_id;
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
    char measurement_rejected_reason[TRACKER_REJECTED_REASON_CAPACITY];
} RelativeAngleMeasurement;

typedef struct
{
    TrackerMutex lock;
    bool initialized;
    bool has_measurement;
    RelativeAngleMeasurement latest_physical_measurement;
    uint64_t measurement_version;
    uint64_t published_version;
} TrackerMeasurementMailbox;

typedef bool (*TrackerMeasurementSubmit)(void *context,
                                         const RelativeAngleMeasurement *measurement);

typedef struct
{
    TrackerMutex lock;
    bool initialized;
    TrackerOutputSettings settings;
    TrackerMeasurementSubmit submit;
    void *publisher_context;
    int64_t next_md_measurement_id;
    bool has_last_source_key;
    int64_t last_source_camera_sequence;
    int64_t last_source_owl_sequence;
    int last_source_track_cam_id;
    bool has_last_camera_source_sequence;
    int64_t last_camera_source_sequence;
    bool has_last_pan_error;
    bool has_last_tilt_error;
    double last_pan_error_deg;
    double last_tilt_error_deg;
    int64_t last_measurement_monotonic_us;
} TrackerControlProcessor;

#ifdef __cplusplus
extern "C"
#endif
void tracker_control_output_settings_init(TrackerOutputSettings *settings);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_measurement_mailbox_init(TrackerMeasurementMailbox *mailbox);

#ifdef __cplusplus
extern "C"
#endif
void tracker_measurement_mailbox_destroy(TrackerMeasurementMailbox *mailbox);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_measurement_mailbox_submit(
    TrackerMeasurementMailbox *mailbox,
    const RelativeAngleMeasurement *measurement,
    uint64_t *version);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_measurement_mailbox_take_pending(
    TrackerMeasurementMailbox *mailbox,
    RelativeAngleMeasurement *measurement,
    bool *has_measurement,
    uint64_t *version);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_measurement_mailbox_mark_published(
    TrackerMeasurementMailbox *mailbox,
    uint64_t version);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_control_processor_init(
    TrackerControlProcessor *processor,
    TrackerMeasurementSubmit submit,
    void *publisher_context,
    const TrackerOutputSettings *settings);

#ifdef __cplusplus
extern "C"
#endif
void tracker_control_processor_destroy(TrackerControlProcessor *processor);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_control_processor_process_snapshot(
    TrackerControlProcessor *processor,
    const TrackerTelemetrySnapshot *snapshot,
    int64_t md_rx_wallclock_us,
    int64_t md_rx_monotonic_us);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_measurement_to_payload_json(
    const RelativeAngleMeasurement *measurement,
    FILE *output);

#endif
