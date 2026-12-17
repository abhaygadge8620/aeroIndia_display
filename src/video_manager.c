#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "video_manager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>

#include <pthread.h>
#include <errno.h>

static bool vm_mutex_init(VmMutex *mutex)
{
    return pthread_mutex_init(mutex, NULL) == 0;
}
static void vm_mutex_destroy(VmMutex *mutex)
{
    (void)pthread_mutex_destroy(mutex);
}
static void vm_mutex_lock(VmMutex *mutex)
{
    (void)pthread_mutex_lock(mutex);
}
static void vm_mutex_unlock(VmMutex *mutex)
{
    (void)pthread_mutex_unlock(mutex);
}
static void vm_condition_init(VmCondition *condition)
{
    (void)pthread_cond_init(condition, NULL);
}
static void vm_condition_broadcast(VmCondition *condition)
{
    (void)pthread_cond_broadcast(condition);
}
static void vm_sleep_ms(unsigned int milliseconds)
{
    struct timespec delay = {
        (time_t)(milliseconds / 1000U),
        (long)(milliseconds % 1000U) * 1000000L
    };
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR)
    {
    }
}
static double vm_monotonic_seconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0.0;
    return (double)now.tv_sec + (double)now.tv_nsec / 1000000000.0;
}

static bool vm_set_capture_options_if_absent(const char *options)
{
    if (options == NULL || getenv("OPENCV_FFMPEG_CAPTURE_OPTIONS") != NULL)
        return true;
    return setenv("OPENCV_FFMPEG_CAPTURE_OPTIONS", options, 0) == 0;
}

#define VM_ERROR_CAPACITY 512U
#define VM_NAME_CAPACITY 128U
#define VM_PATH_CAPACITY 1024U
#define VM_FOURCC_CAPACITY 5U
#define VM_RTSP_OPTIONS_CAPACITY 512U

/* A grab returning faster than this came from a decoder/network buffer. */
#define VM_DRAIN_BUFFERED_SEC 0.004

enum
{
    VM_BACKEND_DEFAULT = 0,
    VM_BACKEND_V4L2 = 200,
    VM_BACKEND_FFMPEG = 1900
};

static bool vm_copy_string(char *destination, size_t capacity,
                           const char *source)
{
    size_t length;
    if (destination == NULL || capacity == 0 || source == NULL)
        return false;
    length = strlen(source);
    if (length >= capacity)
        return false;
    memcpy(destination, source, length + 1);
    return true;
}

static double vm_max(double left, double right)
{
    return right > left ? right : left;
}

static uint32_t vm_crc32_update(uint32_t crc, const unsigned char *data,
                                size_t length)
{
    crc = ~crc;
    for (size_t i = 0; i < length; ++i)
    {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320U & (uint32_t)-(int32_t)(crc & 1U));
    }
    return ~crc;
}

static bool vm_frame_valid(const VmFrameView *frame)
{
    size_t minimum_stride;
    if (frame == NULL || frame->data == NULL || frame->width <= 0 ||
        frame->height <= 0 || frame->channels <= 0)
        return false;
    if ((size_t)frame->width > (size_t)-1 / (size_t)frame->channels)
        return false;
    minimum_stride = (size_t)frame->width * (size_t)frame->channels;
    return frame->stride >= minimum_stride;
}

static bool vm_frame_clone(const VmFrameView *source, VmOwnedFrame *output)
{
    size_t row_bytes, total_bytes;
    unsigned char *copy;
    if (output == NULL || !vm_frame_valid(source))
        return false;
    row_bytes = (size_t)source->width * (size_t)source->channels;
    if ((size_t)source->height > (size_t)-1 / row_bytes)
        return false;
    total_bytes = row_bytes * (size_t)source->height;
    copy = (unsigned char *)malloc(total_bytes);
    if (copy == NULL)
        return false;
    for (int y = 0; y < source->height; ++y)
        memcpy(copy + (size_t)y * row_bytes,
               source->data + (size_t)y * source->stride, row_bytes);
    output->data = copy;
    output->width = source->width;
    output->height = source->height;
    output->channels = source->channels;
    output->stride = row_bytes;
    return true;
}

static void vm_owned_frame_clear(VmOwnedFrame *frame)
{
    if (frame == NULL)
        return;
    free(frame->data);
    memset(frame, 0, sizeof(*frame));
}

static uint32_t vm_frame_signature(const VmFrameView *frame)
{
    uint32_t signature = 0;
    unsigned char *row_sample;
    size_t sample_row_bytes;

    if (!vm_frame_valid(frame))
        return 0;
    sample_row_bytes = ((size_t)frame->width + 15U) / 16U *
                       (size_t)frame->channels;
    row_sample = (unsigned char *)malloc(sample_row_bytes);
    if (row_sample == NULL)
    {
        for (int y = 0; y < frame->height; y += 16)
            signature = vm_crc32_update(signature,
                frame->data + (size_t)y * frame->stride,
                (size_t)frame->width * (size_t)frame->channels);
        return signature;
    }

    for (int y = 0; y < frame->height; y += 16)
    {
        size_t offset = 0;
        const unsigned char *row = frame->data + (size_t)y * frame->stride;
        for (int x = 0; x < frame->width; x += 16)
        {
            for (int channel = 0; channel < frame->channels; ++channel)
                row_sample[offset++] =
                    row[(size_t)x * (size_t)frame->channels +
                        (size_t)channel];
        }
        signature = vm_crc32_update(signature, row_sample, offset);
    }
    free(row_sample);
    return signature;
}

static bool vm_capture_acquire_frame(VideoManager *manager,
                                     VmFrameView *frame)
{
    char ignored_error[VM_ERROR_CAPACITY] = "";
    bool success;
    if (manager->capture == NULL)
    {
        (void)snprintf(manager->error, sizeof(manager->error),
                       "Video source has been released.");
        return false;
    }
    if (manager->grab_latest)
    {
        double grab_started = vm_monotonic_seconds();
        if (manager->backend.grab == NULL ||
            !manager->backend.grab(manager->backend.context,
                                   manager->capture))
            return false;
        /* Drain only frames that were already buffered.  A grab that had to
         * wait for the source returned a fresh frame, so draining further
         * would just throttle a live stream (e.g. 30 fps down to 6). */
        bool buffered = vm_monotonic_seconds() - grab_started <=
                        VM_DRAIN_BUFFERED_SEC;
        for (int drained = 0; buffered && drained < manager->drain_grabs; )
        {
            double started = vm_monotonic_seconds();
            if (!manager->backend.grab(manager->backend.context,
                                       manager->capture))
                break;
            ++drained;
            if (vm_monotonic_seconds() - started > VM_DRAIN_BUFFERED_SEC)
                break;
        }
        if (manager->backend.retrieve == NULL)
            return false;
        success = manager->backend.retrieve(manager->backend.context,
            manager->capture, frame, ignored_error, sizeof(ignored_error));
    }
    else
    {
        if (manager->backend.read == NULL)
            return false;
        success = manager->backend.read(manager->backend.context,
            manager->capture, frame, ignored_error, sizeof(ignored_error));
    }
    return success && vm_frame_valid(frame);
}

static void vm_reader_publish_frame(VideoManager *manager,
                                    const VmFrameView *frame)
{
    VmOwnedFrame copy = {0};
    uint32_t signature;
    double now;
    if (!vm_frame_clone(frame, &copy))
        return;
    signature = vm_frame_signature(frame);
    now = vm_monotonic_seconds();

    vm_mutex_lock(&manager->frame_mutex);
    vm_owned_frame_clear(&manager->latest_frame);
    manager->latest_frame = copy;
    manager->has_latest_frame = true;
    manager->latest_frame_time = now;
    ++manager->latest_generation;
    if (!manager->has_signature ||
        signature != manager->latest_frame_signature)
    {
        manager->latest_frame_signature = signature;
        manager->has_signature = true;
        manager->latest_frame_change_time = now;
    }
    vm_condition_broadcast(&manager->frame_condition);
    vm_mutex_unlock(&manager->frame_mutex);
}

static void *vm_reader_thread(void *context)
{
    VideoManager *manager = (VideoManager *)context;
    for (;;)
    {
        VmFrameView frame = {0};
        bool stop;
        vm_mutex_lock(&manager->frame_mutex);
        stop = manager->stop_requested;
        vm_mutex_unlock(&manager->frame_mutex);
        if (stop)
            break;

        vm_mutex_lock(&manager->capture_mutex);
        if (manager->capture == NULL)
        {
            /* Detached or released: the reader has nothing left to read. */
            vm_mutex_unlock(&manager->capture_mutex);
            break;
        }
        bool captured = vm_capture_acquire_frame(manager, &frame);
        if (captured)
            vm_reader_publish_frame(manager, &frame);
        vm_mutex_unlock(&manager->capture_mutex);
        if (!captured)
        {
            vm_sleep_ms(2);
            continue;
        }
    }
    return NULL;
}

static bool vm_start_reader(VideoManager *manager)
{
    if (pthread_create(&manager->reader_thread, NULL,
                       vm_reader_thread, manager) != 0)
        return false;
    manager->reader_started = true;
    return true;
}

static void vm_join_reader(VideoManager *manager, double timeout_sec)
{
    (void)timeout_sec;
    if (!manager->reader_started)
        return;
    (void)pthread_join(manager->reader_thread, NULL);
    manager->reader_started = false;
}

static bool vm_wait_frame(VideoManager *manager, bool wait_for_new_frame,
                          bool include_metadata, VmFrameResult *result)
{
    double deadline;
    uint64_t current_generation;
    bool is_new_frame;

    if (result == NULL)
        return false;
    memset(result, 0, sizeof(*result));
    deadline = vm_monotonic_seconds() + manager->frame_timeout_sec;
    vm_mutex_lock(&manager->frame_mutex);
    while (!manager->has_latest_frame ||
           (wait_for_new_frame &&
            manager->latest_generation <= manager->last_read_generation))
    {
        double remaining = deadline - vm_monotonic_seconds();
        if (remaining <= 0.0)
        {
            vm_mutex_unlock(&manager->frame_mutex);
            (void)snprintf(manager->error, sizeof(manager->error),
                           "Timed out waiting for frame from video source.");
            return false;
        }
        {
            struct timespec absolute_deadline;
            if (clock_gettime(CLOCK_REALTIME, &absolute_deadline) != 0)
            {
                vm_mutex_unlock(&manager->frame_mutex);
                (void)snprintf(manager->error, sizeof(manager->error),
                               "Failed to determine frame wait deadline.");
                return false;
            }
            absolute_deadline.tv_sec += (time_t)remaining;
            absolute_deadline.tv_nsec +=
                (long)((remaining - floor(remaining)) * 1000000000.0);
            if (absolute_deadline.tv_nsec >= 1000000000L)
            {
                ++absolute_deadline.tv_sec;
                absolute_deadline.tv_nsec -= 1000000000L;
            }
            (void)pthread_cond_timedwait(&manager->frame_condition,
                &manager->frame_mutex, &absolute_deadline);
        }
    }

    {
        double frame_age = vm_monotonic_seconds() -
                           manager->latest_frame_time;
        if (frame_age > manager->frame_timeout_sec)
        {
            vm_mutex_unlock(&manager->frame_mutex);
            (void)snprintf(manager->error, sizeof(manager->error),
                "Video source stalled; last frame age %.1fs exceeds timeout.",
                frame_age);
            return false;
        }
        if (manager->frozen_frame_timeout_sec > 0.0 &&
            manager->latest_frame_change_time > 0.0)
        {
            double frozen_age = vm_monotonic_seconds() -
                                manager->latest_frame_change_time;
            if (frozen_age > manager->frozen_frame_timeout_sec)
            {
                vm_mutex_unlock(&manager->frame_mutex);
                (void)snprintf(manager->error, sizeof(manager->error),
                    "Video source frozen; frame content unchanged for %.1fs.",
                    frozen_age);
                return false;
            }
        }
    }

    current_generation = manager->latest_generation;
    is_new_frame = current_generation > manager->last_read_generation;
    manager->last_read_generation = current_generation;
    result->width = manager->latest_frame.width;
    result->height = manager->latest_frame.height;
    result->channels = manager->latest_frame.channels;
    result->stride = manager->latest_frame.stride;
    result->generation = current_generation;
    result->is_new_frame = is_new_frame;
    if (include_metadata)
    {
        size_t bytes = manager->latest_frame.stride *
                       (size_t)manager->latest_frame.height;
        result->data = (unsigned char *)malloc(bytes);
        if (result->data == NULL)
        {
            vm_mutex_unlock(&manager->frame_mutex);
            (void)snprintf(manager->error, sizeof(manager->error),
                           "Failed to copy latest video frame.");
            return false;
        }
        memcpy(result->data, manager->latest_frame.data, bytes);
    }
    else
    {
        size_t bytes = manager->latest_frame.stride *
                       (size_t)manager->latest_frame.height;
        result->data = (unsigned char *)malloc(bytes);
        if (result->data == NULL)
        {
            vm_mutex_unlock(&manager->frame_mutex);
            (void)snprintf(manager->error, sizeof(manager->error),
                           "Failed to copy latest video frame.");
            return false;
        }
        memcpy(result->data, manager->latest_frame.data, bytes);
    }
    vm_mutex_unlock(&manager->frame_mutex);
    return true;
}

static bool vm_parse_decimal(const char *text, double *value)
{
    char *end;
    double parsed;
    if (text == NULL || value == NULL)
        return false;
    parsed = strtod(text, &end);
    if (end == text || !isfinite(parsed))
        return false;
    *value = parsed;
    return true;
}

static char *vm_trim(char *text)
{
    char *end;
    while (*text != '\0' && isspace((unsigned char)*text))
        ++text;
    end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1]))
        --end;
    *end = '\0';
    return text;
}

static bool vm_parse_mode_line(const char *line, char fourcc[5])
{
    const char *left = strchr(line, '\'');
    const char *right;
    if (left == NULL)
        return false;
    right = strchr(left + 1, '\'');
    if (right == NULL || right - left != 5)
        return false;
    for (int i = 0; i < 4; ++i)
        fourcc[i] = (char)toupper((unsigned char)left[i + 1]);
    fourcc[4] = '\0';
    return true;
}

static bool vm_parse_size_line(const char *line, int *width, int *height)
{
    const char *cursor = strstr(line, "Size:");
    if (cursor == NULL || strstr(cursor, "Discrete") == NULL)
        return false;
    cursor = strchr(cursor, ':') + 1;
    while (isspace((unsigned char)*cursor))
        ++cursor;
    if (strncmp(cursor, "Discrete", 8) != 0)
        return false;
    cursor += 8;
    while (isspace((unsigned char)*cursor))
        ++cursor;
    {
        char *end;
        long parsed_width = strtol(cursor, &end, 10);
        if (end == cursor || parsed_width <= 0 || parsed_width > 2147483647L ||
            *end != 'x')
            return false;
        cursor = end + 1;
        long parsed_height = strtol(cursor, &end, 10);
        if (end == cursor || parsed_height <= 0 ||
            parsed_height > 2147483647L)
            return false;
        *width = (int)parsed_width;
        *height = (int)parsed_height;
        return true;
    }
}

static bool vm_parse_interval_line(const char *line, double *fps)
{
    const char *cursor = strstr(line, "Interval:");
    const char *open;
    if (cursor == NULL || strstr(cursor, "Discrete") == NULL)
        return false;
    open = strchr(cursor, '(');
    if (open == NULL)
        return false;
    ++open;
    while (isspace((unsigned char)*open))
        ++open;
    return vm_parse_decimal(open, fps) && strstr(open, "fps") != NULL;
}

static bool vm_select_max_mode(const char *output,
                               const char *preferred_fourcc,
                               VmCaptureMode *selected)
{
    VmCaptureMode *modes = NULL;
    size_t count = 0, capacity = 0;
    char current_fourcc[VM_FOURCC_CAPACITY] = "";
    int current_width = 0, current_height = 0;
    bool has_current_size = false;
    char *copy, *cursor;
    bool found = false;
    VmCaptureMode best = {0};

    if (output == NULL || selected == NULL)
        return false;
    copy = (char *)malloc(strlen(output) + 1);
    if (copy == NULL)
        return false;
    strcpy(copy, output);
    cursor = copy;
    while (cursor != NULL)
    {
        char *line = cursor;
        char *newline = strchr(cursor, '\n');
        if (newline != NULL)
        {
            *newline = '\0';
            cursor = newline + 1;
        }
        else
            cursor = NULL;
        line = vm_trim(line);
        if (vm_parse_mode_line(line, current_fourcc))
        {
            has_current_size = false;
            continue;
        }
        if (current_fourcc[0] != '\0' &&
            vm_parse_size_line(line, &current_width, &current_height))
        {
            VmCaptureMode mode = {current_width, current_height, "", 0.0};
            strcpy(mode.fourcc, current_fourcc);
            if (count == capacity)
            {
                size_t new_capacity = capacity == 0 ? 16 : capacity * 2;
                VmCaptureMode *new_modes = (VmCaptureMode *)realloc(
                    modes, new_capacity * sizeof(*modes));
                if (new_modes == NULL)
                {
                    free(modes);
                    free(copy);
                    return false;
                }
                modes = new_modes;
                capacity = new_capacity;
            }
            modes[count++] = mode;
            has_current_size = true;
            continue;
        }
        if (has_current_size && count > 0)
        {
            double fps;
            if (vm_parse_interval_line(line, &fps))
            {
                VmCaptureMode mode = {
                    current_width, current_height, "", fps
                };
                strcpy(mode.fourcc, current_fourcc);
                if (count == capacity)
                {
                    size_t new_capacity = capacity == 0 ? 16 : capacity * 2;
                    VmCaptureMode *new_modes = (VmCaptureMode *)realloc(
                        modes, new_capacity * sizeof(*modes));
                    if (new_modes == NULL)
                    {
                        free(modes);
                        free(copy);
                        return false;
                    }
                    modes = new_modes;
                    capacity = new_capacity;
                }
                modes[count++] = mode;
            }
        }
    }

    for (size_t i = 0; i < count; ++i)
    {
        VmCaptureMode mode = modes[i];
        if (preferred_fourcc != NULL && preferred_fourcc[0] != '\0' &&
            strcmp(mode.fourcc, preferred_fourcc) != 0)
            continue;
        if (!found ||
            (int64_t)mode.width * mode.height >
                (int64_t)best.width * best.height ||
            ((int64_t)mode.width * mode.height ==
                 (int64_t)best.width * best.height &&
             (mode.fps > best.fps ||
              (mode.fps == best.fps &&
               (mode.width > best.width ||
                (mode.width == best.width &&
                 mode.height > best.height))))))
        {
            best = mode;
            found = true;
        }
    }

    if (!found && preferred_fourcc != NULL && preferred_fourcc[0] != '\0')
    {
        for (size_t i = 0; i < count; ++i)
        {
            VmCaptureMode mode = modes[i];
            if (!found ||
                (int64_t)mode.width * mode.height >
                    (int64_t)best.width * best.height ||
                ((int64_t)mode.width * mode.height ==
                     (int64_t)best.width * best.height &&
                 (mode.fps > best.fps ||
                  (mode.fps == best.fps &&
                   (mode.width > best.width ||
                    (mode.width == best.width &&
                     mode.height > best.height))))))
            {
                best = mode;
                found = true;
            }
        }
    }
    free(modes);
    free(copy);
    if (found)
        *selected = best;
    return found;
}

static bool vm_is_rtsp(const char *source)
{
    return source != NULL && strlen(source) >= 7 &&
        (tolower((unsigned char)source[0]) == 'r') &&
        (tolower((unsigned char)source[1]) == 't') &&
        (tolower((unsigned char)source[2]) == 's') &&
        (tolower((unsigned char)source[3]) == 'p') &&
        strncmp(source + 4, "://", 3) == 0;
}

static bool vm_is_v4l2(const char *source)
{
    return source != NULL && strncmp(source, "/dev/video", 10) == 0;
}

static bool vm_open_capture(VideoManager *manager,
                            int backend,
                            void **capture,
                            char *error,
                            size_t error_capacity)
{
    if (manager->backend.open == NULL)
        return false;
    return manager->backend.open(manager->backend.context,
        manager->source_kind, manager->source_path, manager->source_index,
        backend, manager->open_timeout_sec, manager->frame_timeout_sec,
        manager->low_latency, manager->rtsp_transport,
        manager->rtsp_capture_options, capture, error, error_capacity);
}

static void vm_release_capture(VideoManager *manager, void *capture)
{
    if (capture != NULL && manager->backend.release != NULL)
        manager->backend.release(manager->backend.context, capture);
}

static void vm_configure_capture(VideoManager *manager,
                                 int buffer_size,
                                 bool has_buffer_size)
{
    int requested_width = manager->requested_width;
    int requested_height = manager->requested_height;
    double requested_fps = 0.0;
    char requested_fourcc[VM_FOURCC_CAPACITY];
    strcpy(requested_fourcc, manager->requested_fourcc);

    if (manager->capture == NULL || !manager->is_v4l2_device)
        goto capture_buffer;
    if (requested_width <= 0 && requested_height <= 0 &&
        manager->backend.probe_v4l2_modes != NULL)
    {
        char output[65536];
        char ignored_error[VM_ERROR_CAPACITY] = "";
        VmCaptureMode mode;
        if (manager->backend.probe_v4l2_modes(manager->backend.context,
                manager->source_path, output, sizeof(output),
                ignored_error, sizeof(ignored_error)) &&
            vm_select_max_mode(output, requested_fourcc, &mode))
        {
            requested_width = mode.width;
            requested_height = mode.height;
            requested_fps = mode.fps;
            if (requested_fourcc[0] == '\0')
                strcpy(requested_fourcc, mode.fourcc);
            manager->auto_mode = mode;
            if (requested_fourcc[0] != '\0')
                strcpy(manager->auto_mode.fourcc, requested_fourcc);
            manager->has_auto_mode = true;
        }
    }
    if (manager->backend.set_property != NULL)
    {
        if (requested_fourcc[0] != '\0')
        {
            uint32_t fourcc = (uint32_t)(unsigned char)requested_fourcc[0] |
                ((uint32_t)(unsigned char)requested_fourcc[1] << 8) |
                ((uint32_t)(unsigned char)requested_fourcc[2] << 16) |
                ((uint32_t)(unsigned char)requested_fourcc[3] << 24);
            (void)manager->backend.set_property(manager->backend.context,
                manager->capture, VM_PROP_FOURCC, (double)fourcc);
        }
        if (requested_width > 0)
            (void)manager->backend.set_property(manager->backend.context,
                manager->capture, VM_PROP_FRAME_WIDTH, requested_width);
        if (requested_height > 0)
            (void)manager->backend.set_property(manager->backend.context,
                manager->capture, VM_PROP_FRAME_HEIGHT, requested_height);
        if (requested_fps > 0.0)
            (void)manager->backend.set_property(manager->backend.context,
                manager->capture, VM_PROP_FPS, requested_fps);
    }

capture_buffer:
    if (has_buffer_size && manager->backend.set_property != NULL)
        (void)manager->backend.set_property(manager->backend.context,
            manager->capture, VM_PROP_BUFFER_SIZE, buffer_size);
}

static void vm_log_opened(VideoManager *manager)
{
    if (manager->has_auto_mode)
    {
        printf("%s requested capture mode: auto-max %dx%d",
               manager->name, manager->auto_mode.width,
               manager->auto_mode.height);
        if (manager->auto_mode.fourcc[0] != '\0')
            printf(", FOURCC=%s", manager->auto_mode.fourcc);
        if (manager->auto_mode.fps > 0.0)
            printf(", FPS=%.2f", manager->auto_mode.fps);
        putchar('\n');
    }
    else if (manager->requested_width > 0 || manager->requested_height > 0 ||
             manager->requested_fourcc[0] != '\0')
    {
        printf("%s requested capture mode: ", manager->name);
        if (manager->requested_width > 0 && manager->requested_height > 0)
            printf("%dx%d", manager->requested_width,
                   manager->requested_height);
        else if (manager->requested_width > 0)
            printf("width=%d", manager->requested_width);
        else if (manager->requested_height > 0)
            printf("height=%d", manager->requested_height);
        if (manager->requested_fourcc[0] != '\0')
            printf("%sFOURCC=%s",
                manager->requested_width > 0 ||
                manager->requested_height > 0 ? ", " : "",
                manager->requested_fourcc);
        putchar('\n');
    }
    printf("%s opened with resolution: %dx%d", manager->name,
           manager->width, manager->height);
    if (manager->fps > 0.0)
        printf(" @ %.2ffps", manager->fps);
    putchar('\n');
}

bool video_manager_init(VideoManager *manager,
                        const VmCaptureBackend *backend,
                        VmSourceKind source_kind,
                        const char *source_path,
                        int source_index,
                        bool has_source_backend,
                        int source_backend,
                        const char *name,
                        bool low_latency,
                        const char *rtsp_transport,
                        bool has_buffer_size,
                        int buffer_size,
                        int drain_grabs,
                        bool threaded,
                        bool grab_latest,
                        double open_timeout_sec,
                        double frame_timeout_sec,
                        double frozen_frame_timeout_sec,
                        int requested_width,
                        int requested_height,
                        const char *requested_fourcc,
                        bool wait_for_new_frame,
                        char *error,
                        size_t error_capacity)
{
    int selected_backend, fallback_backend;
    char open_error[VM_ERROR_CAPACITY] = "";

    if (manager == NULL || backend == NULL || backend->open == NULL ||
        backend->is_opened == NULL ||
        (source_kind == VM_SOURCE_PATH && source_path == NULL))
        return false;
    memset(manager, 0, sizeof(*manager));
    manager->backend = *backend;
    manager->source_kind = source_kind;
    manager->source_index = source_index;
    manager->source_backend = source_backend;
    manager->has_source_backend = has_source_backend;
    manager->low_latency = low_latency;
    manager->drain_grabs = drain_grabs < 0 ? 0 : drain_grabs;
    manager->open_timeout_sec = vm_max(0.1, open_timeout_sec);
    manager->frame_timeout_sec = vm_max(0.1, frame_timeout_sec);
    manager->frozen_frame_timeout_sec =
        vm_max(0.0, frozen_frame_timeout_sec);
    manager->requested_width = requested_width < 0 ? 0 : requested_width;
    manager->requested_height = requested_height < 0 ? 0 : requested_height;
    manager->wait_for_new_frame = wait_for_new_frame;
    manager->grab_latest = grab_latest;
    manager->is_rtsp = source_kind == VM_SOURCE_PATH &&
                       vm_is_rtsp(source_path);
    manager->is_v4l2_device = source_kind == VM_SOURCE_PATH &&
                              vm_is_v4l2(source_path);
    manager->latest_frame_signature = 0;
    manager->latest_frame_change_time = 0.0;
    manager->latest_generation = 0;
    manager->last_read_generation = 0;
    if (!vm_copy_string(manager->name, sizeof(manager->name),
                        name != NULL ? name : "Video Source"))
        goto invalid_argument;
    if (source_kind == VM_SOURCE_PATH &&
        !vm_copy_string(manager->source_path,
                        sizeof(manager->source_path), source_path))
        goto invalid_argument;
    if (!vm_copy_string(manager->rtsp_transport,
                        sizeof(manager->rtsp_transport),
                        rtsp_transport != NULL ? rtsp_transport : "udp"))
        goto invalid_argument;
    if (requested_fourcc != NULL)
    {
        size_t length = strlen(requested_fourcc);
        size_t start = 0;
        while (start < length && isspace((unsigned char)requested_fourcc[start]))
            ++start;
        while (length > start &&
               isspace((unsigned char)requested_fourcc[length - 1]))
            --length;
        size_t copy_length = length - start;
        if (copy_length > 4)
            copy_length = 4;
        for (size_t i = 0; i < copy_length; ++i)
            manager->requested_fourcc[i] =
                (char)toupper((unsigned char)requested_fourcc[start + i]);
        manager->requested_fourcc[copy_length] = '\0';
    }

    if (manager->is_rtsp && low_latency)
    {
        int timeout_us = (int)vm_max(100000.0,
            floor(manager->open_timeout_sec * 1000000.0));
        int read_timeout_us = (int)vm_max(100000.0,
            floor(manager->frame_timeout_sec * 1000000.0));
        (void)snprintf(manager->rtsp_capture_options,
            sizeof(manager->rtsp_capture_options),
            "rtsp_transport;%s|fflags;nobuffer|flags;low_delay|max_delay;0|"
            "reorder_queue_size;0|framedrop;1|sync;0|fpsprobesize;1|"
            "analyzeduration;0|probesize;32|timeout;%d|stimeout;%d|rw_timeout;%d",
            manager->rtsp_transport, timeout_us, timeout_us, read_timeout_us);
        if (!vm_set_capture_options_if_absent(
                manager->rtsp_capture_options))
        {
            if (error != NULL && error_capacity > 0)
                (void)snprintf(error, error_capacity,
                    "Failed to set FFmpeg capture options for RTSP source.");
            return false;
        }
    }

    if (!vm_mutex_init(&manager->capture_mutex))
        goto synchronization_error;
    manager->capture_mutex_initialized = true;
    if (!vm_mutex_init(&manager->frame_mutex))
        goto synchronization_error;
    manager->frame_mutex_initialized = true;
    vm_condition_init(&manager->frame_condition);
    manager->frame_condition_initialized = true;

    selected_backend = has_source_backend ? source_backend :
        (manager->is_rtsp ? VM_BACKEND_FFMPEG :
         (manager->is_v4l2_device ? VM_BACKEND_V4L2 : VM_BACKEND_DEFAULT));
    if (!vm_open_capture(manager, selected_backend, &manager->capture,
                         open_error, sizeof(open_error)) ||
        manager->capture == NULL ||
        manager->backend.is_opened == NULL ||
        !manager->backend.is_opened(manager->backend.context,
                                    manager->capture))
    {
        vm_release_capture(manager, manager->capture);
        manager->capture = NULL;
        if (source_kind == VM_SOURCE_PATH)
        {
            /* main.py falls back to FFmpeg for RTSP; do the same for every
             * network URL so "any backend" never treats it as a file name. */
            fallback_backend = (manager->is_rtsp ||
                                strstr(manager->source_path, "://") != NULL)
                ? VM_BACKEND_FFMPEG : VM_BACKEND_DEFAULT;
            if (!vm_open_capture(manager, fallback_backend,
                    &manager->capture, open_error, sizeof(open_error)) ||
                manager->capture == NULL ||
                manager->backend.is_opened == NULL ||
                !manager->backend.is_opened(manager->backend.context,
                                            manager->capture))
            {
                vm_release_capture(manager, manager->capture);
                manager->capture = NULL;
            }
        }
        else if (source_kind == VM_SOURCE_INDEX)
        {
            if (!vm_open_capture(manager, VM_BACKEND_DEFAULT,
                    &manager->capture, open_error, sizeof(open_error)) ||
                manager->capture == NULL ||
                manager->backend.is_opened == NULL ||
                !manager->backend.is_opened(manager->backend.context,
                                            manager->capture))
            {
                vm_release_capture(manager, manager->capture);
                manager->capture = NULL;
            }
        }
    }
    if (manager->capture == NULL)
    {
        if (error != NULL && error_capacity > 0)
            (void)snprintf(error, error_capacity, "Failed to open %s.%s%s",
                manager->name, open_error[0] ? " " : "",
                open_error);
        goto cleanup_failed;
    }

    vm_mutex_lock(&manager->capture_mutex);
    vm_configure_capture(manager, buffer_size, has_buffer_size);
    manager->width = manager->backend.get_property != NULL
        ? (int)manager->backend.get_property(manager->backend.context,
            manager->capture, VM_PROP_FRAME_WIDTH) : 0;
    manager->height = manager->backend.get_property != NULL
        ? (int)manager->backend.get_property(manager->backend.context,
            manager->capture, VM_PROP_FRAME_HEIGHT) : 0;
    manager->fps = manager->backend.get_property != NULL
        ? manager->backend.get_property(manager->backend.context,
            manager->capture, VM_PROP_FPS) : 0.0;
    vm_mutex_unlock(&manager->capture_mutex);
    vm_log_opened(manager);

    if (threaded && !vm_start_reader(manager))
    {
        if (error != NULL && error_capacity > 0)
            (void)snprintf(error, error_capacity,
                           "Failed to start video reader thread.");
        goto cleanup_failed;
    }
    return true;

invalid_argument:
    if (error != NULL && error_capacity > 0)
        (void)snprintf(error, error_capacity,
                       "Video source name/path/options exceed supported C capacity.");
    return false;

synchronization_error:
    if (error != NULL && error_capacity > 0)
        (void)snprintf(error, error_capacity,
                       "Failed to initialize video synchronization.");

cleanup_failed:
    vm_release_capture(manager, manager->capture);
    manager->capture = NULL;
    if (manager->frame_condition_initialized)
    {
        (void)pthread_cond_destroy(&manager->frame_condition);
        manager->frame_condition_initialized = false;
    }
    if (manager->frame_mutex_initialized)
    {
        vm_mutex_destroy(&manager->frame_mutex);
        manager->frame_mutex_initialized = false;
    }
    if (manager->capture_mutex_initialized)
    {
        vm_mutex_destroy(&manager->capture_mutex);
        manager->capture_mutex_initialized = false;
    }
    return false;
}

bool video_manager_read_frame(VideoManager *manager, VmFrameResult *result)
{
    VmFrameView frame = {0};
    VmOwnedFrame copy = {0};
    char read_error[VM_ERROR_CAPACITY] = "";
    bool read_success;

    if (manager == NULL || result == NULL)
        return false;
    if (manager->reader_started)
    {
        if (!vm_wait_frame(manager, manager->wait_for_new_frame, false, result))
            return false;
        if (!manager->first_frame_shape_logged)
        {
            manager->first_frame_shape_logged = true;
            printf("First actual frame shape: %dx%d\n",
                   result->width, result->height);
        }
        return true;
    }
    vm_mutex_lock(&manager->capture_mutex);
    if (manager->capture == NULL)
    {
        vm_mutex_unlock(&manager->capture_mutex);
        (void)snprintf(manager->error, sizeof(manager->error),
                       "Video source has been released.");
        return false;
    }
    if (manager->drain_grabs > 0 && manager->backend.grab != NULL)
    {
        for (int i = 0; i < manager->drain_grabs; ++i)
        {
            if (!manager->backend.grab(manager->backend.context,
                                       manager->capture))
                break;
        }
    }
    read_success = manager->backend.read != NULL &&
        manager->backend.read(manager->backend.context, manager->capture,
                              &frame, read_error, sizeof(read_error)) &&
        vm_frame_valid(&frame);
    if (read_success && !vm_frame_clone(&frame, &copy))
    {
        vm_mutex_unlock(&manager->capture_mutex);
        (void)snprintf(manager->error, sizeof(manager->error),
                       "Failed to copy video frame.");
        return false;
    }
    vm_mutex_unlock(&manager->capture_mutex);
    if (!read_success)
    {
        vm_owned_frame_clear(&copy);
        (void)snprintf(manager->error, sizeof(manager->error),
            "Failed to read frame from video source.%s%.460s",
            read_error[0] ? " " : "", read_error);
        return false;
    }
    result->data = copy.data;
    result->width = copy.width;
    result->height = copy.height;
    result->channels = copy.channels;
    result->stride = copy.stride;
    if (!manager->first_frame_shape_logged)
    {
        manager->first_frame_shape_logged = true;
        printf("First actual frame shape: %dx%d\n",
               result->width, result->height);
    }
    result->generation = ++manager->last_read_generation;
    result->is_new_frame = true;
    return true;
}

bool video_manager_read_frame_with_metadata(VideoManager *manager,
                                            VmFrameResult *result)
{
    if (manager == NULL || result == NULL)
        return false;
    if (manager->reader_started)
    {
        bool success = vm_wait_frame(manager, manager->wait_for_new_frame,
                                     true, result);
        if (success && !manager->first_frame_shape_logged)
        {
            manager->first_frame_shape_logged = true;
            printf("First actual frame shape: %dx%d\n",
                   result->width, result->height);
        }
        return success;
    }
    if (!video_manager_read_frame(manager, result))
        return false;
    return true;
}

void video_frame_result_destroy(VmFrameResult *result)
{
    if (result == NULL)
        return;
    free(result->data);
    memset(result, 0, sizeof(*result));
}

void *video_manager_detach_capture(VideoManager *manager)
{
    void *capture;
    if (manager == NULL)
        return NULL;
    if (manager->capture_mutex_initialized)
    {
        vm_mutex_lock(&manager->capture_mutex);
        capture = manager->capture;
        manager->capture = NULL;
        vm_mutex_unlock(&manager->capture_mutex);
    }
    else
    {
        capture = manager->capture;
        manager->capture = NULL;
    }
    return capture;
}

void video_manager_release_detached_capture(const VmCaptureBackend *backend,
                                            void *capture)
{
    if (backend != NULL && capture != NULL && backend->release != NULL)
        backend->release(backend->context, capture);
}

void video_manager_release(VideoManager *manager)
{
    void *capture;
    if (manager == NULL)
        return;
    if (manager->frame_mutex_initialized)
    {
        vm_mutex_lock(&manager->frame_mutex);
        manager->stop_requested = true;
        vm_condition_broadcast(&manager->frame_condition);
        vm_mutex_unlock(&manager->frame_mutex);
    }
    if (manager->capture_mutex_initialized)
    {
        vm_mutex_lock(&manager->capture_mutex);
        capture = manager->capture;
        manager->capture = NULL;
        vm_mutex_unlock(&manager->capture_mutex);
    }
    else
        capture = manager->capture;

    vm_release_capture(manager, capture);
    vm_join_reader(manager, vm_max(1.5, manager->frame_timeout_sec + 0.5));
    vm_owned_frame_clear(&manager->latest_frame);
    if (manager->frame_condition_initialized)
        (void)pthread_cond_destroy(&manager->frame_condition);
    manager->frame_condition_initialized = false;
    if (manager->frame_mutex_initialized)
    {
        vm_mutex_destroy(&manager->frame_mutex);
        manager->frame_mutex_initialized = false;
    }
    if (manager->capture_mutex_initialized)
    {
        vm_mutex_destroy(&manager->capture_mutex);
        manager->capture_mutex_initialized = false;
    }
    if (manager->is_rtsp)
        vm_sleep_ms(50);
}

bool video_manager_get_resolution(const VideoManager *manager,
                                  int *width, int *height)
{
    if (manager == NULL || width == NULL || height == NULL)
        return false;
    *width = manager->width;
    *height = manager->height;
    return true;
}

const char *video_manager_last_error(const VideoManager *manager)
{
    return manager != NULL ? manager->error : "null video manager";
}

/* ======================================================================
 * VideoSession
 * ====================================================================== */

#define VM_SESSION_POLL_SEC 0.1
#define VM_SESSION_OPEN_GRACE_SEC 2.0
#define VM_SESSION_STOP_WAIT_SEC 1.0
#define VM_SESSION_SDI_REINIT_SEC 0.5
#define VM_SESSION_SDI_WIDTH 2048
#define VM_SESSION_SDI_HEIGHT 1080

typedef enum
{
    VM_POLL_NONE,
    VM_POLL_NEW,
    VM_POLL_FAIL
} VmPollResult;

/* One VideoManager open on a helper thread.  Whoever observes the other side
 * finished (session abandoning, or opener completing after abandonment)
 * frees it, so a wedged open never blocks the session worker. */
typedef struct
{
    pthread_mutex_t mutex;
    pthread_cond_t done_condition;
    bool done;
    bool abandoned;
    bool ok;
    VideoManager *manager;
    VmCaptureBackend backend;
    VmSessionSource source;
    VmSessionOptions options;
    char error[VM_ERROR_CAPACITY];
} VmOpenAttempt;

/* Process-wide count of in-flight open helpers, so stop() can wait for them
 * without the helpers ever touching a (possibly destroyed) session. */
static pthread_mutex_t vm_opener_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t vm_opener_condition = PTHREAD_COND_INITIALIZER;
static int vm_pending_openers;

static void vm_cond_wait_seconds(pthread_cond_t *condition,
                                 pthread_mutex_t *mutex, double seconds)
{
    struct timespec deadline;
    time_t whole;
    if (!(seconds > 0.0))
        seconds = 0.0;
    if (clock_gettime(CLOCK_REALTIME, &deadline) != 0)
        return;
    whole = (time_t)seconds;
    deadline.tv_sec += whole;
    deadline.tv_nsec += (long)((seconds - (double)whole) * 1000000000.0);
    if (deadline.tv_nsec >= 1000000000L)
    {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000L;
    }
    (void)pthread_cond_timedwait(condition, mutex, &deadline);
}

VmSharedFrame *vm_shared_frame_ref(VmSharedFrame *frame)
{
    if (frame != NULL)
        (void)__atomic_add_fetch(&frame->refcount, 1, __ATOMIC_RELAXED);
    return frame;
}

void vm_shared_frame_unref(VmSharedFrame *frame)
{
    if (frame == NULL)
        return;
    if (__atomic_sub_fetch(&frame->refcount, 1, __ATOMIC_ACQ_REL) == 0)
    {
        free(frame->data);
        free(frame);
    }
}

static VmSharedFrame *vm_shared_frame_create(const VmOwnedFrame *source,
                                             VmPixelFormat format)
{
    VmSharedFrame *frame;
    size_t pixel_bytes = format == VM_PIXEL_BGRX32 ? 4U : 3U;
    if (source == NULL || source->data == NULL || source->width <= 0 ||
        source->height <= 0 ||
        (source->channels != 1 && source->channels != 3 &&
         source->channels != 4))
        return NULL;
    if ((size_t)source->width > ((size_t)-1 / pixel_bytes) /
                                (size_t)source->height)
        return NULL;
    frame = (VmSharedFrame *)calloc(1U, sizeof(*frame));
    if (frame == NULL)
        return NULL;
    frame->width = source->width;
    frame->height = source->height;
    frame->format = format;
    frame->stride = (size_t)source->width * pixel_bytes;
    frame->data = (unsigned char *)malloc(frame->stride *
                                          (size_t)source->height);
    if (frame->data == NULL)
    {
        free(frame);
        return NULL;
    }
    for (int y = 0; y < source->height; ++y)
    {
        const unsigned char *in = source->data + (size_t)y * source->stride;
        unsigned char *out = frame->data + (size_t)y * frame->stride;
        if (source->channels == 3 && format == VM_PIXEL_BGR24)
        {
            memcpy(out, in, frame->stride);
            continue;
        }
        for (int x = 0; x < source->width; ++x)
        {
            const unsigned char *pixel = in + (size_t)x *
                                         (size_t)source->channels;
            unsigned char b = pixel[0];
            unsigned char g = source->channels == 1 ? pixel[0] : pixel[1];
            unsigned char r = source->channels == 1 ? pixel[0] : pixel[2];
            out[0] = b;
            out[1] = g;
            out[2] = r;
            if (format == VM_PIXEL_BGRX32)
                out[3] = 0xFF;
            out += pixel_bytes;
        }
    }
    frame->refcount = 1;
    return frame;
}

const char *video_session_state_name(VmSessionState state)
{
    switch (state)
    {
    case VM_SESSION_IDLE: return "IDLE";
    case VM_SESSION_OPENING: return "OPENING";
    case VM_SESSION_STREAMING: return "STREAMING";
    case VM_SESSION_RETRY_WAIT: return "RETRY_WAIT";
    case VM_SESSION_STOPPED: return "STOPPED";
    }
    return "UNKNOWN";
}

void video_session_options_init(VmSessionOptions *options)
{
    if (options == NULL)
        return;
    memset(options, 0, sizeof(*options));
    options->open_timeout_sec = 2.5;
    options->frame_timeout_sec = 2.0;
    options->frozen_frame_timeout_sec = 0.0;
    options->retry_interval_sec = 1.0;
    options->sdi_width = VM_SESSION_SDI_WIDTH;
    options->sdi_height = VM_SESSION_SDI_HEIGHT;
    options->auto_fallback = true;
    options->output_format = VM_PIXEL_BGRX32;
}

/* Must be called with session->mutex held. */
static void vm_session_set_state_locked(VideoSession *session,
    VmSessionState state, const char *label, const char *message)
{
    if (session->status.state != state)
    {
        session->status.state = state;
        session->state_since = vm_monotonic_seconds();
    }
    if (label != NULL)
        (void)vm_copy_string(session->status.label,
                             sizeof(session->status.label), label);
    if (message != NULL)
        (void)snprintf(session->status.message,
                       sizeof(session->status.message), "%s", message);
}

static bool vm_session_open_manager(VideoManager *manager,
    const VmCaptureBackend *backend, const VmSessionSource *source,
    const VmSessionOptions *options, char *error, size_t capacity)
{
    /* Same parameters as main.py open_video_source_with_config(). */
    bool is_path = source->kind == VM_SOURCE_PATH;
    bool is_v4l2 = is_path && vm_is_v4l2(source->path);
    bool is_rtsp = is_path && vm_is_rtsp(source->path);
    int width = is_v4l2 ? options->v4l2_width : 0;
    int height = is_v4l2 ? options->v4l2_height : 0;
    if (is_v4l2 && source->is_sdi && width <= 0 && height <= 0)
    {
        width = options->v4l2_width > 0 ? options->v4l2_width :
            (options->sdi_width > 0 ? options->sdi_width : VM_SESSION_SDI_WIDTH);
        height = options->v4l2_height > 0 ? options->v4l2_height :
            (options->sdi_height > 0 ? options->sdi_height : VM_SESSION_SDI_HEIGHT);
    }
    return video_manager_init(manager, backend, source->kind, source->path,
        source->index, source->has_backend, source->backend, source->label,
        is_rtsp, "udp", true, 1, is_v4l2 ? 0 : 4, true, true,
        options->open_timeout_sec, options->frame_timeout_sec,
        is_v4l2 ? options->frozen_frame_timeout_sec : 0.0,
        width, height, is_v4l2 ? options->v4l2_fourcc : "", false,
        error, capacity);
}

static void vm_open_attempt_free(VmOpenAttempt *attempt)
{
    if (attempt->manager != NULL)
    {
        video_manager_release(attempt->manager);
        free(attempt->manager);
    }
    (void)pthread_cond_destroy(&attempt->done_condition);
    (void)pthread_mutex_destroy(&attempt->mutex);
    free(attempt);
}

static void vm_opener_count(int delta)
{
    (void)pthread_mutex_lock(&vm_opener_mutex);
    vm_pending_openers += delta;
    (void)pthread_cond_broadcast(&vm_opener_condition);
    (void)pthread_mutex_unlock(&vm_opener_mutex);
}

static void *vm_open_attempt_thread(void *context)
{
    VmOpenAttempt *attempt = (VmOpenAttempt *)context;
    char error[VM_ERROR_CAPACITY] = "";
    bool ok = false, abandoned;
    VideoManager *manager = (VideoManager *)calloc(1U, sizeof(*manager));
    if (manager == NULL)
        (void)snprintf(error, sizeof(error), "Out of memory opening video.");
    else
        ok = vm_session_open_manager(manager, &attempt->backend,
            &attempt->source, &attempt->options, error, sizeof(error));
    if (!ok)
    {
        free(manager);
        manager = NULL;
        if (error[0] == '\0')
            (void)snprintf(error, sizeof(error), "Failed to open %s.",
                           attempt->source.label);
    }
    (void)pthread_mutex_lock(&attempt->mutex);
    attempt->done = true;
    attempt->ok = ok;
    attempt->manager = manager;
    (void)snprintf(attempt->error, sizeof(attempt->error), "%s", error);
    abandoned = attempt->abandoned;
    (void)pthread_cond_broadcast(&attempt->done_condition);
    (void)pthread_mutex_unlock(&attempt->mutex);
    if (abandoned)
        vm_open_attempt_free(attempt);
    vm_opener_count(-1);
    return NULL;
}

static void vm_open_attempt_abandon(VmOpenAttempt *attempt)
{
    bool done;
    (void)pthread_mutex_lock(&attempt->mutex);
    attempt->abandoned = true;
    done = attempt->done;
    (void)pthread_mutex_unlock(&attempt->mutex);
    if (done)
        vm_open_attempt_free(attempt);
}

/* 1 = opened, 0 = failed/timed out, -1 = cancelled by a new request/stop. */
static int vm_session_run_open(VideoSession *session,
    const VmSessionSource *source, uint64_t serial, VideoManager **opened,
    char *error, size_t capacity)
{
    VmOpenAttempt *attempt;
    pthread_attr_t attributes;
    pthread_t thread;
    double started = vm_monotonic_seconds();
    double limit = session->options.open_timeout_sec +
                   VM_SESSION_OPEN_GRACE_SEC;
    int created;
    bool ok;

    *opened = NULL;
    attempt = (VmOpenAttempt *)calloc(1U, sizeof(*attempt));
    if (attempt == NULL)
    {
        (void)snprintf(error, capacity, "Out of memory opening video.");
        return 0;
    }
    (void)pthread_mutex_init(&attempt->mutex, NULL);
    (void)pthread_cond_init(&attempt->done_condition, NULL);
    attempt->backend = session->backend;
    attempt->source = *source;
    attempt->options = session->options;
    vm_opener_count(1);
    (void)pthread_attr_init(&attributes);
    (void)pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    created = pthread_create(&thread, &attributes, vm_open_attempt_thread,
                             attempt);
    (void)pthread_attr_destroy(&attributes);
    if (created != 0)
    {
        vm_opener_count(-1);
        vm_open_attempt_free(attempt);
        (void)snprintf(error, capacity, "Failed to start video open thread.");
        return 0;
    }

    (void)pthread_mutex_lock(&attempt->mutex);
    while (!attempt->done)
    {
        bool cancelled;
        (void)pthread_mutex_unlock(&attempt->mutex);
        (void)pthread_mutex_lock(&session->mutex);
        cancelled = session->stop_requested ||
                    session->request_serial != serial;
        (void)pthread_mutex_unlock(&session->mutex);
        if (cancelled)
        {
            vm_open_attempt_abandon(attempt);
            return -1;
        }
        if (vm_monotonic_seconds() - started > limit)
        {
            vm_open_attempt_abandon(attempt);
            (void)snprintf(error, capacity, "Timed out opening %s.",
                           source->label);
            return 0;
        }
        (void)pthread_mutex_lock(&attempt->mutex);
        if (!attempt->done)
            vm_cond_wait_seconds(&attempt->done_condition, &attempt->mutex,
                                 0.05);
    }
    ok = attempt->ok;
    *opened = attempt->manager;
    attempt->manager = NULL;
    (void)snprintf(error, capacity, "%s", attempt->error);
    (void)pthread_mutex_unlock(&attempt->mutex);
    vm_open_attempt_free(attempt);
    return ok && *opened != NULL ? 1 : 0;
}

/* Wait up to max_wait for a frame newer than *last_generation, applying the
 * same stall/frozen rules as FreshFrame.read(). */
static VmPollResult vm_session_poll_frame(VideoManager *manager,
    uint64_t *last_generation, double max_wait, double opened_at,
    VmPixelFormat format, VmSharedFrame **output, char *error,
    size_t capacity)
{
    double deadline = vm_monotonic_seconds() + max_wait;
    double now;
    *output = NULL;
    vm_mutex_lock(&manager->frame_mutex);
    while (!(manager->has_latest_frame &&
             manager->latest_generation > *last_generation))
    {
        double remaining = deadline - vm_monotonic_seconds();
        if (remaining <= 0.0)
            break;
        vm_cond_wait_seconds(&manager->frame_condition,
                             &manager->frame_mutex, remaining);
    }
    now = vm_monotonic_seconds();
    if (!manager->has_latest_frame)
    {
        vm_mutex_unlock(&manager->frame_mutex);
        if (now - opened_at > manager->frame_timeout_sec)
        {
            (void)snprintf(error, capacity,
                "No frame received within %.1fs of opening.",
                manager->frame_timeout_sec);
            return VM_POLL_FAIL;
        }
        return VM_POLL_NONE;
    }
    if (now - manager->latest_frame_time > manager->frame_timeout_sec)
    {
        vm_mutex_unlock(&manager->frame_mutex);
        (void)snprintf(error, capacity,
            "Video source stalled; last frame age %.1fs exceeds timeout.",
            now - manager->latest_frame_time);
        return VM_POLL_FAIL;
    }
    if (manager->frozen_frame_timeout_sec > 0.0 &&
        manager->latest_frame_change_time > 0.0 &&
        now - manager->latest_frame_change_time >
            manager->frozen_frame_timeout_sec)
    {
        vm_mutex_unlock(&manager->frame_mutex);
        (void)snprintf(error, capacity,
            "Video source frozen; frame content unchanged for %.1fs.",
            now - manager->latest_frame_change_time);
        return VM_POLL_FAIL;
    }
    if (manager->latest_generation <= *last_generation)
    {
        vm_mutex_unlock(&manager->frame_mutex);
        return VM_POLL_NONE;
    }
    *output = vm_shared_frame_create(&manager->latest_frame, format);
    if (*output != NULL)
        (*output)->capture_time = manager->latest_frame_time;
    *last_generation = manager->latest_generation;
    vm_mutex_unlock(&manager->frame_mutex);
    if (*output == NULL)
    {
        (void)snprintf(error, capacity, "Failed to copy video frame.");
        return VM_POLL_FAIL;
    }
    return VM_POLL_NEW;
}

static void vm_session_drop_manager(VideoSession *session,
                                    VideoManager **manager)
{
    VmSharedFrame *old;
    (void)pthread_mutex_lock(&session->mutex);
    old = session->latest;
    session->latest = NULL;
    session->status.active_index = -1;
    session->status.last_frame_age_sec = -1.0;
    session->status.measured_fps = 0.0;
    (void)pthread_mutex_unlock(&session->mutex);
    vm_shared_frame_unref(old);
    if (*manager != NULL)
    {
        video_manager_release(*manager);
        free(*manager);
        *manager = NULL;
    }
}

/* main.py handle_source_failure(): SDI reinitialises, RTSP retries the
 * selected stream after backoff, other sources rotate to the next ready one. */
static void vm_session_handle_failure(VideoSession *session, int index,
                                      bool stream_failure, const char *reason)
{
    char message[VM_ERROR_CAPACITY], trimmed[VM_ERROR_CAPACITY];
    double now = vm_monotonic_seconds();
    double backoff = vm_max(0.1, session->options.retry_interval_sec);
    size_t length;
    (void)snprintf(trimmed, sizeof(trimmed), "%s", reason);
    length = strlen(trimmed);
    while (length > 0U && (trimmed[length - 1U] == '.' ||
                           isspace((unsigned char)trimmed[length - 1U])))
        trimmed[--length] = '\0';
    reason = trimmed;
    (void)pthread_mutex_lock(&session->mutex);
    if ((size_t)index >= session->source_count)
    {
        (void)pthread_mutex_unlock(&session->mutex);
        return;
    }
    {
        const VmSessionSource *source = &session->sources[index];
        bool is_rtsp = source->kind == VM_SOURCE_PATH &&
                       vm_is_rtsp(source->path);
        if (stream_failure)
            ++session->status.stream_failures;
        else
            ++session->status.open_failures;
        if (stream_failure && source->is_sdi)
        {
            session->retry_at[index] = now + VM_SESSION_SDI_REINIT_SEC;
            (void)snprintf(message, sizeof(message),
                "%.100s lost stream: %.300s. Reinitializing SDI capture",
                source->label, reason);
        }
        else
        {
            session->retry_at[index] = now + backoff;
            if (is_rtsp || !stream_failure || !session->options.auto_fallback)
                (void)snprintf(message, sizeof(message),
                    "%.100s failed: %.300s. Retrying in %.1fs",
                    source->label, reason, backoff);
            else
            {
                int next = -1;
                for (size_t offset = 1U; offset < session->source_count;
                     ++offset)
                {
                    size_t candidate = ((size_t)index + offset) %
                                       session->source_count;
                    if (session->retry_at[candidate] <= now)
                    {
                        next = (int)candidate;
                        break;
                    }
                }
                if (next >= 0)
                {
                    session->requested_index = next;
                    ++session->request_serial;
                    (void)snprintf(message, sizeof(message),
                        "%.100s failed: %.250s. Trying %.100s",
                        source->label, reason, session->sources[next].label);
                }
                else
                    (void)snprintf(message, sizeof(message),
                        "%.100s failed: %.300s. All sources failed, continuing rotation",
                        source->label, reason);
            }
        }
    }
    (void)snprintf(session->status.message, sizeof(session->status.message),
                   "%s", message);
    (void)pthread_mutex_unlock(&session->mutex);
    (void)fprintf(stderr, "[WARN] %s\n", message);
}

static void vm_session_publish(VideoSession *session, VmSharedFrame *frame,
                               int index)
{
    VmSharedFrame *old;
    double now = vm_monotonic_seconds();
    (void)pthread_mutex_lock(&session->mutex);
    frame->source_index = index;
    frame->generation = ++session->status.generation;
    old = session->latest;
    session->latest = frame;
    ++session->status.frames;
    session->status.active_index = index;
    session->status.width = frame->width;
    session->status.height = frame->height;
    if (session->status.state != VM_SESSION_STREAMING &&
        (size_t)index < session->source_count)
    {
        char message[VM_ERROR_CAPACITY];
        (void)snprintf(message, sizeof(message), "Streaming %.200s",
                       session->sources[index].label);
        vm_session_set_state_locked(session, VM_SESSION_STREAMING,
                                    session->sources[index].label, message);
        session->fps_window_start = now;
        session->fps_window_frames = 0U;
    }
    ++session->fps_window_frames;
    if (now - session->fps_window_start >= 1.0)
    {
        session->status.measured_fps = (double)session->fps_window_frames /
                                       (now - session->fps_window_start);
        session->fps_window_start = now;
        session->fps_window_frames = 0U;
    }
    (void)pthread_mutex_unlock(&session->mutex);
    vm_shared_frame_unref(old);
}

static void *vm_session_thread(void *context)
{
    VideoSession *session = (VideoSession *)context;
    VideoManager *manager = NULL;
    uint64_t open_serial = 0U, last_generation = 0U;
    int open_index = -1;
    double opened_at = 0.0;

    for (;;)
    {
        int index;
        uint64_t serial;
        size_t count;
        (void)pthread_mutex_lock(&session->mutex);
        if (session->stop_requested)
        {
            (void)pthread_mutex_unlock(&session->mutex);
            break;
        }
        index = session->requested_index;
        serial = session->request_serial;
        count = session->source_count;
        (void)pthread_mutex_unlock(&session->mutex);

        if (manager != NULL && (index != open_index || serial != open_serial))
        {
            vm_session_drop_manager(session, &manager);
            open_index = -1;
        }
        if (index < 0 || (size_t)index >= count)
        {
            (void)pthread_mutex_lock(&session->mutex);
            vm_session_set_state_locked(session, VM_SESSION_IDLE, "",
                                        "No video source selected");
            if (!session->stop_requested &&
                session->request_serial == serial)
                vm_cond_wait_seconds(&session->wake, &session->mutex,
                                     VM_SESSION_POLL_SEC);
            (void)pthread_mutex_unlock(&session->mutex);
            continue;
        }
        if (manager == NULL)
        {
            VmSessionSource source;
            char error[VM_ERROR_CAPACITY] = "";
            double now = vm_monotonic_seconds();
            int result;
            (void)pthread_mutex_lock(&session->mutex);
            source = session->sources[index];
            if (session->retry_at[index] > now)
            {
                vm_session_set_state_locked(session, VM_SESSION_RETRY_WAIT,
                                            source.label, NULL);
                if (!session->stop_requested &&
                    session->request_serial == serial)
                    vm_cond_wait_seconds(&session->wake, &session->mutex,
                        fmin(VM_SESSION_POLL_SEC,
                             session->retry_at[index] - now));
                (void)pthread_mutex_unlock(&session->mutex);
                continue;
            }
            {
                char message[VM_ERROR_CAPACITY];
                (void)snprintf(message, sizeof(message), "Opening %.200s",
                               source.label);
                vm_session_set_state_locked(session, VM_SESSION_OPENING,
                                            source.label, message);
            }
            ++session->status.open_attempts;
            session->status.width = 0;
            session->status.height = 0;
            (void)pthread_mutex_unlock(&session->mutex);

            result = vm_session_run_open(session, &source, serial, &manager,
                                         error, sizeof(error));
            if (result < 0)
                continue;
            if (result == 0)
            {
                vm_session_handle_failure(session, index, false, error);
                continue;
            }
            open_index = index;
            open_serial = serial;
            last_generation = 0U;
            opened_at = vm_monotonic_seconds();
            continue;
        }
        {
            VmSharedFrame *frame = NULL;
            char error[VM_ERROR_CAPACITY] = "";
            VmPollResult result = vm_session_poll_frame(manager,
                &last_generation, VM_SESSION_POLL_SEC, opened_at,
                session->options.output_format, &frame, error, sizeof(error));
            if (result == VM_POLL_FAIL)
            {
                vm_session_drop_manager(session, &manager);
                open_index = -1;
                vm_session_handle_failure(session, index, true, error);
            }
            else if (result == VM_POLL_NEW)
                vm_session_publish(session, frame, index);
        }
    }
    if (manager != NULL)
        vm_session_drop_manager(session, &manager);
    (void)pthread_mutex_lock(&session->mutex);
    vm_session_set_state_locked(session, VM_SESSION_STOPPED, NULL,
                                "Video stopped");
    (void)pthread_mutex_unlock(&session->mutex);
    return NULL;
}

bool video_session_init(VideoSession *session,
                        const VmCaptureBackend *backend,
                        const VmSessionOptions *options,
                        char *error, size_t error_capacity)
{
    if (session == NULL || backend == NULL || backend->open == NULL ||
        backend->is_opened == NULL)
    {
        if (error != NULL && error_capacity > 0U)
            (void)snprintf(error, error_capacity,
                           "Video session requires a capture backend.");
        return false;
    }
    memset(session, 0, sizeof(*session));
    session->backend = *backend;
    if (options != NULL)
        session->options = *options;
    else
        video_session_options_init(&session->options);
    session->options.open_timeout_sec =
        vm_max(0.1, session->options.open_timeout_sec);
    session->options.frame_timeout_sec =
        vm_max(0.1, session->options.frame_timeout_sec);
    session->options.frozen_frame_timeout_sec =
        vm_max(0.0, session->options.frozen_frame_timeout_sec);
    session->options.retry_interval_sec =
        vm_max(0.1, session->options.retry_interval_sec);
    if (pthread_mutex_init(&session->mutex, NULL) != 0)
    {
        if (error != NULL && error_capacity > 0U)
            (void)snprintf(error, error_capacity,
                           "Failed to initialize video session mutex.");
        return false;
    }
    if (pthread_cond_init(&session->wake, NULL) != 0)
    {
        (void)pthread_mutex_destroy(&session->mutex);
        if (error != NULL && error_capacity > 0U)
            (void)snprintf(error, error_capacity,
                           "Failed to initialize video session condition.");
        return false;
    }
    session->requested_index = -1;
    session->status.requested_index = -1;
    session->status.active_index = -1;
    session->status.last_frame_age_sec = -1.0;
    session->status.state = VM_SESSION_IDLE;
    session->status.open_timeout_sec = session->options.open_timeout_sec;
    session->state_since = vm_monotonic_seconds();
    session->initialized = true;
    return true;
}

bool video_session_set_sources(VideoSession *session,
                               const VmSessionSource *sources, size_t count)
{
    if (session == NULL || !session->initialized ||
        (count > 0U && sources == NULL) || count > VM_SESSION_MAX_SOURCES)
        return false;
    (void)pthread_mutex_lock(&session->mutex);
    {
        bool current_changed = session->requested_index >= 0 &&
            ((size_t)session->requested_index >= count ||
             memcmp(&session->sources[session->requested_index],
                    &sources[session->requested_index],
                    sizeof(sources[0])) != 0);
        if (count > 0U)
            memcpy(session->sources, sources, count * sizeof(sources[0]));
        for (size_t i = count; i < session->source_count; ++i)
            session->retry_at[i] = 0.0;
        session->source_count = count;
        if (session->requested_index >= (int)count)
            session->requested_index = -1;
        if (current_changed)
            ++session->request_serial;
    }
    (void)pthread_cond_broadcast(&session->wake);
    (void)pthread_mutex_unlock(&session->mutex);
    return true;
}

bool video_session_start(VideoSession *session, int initial_index,
                         char *error, size_t error_capacity)
{
    if (session == NULL || !session->initialized)
        return false;
    (void)pthread_mutex_lock(&session->mutex);
    if (session->started)
    {
        (void)pthread_mutex_unlock(&session->mutex);
        return true;
    }
    session->stop_requested = false;
    session->requested_index =
        initial_index >= 0 && (size_t)initial_index < session->source_count
            ? initial_index : -1;
    ++session->request_serial;
    if (pthread_create(&session->thread, NULL, vm_session_thread,
                       session) != 0)
    {
        (void)pthread_mutex_unlock(&session->mutex);
        if (error != NULL && error_capacity > 0U)
            (void)snprintf(error, error_capacity,
                           "Failed to start video session thread.");
        return false;
    }
    session->started = true;
    (void)pthread_mutex_unlock(&session->mutex);
    return true;
}

bool video_session_select(VideoSession *session, int index)
{
    if (session == NULL || !session->initialized)
        return false;
    (void)pthread_mutex_lock(&session->mutex);
    if (index >= (int)session->source_count)
    {
        (void)pthread_mutex_unlock(&session->mutex);
        return false;
    }
    if (index < 0)
        index = -1;
    /* main.py select_video_source(): reselecting the live/opening source is
     * a no-op; an explicit selection clears that source's retry backoff. */
    if (index == session->requested_index &&
        (session->status.state == VM_SESSION_STREAMING ||
         session->status.state == VM_SESSION_OPENING))
    {
        (void)pthread_mutex_unlock(&session->mutex);
        return true;
    }
    if (index >= 0)
        session->retry_at[index] = 0.0;
    session->requested_index = index;
    ++session->request_serial;
    (void)pthread_cond_broadcast(&session->wake);
    (void)pthread_mutex_unlock(&session->mutex);
    return true;
}

VmSharedFrame *video_session_acquire_frame(VideoSession *session)
{
    VmSharedFrame *frame;
    if (session == NULL || !session->initialized)
        return NULL;
    (void)pthread_mutex_lock(&session->mutex);
    frame = vm_shared_frame_ref(session->latest);
    (void)pthread_mutex_unlock(&session->mutex);
    return frame;
}

void video_session_get_status(VideoSession *session, VmSessionStatus *status)
{
    double now;
    if (status == NULL)
        return;
    memset(status, 0, sizeof(*status));
    status->active_index = -1;
    status->requested_index = -1;
    status->last_frame_age_sec = -1.0;
    if (session == NULL || !session->initialized)
    {
        status->state = VM_SESSION_STOPPED;
        return;
    }
    now = vm_monotonic_seconds();
    (void)pthread_mutex_lock(&session->mutex);
    *status = session->status;
    status->requested_index = session->requested_index;
    status->source_count = session->source_count;
    status->state_elapsed_sec = now - session->state_since;
    status->retry_in_sec = 0.0;
    if (session->requested_index >= 0 &&
        (size_t)session->requested_index < session->source_count &&
        session->retry_at[session->requested_index] > now)
        status->retry_in_sec = session->retry_at[session->requested_index] -
                               now;
    if (session->latest != NULL)
        status->last_frame_age_sec = now - session->latest->capture_time;
    if (status->last_frame_age_sec > 2.0 || status->last_frame_age_sec < 0.0)
        status->measured_fps = 0.0;
    (void)pthread_mutex_unlock(&session->mutex);
}

void video_session_stop(VideoSession *session)
{
    pthread_t thread;
    bool started;
    double deadline;
    if (session == NULL || !session->initialized)
        return;
    (void)pthread_mutex_lock(&session->mutex);
    started = session->started;
    thread = session->thread;
    session->stop_requested = true;
    session->started = false;
    (void)pthread_cond_broadcast(&session->wake);
    (void)pthread_mutex_unlock(&session->mutex);
    if (!started)
        return;             /* already stopped: nothing new to wait for */
    (void)pthread_join(thread, NULL);
    /* Brief wait for abandoned open helpers.  They own all their resources
     * and never touch the session, so shutdown need not wait for an open
     * blocked inside FFmpeg (an unreachable RTSP camera can hold it for the
     * whole open timeout); process exit ends them. */
    deadline = vm_monotonic_seconds() + VM_SESSION_STOP_WAIT_SEC;
    (void)pthread_mutex_lock(&vm_opener_mutex);
    while (vm_pending_openers > 0 && vm_monotonic_seconds() < deadline)
        vm_cond_wait_seconds(&vm_opener_condition, &vm_opener_mutex, 0.1);
    if (vm_pending_openers > 0)
        (void)fprintf(stderr,
            "[INFO] %d video open attempt(s) still connecting; not waiting for them.\n",
            vm_pending_openers);
    (void)pthread_mutex_unlock(&vm_opener_mutex);
}

void video_session_destroy(VideoSession *session)
{
    if (session == NULL || !session->initialized)
        return;
    video_session_stop(session);
    vm_shared_frame_unref(session->latest);
    session->latest = NULL;
    (void)pthread_cond_destroy(&session->wake);
    (void)pthread_mutex_destroy(&session->mutex);
    memset(session, 0, sizeof(*session));
}
