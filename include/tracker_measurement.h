#ifndef MAIN_DISPLAY_TRACKER_MEASUREMENT_H
#define MAIN_DISPLAY_TRACKER_MEASUREMENT_H

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdlib.h>

#include <string.h>

#include <ctype.h>

#include <math.h>

#include <stdio.h>

#define TRACKER_MEASUREMENT_REASON_CAPACITY 256U

#define TRACKER_MEASUREMENT_MODE_CAPACITY 64U

#define TRACKER_MEASUREMENT_CAMERA_KEY_CAPACITY 128U

#define TRACKER_MEASUREMENT_DECISION_CAPACITY 256U

typedef struct TrackerOutputSettings
{
    char jitter_reduction_mode[TRACKER_MEASUREMENT_MODE_CAPACITY];
    int publish_period_ms;
    double pixel_deadband_px;
    double pixel_hold_band_px;
    double angular_deadband_deg;
    double max_pan_error_deg;
    double max_tilt_error_deg;
    double measurement_lowpass_alpha;
    double max_measurement_jump_deg;
    bool reject_impossible_angular_jump;
    bool publish_when_lost;
    int lost_publish_period_ms;
    int stale_after_ms;
    bool include_tracker_metadata;
    bool tracker_pan_invert;
    bool tracker_tilt_invert;
    double one_euro_min_cutoff_hz;
    double one_euro_beta;
    double one_euro_derivative_cutoff_hz;
} TrackerOutputSettings;

typedef struct TrackerMeasurementResult
{
    double pan_error_deg;
    double tilt_error_deg;
    double raw_pan_error_deg;
    double raw_tilt_error_deg;
    double pan_filter_derivative_deg_per_sec;
    double tilt_filter_derivative_deg_per_sec;
    double pixel_dx;
    double pixel_dy;
    bool valid;
    char reason[TRACKER_MEASUREMENT_REASON_CAPACITY];
} TrackerMeasurementResult;

typedef struct
{
    char *key;
    char *json_value;
} TrackerMetadataEntry;

typedef struct
{
    double last_publish_monotonic;
    double last_valid_monotonic;
    double pan_error_filt_deg;
    double tilt_error_filt_deg;
    bool has_last_pan_error_deg;
    double last_pan_error_deg;
    bool has_last_tilt_error_deg;
    double last_tilt_error_deg;
    bool target_valid;
    int64_t lost_counter;
    int64_t frame_counter;
    char last_camera_key[TRACKER_MEASUREMENT_CAMERA_KEY_CAPACITY];
    int last_track_cam_id;
    int last_frame_size[2];
    double last_hfov_deg;
    double last_vfov_deg;
    char last_reason[TRACKER_MEASUREMENT_REASON_CAPACITY];
    bool has_last_result;
    TrackerMeasurementResult last_result;
    double last_pixel_dx;
    double last_pixel_dy;
    double last_raw_pan_error_deg;
    double last_raw_tilt_error_deg;
    double last_publish_pan_error_deg;
    double last_publish_tilt_error_deg;
    char last_publish_decision[TRACKER_MEASUREMENT_DECISION_CAPACITY];
    double last_measurement_monotonic;
    bool has_one_euro_pan_deg;
    double one_euro_pan_deg;
    bool has_one_euro_tilt_deg;
    double one_euro_tilt_deg;
    double one_euro_pan_derivative;
    double one_euro_tilt_derivative;
    TrackerMetadataEntry *metadata;
    size_t metadata_count;
    size_t metadata_capacity;
} TrackerMeasurementState;

typedef struct
{
    TrackerMeasurementResult *items;
    size_t count;
} TrackerMeasurementResultList;

typedef struct
{
    double value;
    bool has_reason;
    const char *reason;
} TrackerPixelShape;

typedef struct
{
    double value;
    const char *items[4];
    size_t count;
} TrackerAngleShape;

#ifdef __cplusplus
extern "C"
#endif
void tracker_measurement_output_settings_init(TrackerOutputSettings *settings);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_measurement_state_init(TrackerMeasurementState *state);

#ifdef __cplusplus
extern "C"
#endif
void tracker_measurement_state_clear_metadata(TrackerMeasurementState *state);

#ifdef __cplusplus
extern "C"
#endif
void tracker_measurement_state_destroy(TrackerMeasurementState *state);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_measurement_state_set_metadata(TrackerMeasurementState *state,
                                            const char *key,
                                            const char *json_value);

#ifdef __cplusplus
extern "C"
#endif
const char *tracker_measurement_state_get_metadata(
    const TrackerMeasurementState *state,
    const char *key);

#ifdef __cplusplus
extern "C"
#endif
bool shape_tracker_measurement(
    double raw_pixel_dx,
    double raw_pixel_dy,
    int frame_width,
    int frame_height,
    double hfov_deg,
    double vfov_deg,
    bool has_previous_pan_error_deg,
    double previous_pan_error_deg,
    bool has_previous_tilt_error_deg,
    double previous_tilt_error_deg,
    const TrackerOutputSettings *config,
    bool has_dt_sec,
    double dt_sec,
    bool has_previous_pan_filtered_deg,
    double previous_pan_filtered_deg,
    bool has_previous_tilt_filtered_deg,
    double previous_tilt_filtered_deg,
    double previous_pan_derivative_deg_per_sec,
    double previous_tilt_derivative_deg_per_sec,
    TrackerMeasurementResult *result);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_demo_sequence(const double *sequence_px,
                           size_t sequence_count,
                           int frame_width,
                           int frame_height,
                           double hfov_deg,
                           double vfov_deg,
                           const TrackerOutputSettings *config,
                           TrackerMeasurementResultList *results);

#ifdef __cplusplus
extern "C"
#endif
void tracker_measurement_result_list_destroy(
    TrackerMeasurementResultList *results);

#ifdef __cplusplus
extern "C"
#endif
void tracker_measurement_print_demo(void);

#endif
