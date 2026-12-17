#ifndef MAIN_DISPLAY_TRACKER_MOTION_ESTIMATOR_H
#define MAIN_DISPLAY_TRACKER_MOTION_ESTIMATOR_H

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdlib.h>

#include <string.h>

#include <math.h>

#include <time.h>

#define TRACKER_MOTION_TEXT_CAPACITY 256U

typedef enum
{
    TRACKER_MOTION_ID_INTEGER,
    TRACKER_MOTION_ID_STRING
} TrackerMotionIdentifierKind;

typedef struct
{
    TrackerMotionIdentifierKind kind;
    int64_t integer;
    char string[TRACKER_MOTION_TEXT_CAPACITY];
} TrackerMotionIdentifier;

typedef struct
{
    bool active;
    int camera_id;
    int track_cam_id;
    int track_mode;
    int track_type;
    int detection_mode;
    int tracker_ret_x;
    int tracker_ret_y;
    int tracker_bb_w;
    int tracker_bb_h;
    int tracker_pan_err;
    int tracker_tilt_err;
    double pan_deg;
    double tilt_deg;
    double tracker_pan_offset_deg;
    double tracker_tilt_offset_deg;
    int thermal_ret_x;
    int thermal_ret_y;
    double thermal_fov_deg;
    int low_light_ret_x;
    int low_light_ret_y;
    double low_light_fov_deg;
    int day_ret_x;
    int day_ret_y;
    double day_fov_deg;
    double lrf_range_m;
    double updated_ms;
    int64_t owl_timestamp_us;
    int64_t owl_rx_wallclock_us;
    int64_t owl_tx_wallclock_us;
    int64_t camera_timestamp_us;
    int64_t camera_source_sequence;
    bool camera_source_sequence_synthetic;
    int64_t owl_packet_sequence;
    TrackerMotionIdentifier owl_boot_id;
    TrackerMotionIdentifier source_event_id;
    int64_t camera_to_owl_raw_offset_us;
    int64_t camera_to_owl_min_offset_us;
    int64_t camera_to_owl_excess_delay_us;
    double camera_clock_drift_ppm;
    int64_t tracker_time_us;
    int64_t trk_latency_us;
    bool has_tracker_valid;
    bool tracker_valid;
    bool has_tracker_status;
    char tracker_status[TRACKER_MOTION_TEXT_CAPACITY];
    bool has_tracker_age_ms;
    int64_t tracker_age_ms;
    bool has_tracker_frame_id;
    int64_t tracker_frame_id;
    bool has_tracker_confidence;
    double tracker_confidence;
    bool has_tracker_camera_id;
    int64_t tracker_camera_id;
    bool has_tracker_camera_key;
    char tracker_camera_key[TRACKER_MOTION_TEXT_CAPACITY];
    bool has_tracker_hfov_deg;
    double tracker_hfov_deg;
    bool has_tracker_vfov_deg;
    double tracker_vfov_deg;
    bool has_tracker_pixel_dx;
    double tracker_pixel_dx;
    bool has_tracker_pixel_dy;
    double tracker_pixel_dy;
    bool has_tracker_raw_pan_offset_deg;
    double tracker_raw_pan_offset_deg;
    bool has_tracker_raw_tilt_offset_deg;
    double tracker_raw_tilt_offset_deg;
    bool has_tracker_publish_reason;
    char tracker_publish_reason[TRACKER_MOTION_TEXT_CAPACITY];
    bool camera_timestamp_parse_valid;
    bool camera_timestamp_range_valid;
    bool camera_timestamp_clock_valid;
    bool timestamp_sequence_valid;
} TrackerTelemetrySnapshot;

typedef struct
{
    bool initialized;
    double position;
    double velocity;
} TrackerMotionAxisFilter;

typedef struct
{
    TrackerMotionAxisFilter x_filter;
    TrackerMotionAxisFilter y_filter;
    double *history_x;
    double *history_y;
    size_t history_count;
    size_t history_capacity;
    double hold_prediction_ms;
    double jump_reinit_factor;
    double steady_gate_px;
    double move_gate_px;
    double size_alpha;
    bool has_current_cam_id;
    int current_cam_id;
    bool has_last_filter_ms;
    double last_filter_ms;
    bool has_last_measurement_ms;
    double last_measurement_ms;
    bool has_last_input_updated_ms;
    double last_input_updated_ms;
    bool has_box_w;
    bool has_box_h;
    double box_w;
    double box_h;
} TrackerMotionEstimator;

#ifdef __cplusplus
extern "C"
#endif
bool tracker_motion_estimator_init(TrackerMotionEstimator *estimator,
                                   int history_size,
                                   double hold_prediction_ms,
                                   double jump_reinit_factor,
                                   double steady_gate_px,
                                   double move_gate_px,
                                   double size_alpha);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_motion_estimator_init_default(TrackerMotionEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void tracker_motion_estimator_reset(TrackerMotionEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void tracker_motion_estimator_destroy(TrackerMotionEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_motion_estimator_update(
    TrackerMotionEstimator *estimator,
    const TrackerTelemetrySnapshot *snapshot,
    bool has_now_ms,
    double now_ms,
    TrackerTelemetrySnapshot *output);

#endif
