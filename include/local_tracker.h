#ifndef MAIN_DISPLAY_LOCAL_TRACKER_H
#define MAIN_DISPLAY_LOCAL_TRACKER_H

#if !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <math.h>

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdarg.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <time.h>

#include <pthread.h>

#include <stdatomic.h>

#define LOCAL_TRACKER_ALGORITHM "csrt"

#define LOCAL_TRACKER_CAMERA_KEY "unknown"

typedef pthread_mutex_t LtMutex;

typedef pthread_cond_t LtCondition;

typedef pthread_t LtThread;

typedef atomic_bool LtFlag;

typedef struct LocalTrackerFrame {
    const unsigned char *data;
    int width;
    int height;
    int channels;
    size_t stride;
} LocalTrackerFrame;

typedef struct LocalTrackerOwnedFrame {
    unsigned char *data;
    int width;
    int height;
    int channels;
    size_t stride;
} LocalTrackerOwnedFrame;

typedef struct LocalTrackerBackend {
    void *context;
    bool (*create_csrt)(void *context, void **tracker,
                        char *error, size_t error_capacity);
    bool (*init_csrt)(void *context, void *tracker,
                      const LocalTrackerFrame *frame,
                      int x, int y, int width, int height,
                      char *error, size_t error_capacity);
    bool (*update_csrt)(void *context, void *tracker,
                        const LocalTrackerFrame *frame,
                        bool *ok, double bbox[4],
                        char *error, size_t error_capacity);
    void (*destroy_csrt)(void *context, void *tracker);
    bool (*resize_area)(void *context, const LocalTrackerFrame *source,
                        int width, int height, LocalTrackerOwnedFrame *result,
                        char *error, size_t error_capacity);
    void (*release_frame)(void *context, LocalTrackerOwnedFrame *frame);
} LocalTrackerBackend;

typedef struct LocalTrackerSettings {
    bool enabled;
    const char *algorithm;
    double processing_scale;
    int update_interval_frames;
    double trail_persistence_sec;
    int trail_max_points;
    int max_failed_frames;
    double jump_reject_min_px;
    double jump_reject_factor;
} LocalTrackerSettings;

typedef struct LocalTrackerHistoryPoint {
    double timestamp_ms;
    double x;
    double y;
} LocalTrackerHistoryPoint;

typedef struct LocalTrackerCoordinate {
    double x;
    double y;
} LocalTrackerCoordinate;

typedef struct LocalTrackerState {
    bool active;
    char *algorithm;
    char *camera_key;
    int track_cam_id;
    int raw_bbox[4];
    int bbox[4];
    int failed_frames;
    double started_ms;
    double updated_ms;
    int64_t owl_timestamp_us;
    int64_t camera_timestamp_us;
    LocalTrackerHistoryPoint *history;
    size_t history_count;
    char *stop_reason;
    double processing_scale;
    int frame_counter;
} LocalTrackerState;

typedef struct LocalTrackerController {
    LocalTrackerSettings settings;
    char *algorithm;
    LocalTrackerBackend backend;
    void *tracker;
    double last_measurement_ms;
    LocalTrackerState state;
} LocalTrackerController;

typedef struct LocalTrackerAsync LocalTrackerAsync;

typedef struct LocalTrackerPendingFrame {
    unsigned char *data;
    int width;
    int height;
    int channels;
    size_t stride;
    int source_width;
    int source_height;
    double now_ms;
    int64_t owl_timestamp_us;
    int64_t camera_timestamp_us;
    uint64_t sequence;
    bool has_frame;
} LocalTrackerPendingFrame;

struct LocalTrackerAsync {
    LocalTrackerController *controller;
    LtMutex controller_lock;
    LtMutex pending_lock;
    LtCondition pending_condition;
    LtThread thread;
    bool thread_valid;
    LtFlag stop_requested;
    LocalTrackerPendingFrame pending;
    uint64_t pending_sequence;
    uint64_t processing_sequence;
};

#ifdef __cplusplus
extern "C"
#endif
LocalTrackerSettings local_tracker_default_settings(void);

#ifdef __cplusplus
extern "C"
#endif
LocalTrackerController *local_tracker_controller_create(
    const LocalTrackerSettings *settings,
    const LocalTrackerBackend *backend,
    char *error,
    size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
void local_tracker_controller_destroy(LocalTrackerController *controller);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_controller_is_active(
    const LocalTrackerController *controller);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_controller_get_state(
    const LocalTrackerController *controller,
    LocalTrackerState *state,
    char *error,
    size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
void local_tracker_state_free(LocalTrackerState *state);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_controller_start(
    LocalTrackerController *controller,
    const LocalTrackerFrame *frame,
    const int bbox[4],
    const char *camera_key,
    int track_cam_id,
    bool has_now_ms,
    double now_ms,
    bool has_owl_timestamp_us,
    int64_t owl_timestamp_us,
    bool has_camera_timestamp_us,
    int64_t camera_timestamp_us,
    char *message,
    size_t message_capacity);

#ifdef __cplusplus
extern "C"
#endif
void local_tracker_controller_stop(LocalTrackerController *controller,
                                   const char *reason);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_controller_update(
    LocalTrackerController *controller,
    const LocalTrackerFrame *frame,
    bool has_now_ms,
    double now_ms,
    bool has_owl_timestamp_us,
    int64_t owl_timestamp_us,
    bool has_camera_timestamp_us,
    int64_t camera_timestamp_us,
    char *message,
    size_t message_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_controller_get_bbox(
    const LocalTrackerController *controller,
    int bbox[4]);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_controller_get_history_points(
    const LocalTrackerController *controller,
    LocalTrackerCoordinate **points,
    size_t *count);

#ifdef __cplusplus
extern "C"
#endif
void local_tracker_history_points_free(LocalTrackerCoordinate *points);

#ifdef __cplusplus
extern "C"
#endif
LocalTrackerAsync *local_tracker_async_create(
    const LocalTrackerSettings *settings,
    const LocalTrackerBackend *backend,
    char *error,
    size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_async_start(
    LocalTrackerAsync *async,
    const LocalTrackerFrame *frame,
    const int bbox[4],
    const char *camera_key,
    int track_cam_id,
    bool has_now_ms,
    double now_ms,
    bool has_camera_timestamp_us,
    int64_t camera_timestamp_us,
    char *message,
    size_t message_capacity);

#ifdef __cplusplus
extern "C"
#endif
void local_tracker_async_stop(LocalTrackerAsync *async, const char *reason);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_async_submit_frame(
    LocalTrackerAsync *async,
    const LocalTrackerFrame *frame,
    bool has_now_ms,
    double now_ms,
    bool has_owl_timestamp_us,
    int64_t owl_timestamp_us,
    bool has_camera_timestamp_us,
    int64_t camera_timestamp_us,
    char *error,
    size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_async_is_active(LocalTrackerAsync *async);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_async_get_state(
    LocalTrackerAsync *async,
    LocalTrackerState *state,
    char *error,
    size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_async_get_bbox(LocalTrackerAsync *async, int bbox[4]);

#ifdef __cplusplus
extern "C"
#endif
bool local_tracker_async_get_history_points(
    LocalTrackerAsync *async,
    LocalTrackerCoordinate **points,
    size_t *count);

#ifdef __cplusplus
extern "C"
#endif
void local_tracker_async_shutdown(LocalTrackerAsync *async);

#ifdef __cplusplus
extern "C"
#endif
void local_tracker_async_destroy(LocalTrackerAsync *async);

#endif
