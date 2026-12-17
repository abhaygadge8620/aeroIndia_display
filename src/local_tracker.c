#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "local_tracker.h"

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

static void lt_set_error(char *error, size_t capacity, const char *message)
{
    if (error != NULL && capacity > 0U) {
        (void)snprintf(error, capacity, "%s", message != NULL ? message : "");
    }
}

static void lt_set_formatted_error(char *error,
                                   size_t capacity,
                                   const char *format,
                                   ...)
{
    va_list arguments;
    if (error == NULL || capacity == 0U) {
        return;
    }
    va_start(arguments, format);
    (void)vsnprintf(error, capacity, format, arguments);
    va_end(arguments);
}

static char *lt_copy_string(const char *text)
{
    size_t length;
    char *copy;
    if (text == NULL) {
        text = "";
    }
    length = strlen(text) + 1U;
    copy = (char *)malloc(length);
    if (copy != NULL) {
        memcpy(copy, text, length);
    }
    return copy;
}

static char *lt_normalize_algorithm(const char *text)
{
    const unsigned char *begin = (const unsigned char *)text;
    const unsigned char *end;
    size_t length;
    size_t i;
    char *result;
    if (text == NULL) {
        text = LOCAL_TRACKER_ALGORITHM;
        begin = (const unsigned char *)text;
    }
    while (*begin == ' ' || *begin == '\t' || *begin == '\n' ||
           *begin == '\r' || *begin == '\f' || *begin == '\v') {
        ++begin;
    }
    end = begin + strlen((const char *)begin);
    while (end > begin &&
           (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\n' ||
            end[-1] == '\r' || end[-1] == '\f' || end[-1] == '\v')) {
        --end;
    }
    length = (size_t)(end - begin);
    if (length == 0U) {
        text = LOCAL_TRACKER_ALGORITHM;
        begin = (const unsigned char *)text;
        length = strlen(text);
    }
    result = (char *)malloc(length + 1U);
    if (result == NULL) {
        return NULL;
    }
    for (i = 0U; i < length; ++i) {
        unsigned char c = begin[i];
        result[i] = (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
    }
    result[length] = '\0';
    return result;
}

static void lt_mutex_init(LtMutex *mutex)
{
    (void)pthread_mutex_init(mutex, NULL);
}

static void lt_mutex_destroy(LtMutex *mutex)
{
    (void)pthread_mutex_destroy(mutex);
}

static void lt_mutex_lock(LtMutex *mutex)
{
    (void)pthread_mutex_lock(mutex);
}

static void lt_mutex_unlock(LtMutex *mutex)
{
    (void)pthread_mutex_unlock(mutex);
}

static void lt_condition_init(LtCondition *condition)
{
    (void)pthread_cond_init(condition, NULL);
}

static void lt_condition_destroy(LtCondition *condition)
{
    (void)pthread_cond_destroy(condition);
}

static void lt_condition_signal(LtCondition *condition)
{
    (void)pthread_cond_broadcast(condition);
}

static void lt_condition_wait_50ms(LtCondition *condition, LtMutex *mutex)
{
    struct timespec deadline;
    (void)clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_nsec += 50000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000L;
    }
    (void)pthread_cond_timedwait(condition, mutex, &deadline);
}

static bool lt_flag_is_set(const LtFlag *flag)
{
    return atomic_load(flag);
}

static void lt_flag_set(LtFlag *flag, bool value)
{
    atomic_store(flag, value);
}

static int64_t lt_monotonic_now_us(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return (int64_t)time(NULL) * INT64_C(1000000);
    }
    return (int64_t)now.tv_sec * INT64_C(1000000) +
           (int64_t)(now.tv_nsec / 1000);
}

static double lt_wall_now_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0) {
        return (double)time(NULL) * 1000.0;
    }
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
}

static int lt_python_round_to_int(double value)
{
    double lower;
    double fraction;
    double rounded;
    if (!isfinite(value)) {
        return value < 0.0 ? INT32_MIN : INT32_MAX;
    }
    lower = floor(value);
    fraction = value - lower;
    if (fraction < 0.5) {
        rounded = lower;
    } else if (fraction > 0.5) {
        rounded = lower + 1.0;
    } else {
        rounded = fmod(fabs(lower), 2.0) == 0.0 ? lower : lower + 1.0;
    }
    if (rounded > (double)INT32_MAX) {
        return INT32_MAX;
    }
    if (rounded < (double)INT32_MIN) {
        return INT32_MIN;
    }
    return (int)rounded;
}

static double lt_clamp_scale(double value)
{
    if (isnan(value)) {
        return 1.0;
    }
    return fmax(0.2, fmin(1.0, value));
}

static bool lt_frame_is_valid(const LocalTrackerFrame *frame)
{
    size_t row_bytes;
    if (frame == NULL || frame->data == NULL || frame->width <= 0 ||
        frame->height <= 0 || frame->channels <= 0) {
        return false;
    }
    if ((size_t)frame->width > SIZE_MAX / (size_t)frame->channels) {
        return false;
    }
    row_bytes = (size_t)frame->width * (size_t)frame->channels;
    return frame->stride >= row_bytes;
}

static bool lt_prepare_scaled_frame(const LocalTrackerBackend *backend,
                                    const LocalTrackerFrame *source,
                                    double scale,
                                    LocalTrackerFrame *result,
                                    LocalTrackerOwnedFrame *owned,
                                    char *error,
                                    size_t error_capacity)
{
    int width;
    int height;
    memset(owned, 0, sizeof(*owned));
    if (!lt_frame_is_valid(source)) {
        lt_set_error(error, error_capacity, "Invalid frame");
        return false;
    }
    scale = lt_clamp_scale(scale);
    if (!isfinite(scale)) {
        lt_set_error(error, error_capacity, "Invalid processing scale");
        return false;
    }
    if (fabs(scale - 1.0) < 1e-6) {
        *result = *source;
        return true;
    }
    width = lt_python_round_to_int((double)source->width * scale);
    height = lt_python_round_to_int((double)source->height * scale);
    if (width < 1) {
        width = 1;
    }
    if (height < 1) {
        height = 1;
    }
    if (width == source->width && height == source->height) {
        *result = *source;
        return true;
    }
    if (backend->resize_area == NULL || backend->release_frame == NULL) {
        lt_set_error(error, error_capacity,
                     "OpenCV INTER_AREA frame-resize backend is unavailable");
        return false;
    }
    if (!backend->resize_area(backend->context, source, width, height,
                              owned, error, error_capacity) ||
        owned->data == NULL || owned->width != width ||
        owned->height != height || owned->channels != source->channels ||
        owned->stride < (size_t)width * (size_t)source->channels) {
        if (backend->release_frame != NULL && owned->data != NULL) {
            backend->release_frame(backend->context, owned);
        }
        if (error == NULL || error_capacity == 0U || error[0] == '\0') {
            lt_set_error(error, error_capacity,
                         "OpenCV INTER_AREA frame resize failed");
        }
        return false;
    }
    result->data = owned->data;
    result->width = owned->width;
    result->height = owned->height;
    result->channels = owned->channels;
    result->stride = owned->stride;
    return true;
}

static void lt_release_scaled_frame(const LocalTrackerBackend *backend,
                                    LocalTrackerOwnedFrame *owned)
{
    if (owned->data != NULL && backend->release_frame != NULL) {
        backend->release_frame(backend->context, owned);
    }
    memset(owned, 0, sizeof(*owned));
}

static bool lt_scale_bbox_to_processing_space(const int bbox[4],
                                               double scale,
                                               int result[4])
{
    scale = lt_clamp_scale(scale);
    if (!isfinite(scale)) {
        return false;
    }
    result[0] = lt_python_round_to_int((double)bbox[0] * scale);
    result[1] = lt_python_round_to_int((double)bbox[1] * scale);
    result[2] = lt_python_round_to_int((double)bbox[2] * scale);
    result[3] = lt_python_round_to_int((double)bbox[3] * scale);
    if (result[2] < 1) {
        result[2] = 1;
    }
    if (result[3] < 1) {
        result[3] = 1;
    }
    return true;
}

static bool lt_scale_bbox_to_source_space(const double bbox[4],
                                          double scale,
                                          const LocalTrackerFrame *source,
                                          int result[4])
{
    double inverse;
    scale = lt_clamp_scale(scale);
    if (!isfinite(scale) || !isfinite(bbox[0]) || !isfinite(bbox[1]) ||
        !isfinite(bbox[2]) || !isfinite(bbox[3])) {
        return false;
    }
    inverse = 1.0 / fmax(1e-6, (double)scale);
    result[0] = lt_python_round_to_int((double)bbox[0] * inverse);
    result[1] = lt_python_round_to_int((double)bbox[1] * inverse);
    result[2] = lt_python_round_to_int((double)bbox[2] * inverse);
    result[3] = lt_python_round_to_int((double)bbox[3] * inverse);
    if (result[2] < 1) {
        result[2] = 1;
    }
    if (result[3] < 1) {
        result[3] = 1;
    }
    if (result[0] < 0) {
        result[0] = 0;
    } else if (result[0] >= source->width) {
        result[0] = source->width - 1;
    }
    if (result[1] < 0) {
        result[1] = 0;
    } else if (result[1] >= source->height) {
        result[1] = source->height - 1;
    }
    if (result[2] > source->width - result[0]) {
        result[2] = source->width - result[0];
    }
    if (result[3] > source->height - result[1]) {
        result[3] = source->height - result[1];
    }
    return true;
}

static void lt_bbox_center(const int bbox[4], double *x, double *y)
{
    *x = (double)bbox[0] + ((double)bbox[2] / 2.0);
    *y = (double)bbox[1] + ((double)bbox[3] / 2.0);
}

static double lt_bbox_jump_distance_px(const int lhs[4], const int rhs[4])
{
    double lhs_x;
    double lhs_y;
    double rhs_x;
    double rhs_y;
    double dx;
    double dy;
    lt_bbox_center(lhs, &lhs_x, &lhs_y);
    lt_bbox_center(rhs, &rhs_x, &rhs_y);
    dx = lhs_x - rhs_x;
    dy = lhs_y - rhs_y;
    return sqrt((dx * dx) + (dy * dy));
}

static void lt_state_clear(LocalTrackerState *state)
{
    free(state->algorithm);
    free(state->camera_key);
    free(state->history);
    free(state->stop_reason);
    memset(state, 0, sizeof(*state));
}

static bool lt_state_clone(const LocalTrackerState *source,
                           LocalTrackerState *result)
{
    memset(result, 0, sizeof(*result));
    *result = *source;
    result->algorithm = lt_copy_string(source->algorithm);
    result->camera_key = lt_copy_string(source->camera_key);
    result->stop_reason = lt_copy_string(source->stop_reason);
    result->history = NULL;
    if (result->algorithm == NULL || result->camera_key == NULL ||
        result->stop_reason == NULL) {
        lt_state_clear(result);
        return false;
    }
    if (source->history_count > 0U) {
        if (source->history_count > SIZE_MAX / sizeof(*result->history)) {
            lt_state_clear(result);
            return false;
        }
        result->history = (LocalTrackerHistoryPoint *)malloc(
            source->history_count * sizeof(*result->history));
        if (result->history == NULL) {
            lt_state_clear(result);
            return false;
        }
        memcpy(result->history, source->history,
               source->history_count * sizeof(*result->history));
    }
    return true;
}

static bool lt_set_state_text(char **target, const char *text)
{
    char *copy = lt_copy_string(text);
    if (copy == NULL) {
        return false;
    }
    free(*target);
    *target = copy;
    return true;
}

static bool lt_append_history(LocalTrackerController *controller,
                              double now_ms,
                              const int bbox[4],
                              bool has_owl_timestamp,
                              int64_t owl_timestamp_us,
                              bool has_camera_timestamp,
                              int64_t camera_timestamp_us)
{
    LocalTrackerHistoryPoint *resized;
    size_t i;
    size_t retained;
    size_t max_points;
    double cutoff;
    double center_x;
    double center_y;

    controller->state.updated_ms = now_ms;
    controller->state.owl_timestamp_us =
        has_owl_timestamp ? owl_timestamp_us : lt_monotonic_now_us();
    if (has_camera_timestamp) {
        controller->state.camera_timestamp_us = camera_timestamp_us;
    }
    lt_bbox_center(bbox, &center_x, &center_y);
    if (controller->state.history_count == SIZE_MAX / sizeof(*resized)) {
        return false;
    }
    resized = (LocalTrackerHistoryPoint *)realloc(
        controller->state.history,
        (controller->state.history_count + 1U) * sizeof(*resized));
    if (resized == NULL) {
        return false;
    }
    controller->state.history = resized;
    controller->state.history[controller->state.history_count].timestamp_ms =
        now_ms;
    controller->state.history[controller->state.history_count].x = center_x;
    controller->state.history[controller->state.history_count].y = center_y;
    ++controller->state.history_count;

    cutoff = now_ms - fmax(0.0, controller->settings.trail_persistence_sec) *
                        1000.0;
    retained = 0U;
    for (i = 0U; i < controller->state.history_count; ++i) {
        if (controller->state.history[i].timestamp_ms >= cutoff) {
            if (retained != i) {
                controller->state.history[retained] =
                    controller->state.history[i];
            }
            ++retained;
        }
    }
    controller->state.history_count = retained;
    max_points = (size_t)(controller->settings.trail_max_points < 8
                              ? 8
                              : controller->settings.trail_max_points);
    if (controller->state.history_count > max_points) {
        size_t discard = controller->state.history_count - max_points;
        memmove(controller->state.history,
                controller->state.history + discard,
                max_points * sizeof(*controller->state.history));
        controller->state.history_count = max_points;
    }
    return true;
}

static double lt_jump_limit_px(const LocalTrackerController *controller,
                               const int bbox[4])
{
    double diagonal = sqrt((double)bbox[2] * (double)bbox[2] +
                           (double)bbox[3] * (double)bbox[3]);
    double minimum = fmax(0.0, controller->settings.jump_reject_min_px);
    double factor = fmax(0.0, controller->settings.jump_reject_factor);
    return fmax(minimum, diagonal * factor);
}

static void lt_destroy_tracker(LocalTrackerController *controller)
{
    if (controller->tracker != NULL &&
        controller->backend.destroy_csrt != NULL) {
        controller->backend.destroy_csrt(controller->backend.context,
                                         controller->tracker);
    }
    controller->tracker = NULL;
}

static void lt_stop(LocalTrackerController *controller, const char *reason)
{
    lt_destroy_tracker(controller);
    controller->last_measurement_ms = 0.0;
    controller->state.active = false;
    controller->state.failed_frames = 0;
    (void)lt_set_state_text(&controller->state.stop_reason,
                            reason != NULL && reason[0] != '\0' ? reason : "");
}

static LocalTrackerSettings lt_default_settings(void)
{
    LocalTrackerSettings settings;
    settings.enabled = true;
    settings.algorithm = LOCAL_TRACKER_ALGORITHM;
    settings.processing_scale = 0.5;
    settings.update_interval_frames = 2;
    settings.trail_persistence_sec = 5.0;
    settings.trail_max_points = 64;
    settings.max_failed_frames = 10;
    settings.jump_reject_min_px = 60.0;
    settings.jump_reject_factor = 2.5;
    return settings;
}

LocalTrackerSettings local_tracker_default_settings(void)
{
    return lt_default_settings();
}

static bool lt_backend_can_create(const LocalTrackerBackend *backend)
{
    return backend != NULL && backend->create_csrt != NULL &&
           backend->init_csrt != NULL && backend->update_csrt != NULL &&
           backend->destroy_csrt != NULL;
}

LocalTrackerController *local_tracker_controller_create(
    const LocalTrackerSettings *settings,
    const LocalTrackerBackend *backend,
    char *error,
    size_t error_capacity)
{
    LocalTrackerController *controller;
    LocalTrackerSettings defaults = lt_default_settings();
    const LocalTrackerSettings *selected = settings != NULL ? settings : &defaults;
    controller = (LocalTrackerController *)calloc(1U, sizeof(*controller));
    if (controller == NULL) {
        lt_set_error(error, error_capacity, "Controller allocation failed");
        return NULL;
    }
    controller->settings = *selected;
    controller->algorithm = lt_normalize_algorithm(selected->algorithm);
    if (controller->algorithm == NULL) {
        free(controller);
        lt_set_error(error, error_capacity, "Algorithm allocation failed");
        return NULL;
    }
    controller->settings.algorithm = controller->algorithm;
    if (backend != NULL) {
        controller->backend = *backend;
    }
    controller->state.algorithm = lt_copy_string(controller->algorithm);
    controller->state.camera_key = lt_copy_string(LOCAL_TRACKER_CAMERA_KEY);
    controller->state.stop_reason = lt_copy_string("");
    controller->state.processing_scale = 1.0;
    if (controller->state.algorithm == NULL ||
        controller->state.camera_key == NULL ||
        controller->state.stop_reason == NULL) {
        lt_state_clear(&controller->state);
        free(controller->algorithm);
        free(controller);
        lt_set_error(error, error_capacity, "State allocation failed");
        return NULL;
    }
    return controller;
}

void local_tracker_controller_destroy(LocalTrackerController *controller)
{
    if (controller == NULL) {
        return;
    }
    lt_destroy_tracker(controller);
    lt_state_clear(&controller->state);
    free(controller->algorithm);
    free(controller);
}

bool local_tracker_controller_is_active(
    const LocalTrackerController *controller)
{
    return controller != NULL && controller->state.active &&
           controller->tracker != NULL;
}

bool local_tracker_controller_get_state(
    const LocalTrackerController *controller,
    LocalTrackerState *state,
    char *error,
    size_t error_capacity)
{
    if (controller == NULL || state == NULL) {
        lt_set_error(error, error_capacity, "Controller and state are required");
        return false;
    }
    if (!lt_state_clone(&controller->state, state)) {
        lt_set_error(error, error_capacity, "State copy allocation failed");
        return false;
    }
    return true;
}

void local_tracker_state_free(LocalTrackerState *state)
{
    if (state != NULL) {
        lt_state_clear(state);
    }
}

static bool lt_start(LocalTrackerController *controller,
                     const LocalTrackerFrame *frame,
                     const int requested_bbox[4],
                     const char *camera_key,
                     int track_cam_id,
                     bool has_now_ms,
                     double now_ms,
                     bool has_owl_timestamp,
                     int64_t owl_timestamp_us,
                     bool has_camera_timestamp,
                     int64_t camera_timestamp_us,
                     char *message,
                     size_t message_capacity)
{
    int bbox[4];
    int tracking_bbox[4];
    double processing_scale;
    LocalTrackerFrame tracking_frame;
    LocalTrackerOwnedFrame owned_frame;
    void *tracker = NULL;
    char backend_error[256] = "";
    bool initialized;
    int i;
    double started_ms;
    int64_t source_timestamp_us;
    double center_x;
    double center_y;
    LocalTrackerState new_state;

    if (controller == NULL || requested_bbox == NULL) {
        lt_set_error(message, message_capacity, "Invalid start arguments");
        return false;
    }
    if (!controller->settings.enabled) {
        lt_set_error(message, message_capacity, "Local tracker disabled");
        return false;
    }
    if (strcmp(controller->algorithm, LOCAL_TRACKER_ALGORITHM) != 0) {
        lt_set_formatted_error(message, message_capacity,
                               "Unsupported local tracker algorithm: %s",
                               controller->algorithm);
        return false;
    }
    if (!lt_backend_can_create(&controller->backend)) {
        const char *unavailable =
            "CSRT tracker is not available in this OpenCV build. "
            "Install an OpenCV contrib build.";
        lt_stop(controller, unavailable);
        lt_set_formatted_error(message, message_capacity,
                               "Local tracker init error: %s", unavailable);
        return false;
    }
    if (!lt_frame_is_valid(frame)) {
        lt_set_error(message, message_capacity, "Invalid frame");
        return false;
    }
    for (i = 0; i < 4; ++i) {
        bbox[i] = requested_bbox[i];
    }
    if (bbox[2] <= 0 || bbox[3] <= 0) {
        lt_set_error(message, message_capacity, "Invalid selection");
        return false;
    }
    if (bbox[0] < 0) {
        bbox[0] = 0;
    } else if (bbox[0] >= frame->width) {
        bbox[0] = frame->width - 1;
    }
    if (bbox[1] < 0) {
        bbox[1] = 0;
    } else if (bbox[1] >= frame->height) {
        bbox[1] = frame->height - 1;
    }
    if (bbox[2] > frame->width - bbox[0]) {
        bbox[2] = frame->width - bbox[0];
    }
    if (bbox[3] > frame->height - bbox[1]) {
        bbox[3] = frame->height - bbox[1];
    }

    processing_scale = lt_clamp_scale(controller->settings.processing_scale);
    if (!isfinite(processing_scale) ||
        !lt_prepare_scaled_frame(&controller->backend, frame, processing_scale,
                                 &tracking_frame, &owned_frame,
                                 backend_error, sizeof(backend_error)) ||
        !lt_scale_bbox_to_processing_space(bbox, processing_scale,
                                           tracking_bbox)) {
        const char *reason = backend_error[0] != '\0'
                                 ? backend_error : "invalid processing scale";
        lt_stop(controller, reason);
        lt_set_formatted_error(message, message_capacity,
                               "Local tracker init error: %s", reason);
        return false;
    }
    if (!controller->backend.create_csrt(controller->backend.context, &tracker,
                                         backend_error, sizeof(backend_error)) ||
        tracker == NULL) {
        lt_release_scaled_frame(&controller->backend, &owned_frame);
        if (tracker != NULL) {
            controller->backend.destroy_csrt(controller->backend.context,
                                             tracker);
        }
        if (backend_error[0] == '\0') {
            (void)snprintf(backend_error, sizeof(backend_error),
                           "CSRT creation failed");
        }
        lt_stop(controller, backend_error);
        lt_set_formatted_error(message, message_capacity,
                               "Local tracker init error: %s", backend_error);
        return false;
    }
    initialized = controller->backend.init_csrt(
        controller->backend.context, tracker, &tracking_frame,
        tracking_bbox[0], tracking_bbox[1], tracking_bbox[2], tracking_bbox[3],
        backend_error, sizeof(backend_error));
    lt_release_scaled_frame(&controller->backend, &owned_frame);
    if (!initialized) {
        controller->backend.destroy_csrt(controller->backend.context, tracker);
        if (backend_error[0] != '\0') {
            lt_stop(controller, backend_error);
            lt_set_formatted_error(message, message_capacity,
                                   "Local tracker init error: %s",
                                   backend_error);
        } else {
            lt_stop(controller, "Tracker init failed");
            lt_set_error(message, message_capacity, "Local tracker init failed");
        }
        return false;
    }

    started_ms = has_now_ms ? now_ms : lt_wall_now_ms();
    source_timestamp_us = has_owl_timestamp ? owl_timestamp_us :
                                               lt_monotonic_now_us();
    lt_bbox_center(bbox, &center_x, &center_y);
    memset(&new_state, 0, sizeof(new_state));
    new_state.active = true;
    new_state.algorithm = lt_copy_string(controller->algorithm);
    new_state.camera_key = lt_copy_string(
        camera_key != NULL && camera_key[0] != '\0'
            ? camera_key : LOCAL_TRACKER_CAMERA_KEY);
    new_state.stop_reason = lt_copy_string("");
    new_state.track_cam_id = track_cam_id;
    memcpy(new_state.raw_bbox, bbox, sizeof(bbox));
    memcpy(new_state.bbox, bbox, sizeof(bbox));
    new_state.started_ms = started_ms;
    new_state.updated_ms = started_ms;
    new_state.owl_timestamp_us = source_timestamp_us;
    new_state.camera_timestamp_us = has_camera_timestamp
                                        ? camera_timestamp_us
                                        : source_timestamp_us;
    new_state.history = (LocalTrackerHistoryPoint *)malloc(
        sizeof(*new_state.history));
    if (new_state.algorithm == NULL || new_state.camera_key == NULL ||
        new_state.stop_reason == NULL || new_state.history == NULL) {
        lt_state_clear(&new_state);
        controller->backend.destroy_csrt(controller->backend.context, tracker);
        lt_set_error(message, message_capacity, "State allocation failed");
        return false;
    }
    new_state.history[0].timestamp_ms = started_ms;
    new_state.history[0].x = center_x;
    new_state.history[0].y = center_y;
    new_state.history_count = 1U;
    new_state.processing_scale = processing_scale;

    lt_destroy_tracker(controller);
    lt_state_clear(&controller->state);
    controller->state = new_state;
    controller->last_measurement_ms = started_ms;
    controller->tracker = tracker;
    lt_set_error(message, message_capacity, "Local tracker started");
    return true;
}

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
    size_t message_capacity)
{
    if (message != NULL && message_capacity > 0U) {
        message[0] = '\0';
    }
    return lt_start(controller, frame, bbox, camera_key, track_cam_id,
                    has_now_ms, now_ms, has_owl_timestamp_us,
                    owl_timestamp_us, has_camera_timestamp_us,
                    camera_timestamp_us, message, message_capacity);
}

void local_tracker_controller_stop(LocalTrackerController *controller,
                                   const char *reason)
{
    if (controller != NULL) {
        lt_stop(controller, reason);
    }
}

static bool lt_append_current_history(LocalTrackerController *controller,
                                      double now_ms,
                                      bool has_owl_timestamp,
                                      int64_t owl_timestamp_us,
                                      bool has_camera_timestamp,
                                      int64_t camera_timestamp_us)
{
    if (lt_append_history(controller, now_ms, controller->state.bbox,
                          has_owl_timestamp, owl_timestamp_us,
                          has_camera_timestamp, camera_timestamp_us)) {
        return true;
    }
    return false;
}

static bool lt_update_preprocessed(LocalTrackerController *controller,
                                   const LocalTrackerFrame *tracking_frame,
                                   int source_width,
                                   int source_height,
                                   double now_ms,
                                   bool has_owl_timestamp,
                                   int64_t owl_timestamp_us,
                                   bool has_camera_timestamp,
                                   int64_t camera_timestamp_us,
                                   bool skipped_is_success,
                                   char *message,
                                   size_t message_capacity)
{
    int interval;
    int64_t source_timestamp_us =
        has_owl_timestamp ? owl_timestamp_us : lt_monotonic_now_us();
    bool ok = false;
    double tracking_bbox[4] = { 0.0, 0.0, 0.0, 0.0 };
    char backend_error[256] = "";
    LocalTrackerFrame source_shape;
    int candidate_bbox[4];
    double jump_distance;
    bool called;

    if (!local_tracker_controller_is_active(controller)) {
        lt_set_error(message, message_capacity, "inactive");
        return false;
    }
    ++controller->state.frame_counter;
    interval = controller->settings.update_interval_frames < 1
                   ? 1
                   : controller->settings.update_interval_frames;
    if (interval > 1 && controller->state.frame_counter % interval != 0) {
        if (!lt_append_current_history(controller, now_ms, true,
                                        source_timestamp_us,
                                        has_camera_timestamp,
                                        camera_timestamp_us)) {
            lt_set_error(message, message_capacity,
                         "History allocation failed");
            return false;
        }
        lt_set_error(message, message_capacity, "skipped");
        return skipped_is_success;
    }
    called = controller->backend.update_csrt(
        controller->backend.context, controller->tracker, tracking_frame,
        &ok, tracking_bbox, backend_error, sizeof(backend_error));
    if (!called) {
        ++controller->state.failed_frames;
        if (controller->state.failed_frames >
            controller->settings.max_failed_frames) {
            char stop_reason[320];
            (void)snprintf(stop_reason, sizeof(stop_reason),
                           "Local tracker failed: %s",
                           backend_error[0] != '\0' ? backend_error :
                                                      "CSRT update error");
            lt_stop(controller, stop_reason);
        }
        lt_set_error(message, message_capacity,
                     backend_error[0] != '\0' ? backend_error :
                                                "CSRT update error");
        return false;
    }
    if (!ok) {
        ++controller->state.failed_frames;
        if (controller->state.failed_frames >
            controller->settings.max_failed_frames) {
            lt_stop(controller, "Local tracker lost target");
        }
        lt_set_error(message, message_capacity, "update_failed");
        return false;
    }
    source_shape.data = NULL;
    source_shape.width = source_width;
    source_shape.height = source_height;
    source_shape.channels = tracking_frame->channels;
    source_shape.stride = 0U;
    if (!lt_scale_bbox_to_source_space(tracking_bbox,
                                       controller->state.processing_scale,
                                       &source_shape, candidate_bbox)) {
        lt_set_error(message, message_capacity, "Invalid CSRT bounding box");
        return false;
    }
    jump_distance = lt_bbox_jump_distance_px(controller->state.raw_bbox,
                                              candidate_bbox);
    if (jump_distance > lt_jump_limit_px(controller,
                                         controller->state.raw_bbox)) {
        ++controller->state.failed_frames;
        if (controller->state.failed_frames >
            controller->settings.max_failed_frames) {
            lt_stop(controller, "Local tracker jumped");
            lt_set_error(message, message_capacity, "jump_rejected_lost");
            return false;
        }
        if (!lt_append_current_history(controller, now_ms, true,
                                        source_timestamp_us,
                                        has_camera_timestamp,
                                        camera_timestamp_us)) {
            lt_set_error(message, message_capacity,
                         "History allocation failed");
            return false;
        }
        lt_set_error(message, message_capacity, "jump_rejected");
        return false;
    }
    controller->last_measurement_ms = now_ms;
    memcpy(controller->state.raw_bbox, candidate_bbox,
           sizeof(controller->state.raw_bbox));
    memcpy(controller->state.bbox, controller->state.raw_bbox,
           sizeof(controller->state.bbox));
    controller->state.failed_frames = 0;
    if (!lt_append_history(controller, now_ms, controller->state.bbox,
                           true, source_timestamp_us,
                           has_camera_timestamp, camera_timestamp_us)) {
        lt_set_error(message, message_capacity, "History allocation failed");
        return false;
    }
    lt_set_error(message, message_capacity, "ok");
    return true;
}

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
    size_t message_capacity)
{
    LocalTrackerFrame tracking_frame;
    LocalTrackerOwnedFrame owned_frame;
    char error[256] = "";
    bool result;
    if (message != NULL && message_capacity > 0U) {
        message[0] = '\0';
    }
    if (!local_tracker_controller_is_active(controller)) {
        lt_set_error(message, message_capacity, "inactive");
        return false;
    }
    if (!lt_frame_is_valid(frame)) {
        lt_set_error(message, message_capacity, "Invalid frame");
        return false;
    }
    if (!has_now_ms) {
        now_ms = lt_wall_now_ms();
    }
    if (!lt_prepare_scaled_frame(&controller->backend, frame,
                                 controller->state.processing_scale,
                                 &tracking_frame, &owned_frame,
                                 error, sizeof(error))) {
        ++controller->state.failed_frames;
        if (controller->state.failed_frames >
            controller->settings.max_failed_frames) {
            char stop_reason[320];
            (void)snprintf(stop_reason, sizeof(stop_reason),
                           "Local tracker failed: %s",
                           error[0] != '\0' ? error : "Frame resize failed");
            lt_stop(controller, stop_reason);
        }
        lt_set_error(message, message_capacity, error);
        return false;
    }
    result = lt_update_preprocessed(
        controller, &tracking_frame, frame->width, frame->height, now_ms,
        has_owl_timestamp_us, owl_timestamp_us,
        has_camera_timestamp_us, camera_timestamp_us, true,
        message, message_capacity);
    lt_release_scaled_frame(&controller->backend, &owned_frame);
    return result;
}

bool local_tracker_controller_get_bbox(
    const LocalTrackerController *controller,
    int bbox[4])
{
    if (!local_tracker_controller_is_active(controller) || bbox == NULL ||
        controller->state.bbox[2] <= 0 || controller->state.bbox[3] <= 0) {
        return false;
    }
    memcpy(bbox, controller->state.bbox, sizeof(controller->state.bbox));
    return true;
}

bool local_tracker_controller_get_history_points(
    const LocalTrackerController *controller,
    LocalTrackerCoordinate **points,
    size_t *count)
{
    LocalTrackerCoordinate *copy = NULL;
    size_t i;
    if (controller == NULL || points == NULL || count == NULL) {
        return false;
    }
    *points = NULL;
    *count = controller->state.history_count;
    if (*count > 0U) {
        if (*count > SIZE_MAX / sizeof(*copy)) {
            return false;
        }
        copy = (LocalTrackerCoordinate *)malloc(*count * sizeof(*copy));
        if (copy == NULL) {
            *count = 0U;
            return false;
        }
        for (i = 0U; i < *count; ++i) {
            copy[i].x = controller->state.history[i].x;
            copy[i].y = controller->state.history[i].y;
        }
    }
    *points = copy;
    return true;
}

void local_tracker_history_points_free(LocalTrackerCoordinate *points)
{
    free(points);
}

static void lt_pending_clear(LocalTrackerAsync *async)
{
    free(async->pending.data);
    memset(&async->pending, 0, sizeof(async->pending));
}

static bool lt_pending_copy_frame(const LocalTrackerFrame *frame,
                                  unsigned char **copy)
{
    size_t row_bytes;
    size_t total;
    int row;
    unsigned char *data;
    if (!lt_frame_is_valid(frame)) {
        return false;
    }
    row_bytes = (size_t)frame->width * (size_t)frame->channels;
    if ((size_t)frame->height > SIZE_MAX / row_bytes) {
        return false;
    }
    total = row_bytes * (size_t)frame->height;
    data = (unsigned char *)malloc(total);
    if (data == NULL) {
        return false;
    }
    for (row = 0; row < frame->height; ++row) {
        memcpy(data + (size_t)row * row_bytes,
               frame->data + (size_t)row * frame->stride,
               row_bytes);
    }
    *copy = data;
    return true;
}

static bool lt_async_take_pending(LocalTrackerAsync *async,
                                  LocalTrackerPendingFrame *result)
{
    bool has_frame = false;
    memset(result, 0, sizeof(*result));
    lt_mutex_lock(&async->pending_lock);
    if (async->pending.has_frame &&
        async->pending_sequence != async->processing_sequence) {
        *result = async->pending;
        memset(&async->pending, 0, sizeof(async->pending));
        async->processing_sequence = result->sequence;
        has_frame = true;
    }
    lt_mutex_unlock(&async->pending_lock);
    return has_frame;
}

static void lt_async_process_pending(LocalTrackerAsync *async,
                                     const LocalTrackerPendingFrame *frame)
{
    LocalTrackerFrame view;
    if (frame->data == NULL) {
        return;
    }
    view.data = frame->data;
    view.width = frame->width;
    view.height = frame->height;
    view.channels = frame->channels;
    view.stride = frame->stride;
    lt_mutex_lock(&async->controller_lock);
    if (local_tracker_controller_is_active(async->controller)) {
        (void)lt_update_preprocessed(
            async->controller, &view,
            frame->source_width, frame->source_height,
            frame->now_ms, true, frame->owl_timestamp_us,
            true, frame->camera_timestamp_us, false, NULL, 0U);
    }
    lt_mutex_unlock(&async->controller_lock);
}

static void lt_async_worker(LocalTrackerAsync *async)
{
    while (!lt_flag_is_set(&async->stop_requested)) {
        LocalTrackerPendingFrame frame;
        lt_mutex_lock(&async->pending_lock);
        if (!async->pending.has_frame ||
            async->pending_sequence == async->processing_sequence) {
            lt_condition_wait_50ms(&async->pending_condition,
                                   &async->pending_lock);
        }
        lt_mutex_unlock(&async->pending_lock);
        if (lt_flag_is_set(&async->stop_requested)) {
            break;
        }
        while (!lt_flag_is_set(&async->stop_requested) &&
               lt_async_take_pending(async, &frame)) {
            lt_async_process_pending(async, &frame);
            free(frame.data);
        }
    }
}

static void *lt_async_thread_entry(void *argument)
{
    lt_async_worker((LocalTrackerAsync *)argument);
    return NULL;
}

LocalTrackerAsync *local_tracker_async_create(
    const LocalTrackerSettings *settings,
    const LocalTrackerBackend *backend,
    char *error,
    size_t error_capacity)
{
    LocalTrackerAsync *async =
        (LocalTrackerAsync *)calloc(1U, sizeof(*async));
    if (async == NULL) {
        lt_set_error(error, error_capacity, "Async controller allocation failed");
        return NULL;
    }
    async->controller = local_tracker_controller_create(
        settings, backend, error, error_capacity);
    if (async->controller == NULL) {
        free(async);
        return NULL;
    }
    lt_mutex_init(&async->controller_lock);
    lt_mutex_init(&async->pending_lock);
    lt_condition_init(&async->pending_condition);
    atomic_init(&async->stop_requested, false);
    if (pthread_create(&async->thread, NULL,
                       lt_async_thread_entry, async) != 0) {
        lt_condition_destroy(&async->pending_condition);
        lt_mutex_destroy(&async->pending_lock);
        lt_mutex_destroy(&async->controller_lock);
        local_tracker_controller_destroy(async->controller);
        free(async);
        lt_set_error(error, error_capacity, "Worker thread creation failed");
        return NULL;
    }
    async->thread_valid = true;
    return async;
}

static void lt_async_reset_pending(LocalTrackerAsync *async)
{
    lt_mutex_lock(&async->pending_lock);
    lt_pending_clear(async);
    async->pending_sequence = 0U;
    async->processing_sequence = 0U;
    lt_mutex_unlock(&async->pending_lock);
}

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
    size_t message_capacity)
{
    bool result;
    if (async == NULL) {
        lt_set_error(message, message_capacity, "Async controller is null");
        return false;
    }
    lt_async_reset_pending(async);
    lt_mutex_lock(&async->controller_lock);
    result = lt_start(async->controller, frame, bbox, camera_key, track_cam_id,
                      has_now_ms, now_ms, true, lt_monotonic_now_us(),
                      has_camera_timestamp_us, camera_timestamp_us,
                      message, message_capacity);
    lt_mutex_unlock(&async->controller_lock);
    return result;
}

void local_tracker_async_stop(LocalTrackerAsync *async, const char *reason)
{
    if (async == NULL) {
        return;
    }
    lt_async_reset_pending(async);
    lt_mutex_lock(&async->controller_lock);
    lt_stop(async->controller, reason);
    lt_mutex_unlock(&async->controller_lock);
}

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
    size_t error_capacity)
{
    double processing_scale;
    LocalTrackerFrame tracking_frame;
    LocalTrackerOwnedFrame owned_frame;
    LocalTrackerPendingFrame pending;
    unsigned char *copy = NULL;
    bool active;
    if (async == NULL) {
        lt_set_error(error, error_capacity, "Async controller is null");
        return false;
    }
    lt_mutex_lock(&async->controller_lock);
    active = local_tracker_controller_is_active(async->controller);
    processing_scale = active
                           ? lt_clamp_scale(
                                 async->controller->state.processing_scale)
                           : 1.0f;
    lt_mutex_unlock(&async->controller_lock);
    if (!active) {
        return true;
    }
    if (!lt_frame_is_valid(frame)) {
        lt_set_error(error, error_capacity, "Invalid frame");
        return false;
    }
    if (!lt_prepare_scaled_frame(&async->controller->backend, frame,
                                 processing_scale, &tracking_frame,
                                 &owned_frame, error, error_capacity)) {
        return false;
    }
    if (!lt_pending_copy_frame(&tracking_frame, &copy)) {
        lt_release_scaled_frame(&async->controller->backend, &owned_frame);
        lt_set_error(error, error_capacity, "Frame copy allocation failed");
        return false;
    }
    lt_release_scaled_frame(&async->controller->backend, &owned_frame);
    memset(&pending, 0, sizeof(pending));
    pending.data = copy;
    pending.width = tracking_frame.width;
    pending.height = tracking_frame.height;
    pending.channels = tracking_frame.channels;
    pending.stride = (size_t)tracking_frame.width *
                     (size_t)tracking_frame.channels;
    pending.source_width = frame->width;
    pending.source_height = frame->height;
    pending.now_ms = has_now_ms ? now_ms : lt_wall_now_ms();
    pending.owl_timestamp_us = has_owl_timestamp_us
                                   ? owl_timestamp_us : lt_monotonic_now_us();
    pending.camera_timestamp_us =
        has_camera_timestamp_us ? camera_timestamp_us : 0;
    pending.has_frame = true;

    lt_mutex_lock(&async->pending_lock);
    lt_pending_clear(async);
    ++async->pending_sequence;
    pending.sequence = async->pending_sequence;
    async->pending = pending;
    lt_condition_signal(&async->pending_condition);
    lt_mutex_unlock(&async->pending_lock);
    return true;
}

bool local_tracker_async_is_active(LocalTrackerAsync *async)
{
    bool active;
    if (async == NULL) {
        return false;
    }
    lt_mutex_lock(&async->controller_lock);
    active = local_tracker_controller_is_active(async->controller);
    lt_mutex_unlock(&async->controller_lock);
    return active;
}

bool local_tracker_async_get_state(
    LocalTrackerAsync *async,
    LocalTrackerState *state,
    char *error,
    size_t error_capacity)
{
    bool result;
    if (async == NULL) {
        lt_set_error(error, error_capacity, "Async controller is null");
        return false;
    }
    lt_mutex_lock(&async->controller_lock);
    result = local_tracker_controller_get_state(async->controller, state,
                                                error, error_capacity);
    lt_mutex_unlock(&async->controller_lock);
    return result;
}

bool local_tracker_async_get_bbox(LocalTrackerAsync *async, int bbox[4])
{
    bool result;
    if (async == NULL) {
        return false;
    }
    lt_mutex_lock(&async->controller_lock);
    result = local_tracker_controller_get_bbox(async->controller, bbox);
    lt_mutex_unlock(&async->controller_lock);
    return result;
}

bool local_tracker_async_get_history_points(
    LocalTrackerAsync *async,
    LocalTrackerCoordinate **points,
    size_t *count)
{
    bool result;
    if (async == NULL) {
        return false;
    }
    lt_mutex_lock(&async->controller_lock);
    result = local_tracker_controller_get_history_points(
        async->controller, points, count);
    lt_mutex_unlock(&async->controller_lock);
    return result;
}

void local_tracker_async_shutdown(LocalTrackerAsync *async)
{
    if (async == NULL) {
        return;
    }
    lt_flag_set(&async->stop_requested, true);
    lt_mutex_lock(&async->pending_lock);
    lt_condition_signal(&async->pending_condition);
    lt_mutex_unlock(&async->pending_lock);
    if (async->thread_valid) {
        (void)pthread_join(async->thread, NULL);
        async->thread_valid = false;
    }
    lt_mutex_lock(&async->controller_lock);
    lt_stop(async->controller, async->controller->state.stop_reason);
    lt_mutex_unlock(&async->controller_lock);
    lt_mutex_lock(&async->pending_lock);
    lt_pending_clear(async);
    lt_mutex_unlock(&async->pending_lock);
}

void local_tracker_async_destroy(LocalTrackerAsync *async)
{
    if (async == NULL) {
        return;
    }
    local_tracker_async_shutdown(async);
    lt_condition_destroy(&async->pending_condition);
    lt_mutex_destroy(&async->pending_lock);
    lt_mutex_destroy(&async->controller_lock);
    local_tracker_controller_destroy(async->controller);
    free(async);
}
