#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "video_sources.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>

#include <dirent.h>
#include <pthread.h>
#include <strings.h>
#include <unistd.h>

#define VIDEO_SOURCES_MAX_DEVICES 20
#define VIDEO_SOURCES_PROBE_TIMEOUT_SEC 0.75
#define VIDEO_SOURCES_MAX_SOURCES 64U
#define VIDEO_SOURCES_LABEL_CAPACITY 512U
#define VIDEO_SOURCES_TARGET_CAPACITY 1024U
#define VIDEO_SOURCES_ORIGIN_CAPACITY 16U
#define VIDEO_SOURCES_ERROR_CAPACITY 512U
#define VIDEO_SOURCES_MAX_NAMED_CAMERAS 64U
#define VIDEO_SOURCES_MAX_PATHS 64U
#define VIDEO_SOURCES_BACKEND_DEFAULT (-1)
#define VIDEO_SOURCES_BACKEND_V4L2 200

static bool copy_text(char *output, size_t capacity, const char *input)
{
    size_t length;
    if (output == NULL || capacity == 0U || input == NULL)
        return false;
    length = strlen(input);
    if (length >= capacity)
        return false;
    memcpy(output, input, length + 1U);
    return true;
}

static bool copy_trimmed(char *output, size_t capacity, const char *input)
{
    const unsigned char *start;
    const unsigned char *end;
    size_t length;
    if (output == NULL || capacity == 0U)
        return false;
    output[0] = '\0';
    if (input == NULL)
        return true;
    start = (const unsigned char *)input;
    while (*start != '\0' && isspace(*start))
        ++start;
    end = start + strlen((const char *)start);
    while (end > start && isspace(end[-1]))
        --end;
    length = (size_t)(end - start);
    if (length >= capacity)
        return false;
    memcpy(output, start, length);
    output[length] = '\0';
    return true;
}

static void set_error(char *error, size_t capacity, const char *message)
{
    if (error != NULL && capacity > 0U)
        (void)snprintf(error, capacity, "%s", message != NULL ? message : "");
}

static bool ascii_equal_casefold(const char *left, const char *right)
{
    if (left == NULL || right == NULL)
        return false;
    while (*left != '\0' && *right != '\0')
    {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right))
            return false;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static bool all_ascii_digits(const char *text)
{
    if (text == NULL || *text == '\0')
        return false;
    for (const unsigned char *character = (const unsigned char *)text;
         *character != '\0'; ++character)
        if (!isdigit(*character))
            return false;
    return true;
}

static bool casefold_contains(const char *haystack, const char *needle)
{
    size_t needle_length;
    if (haystack == NULL || needle == NULL)
        return false;
    needle_length = strlen(needle);
    if (needle_length == 0U)
        return false;
    for (const char *start = haystack; *start != '\0'; ++start)
        if (strncasecmp(start, needle, needle_length) == 0)
            return true;
    return false;
}

static bool parse_nonnegative_int(const char *text, int *value)
{
    char *end;
    long parsed;
    if (!all_ascii_digits(text) || value == NULL)
        return false;
    errno = 0;
    parsed = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed > INT32_MAX)
        return false;
    *value = (int)parsed;
    return true;
}

bool video_sources_normalize_config_target(const char *source_path,
                                           VideoSourceTarget *target)
{
    char trimmed[VIDEO_SOURCES_TARGET_CAPACITY];
    int index;
    if (target == NULL ||
        !copy_trimmed(trimmed, sizeof(trimmed), source_path))
        return false;
    memset(target, 0, sizeof(*target));
    if (parse_nonnegative_int(trimmed, &index))
    {
        target->kind = VIDEO_SOURCE_TARGET_INDEX;
        target->index = index;
        target->backend = VIDEO_SOURCES_BACKEND_DEFAULT;
        return true;
    }
    target->kind = VIDEO_SOURCE_TARGET_PATH;
    target->backend = VIDEO_SOURCES_BACKEND_DEFAULT;
    return copy_text(target->path, sizeof(target->path), trimmed);
}

static bool source_target_display_value(const VideoSourceTarget *target,
                                       char *output, size_t capacity)
{
    int length;
    if (target == NULL || output == NULL || capacity == 0U)
        return false;
    if (target->kind == VIDEO_SOURCE_TARGET_PATH)
        return copy_text(output, capacity, target->path);
    if (target->kind != VIDEO_SOURCE_TARGET_INDEX &&
        target->kind != VIDEO_SOURCE_TARGET_INDEX_BACKEND)
        return false;
    length = snprintf(output, capacity, "%d", target->index);
    return length >= 0 && (size_t)length < capacity;
}

static bool make_source(VideoSource *source, const char *label,
    const VideoSourceTarget *target, const char *origin)
{
    if (source == NULL || target == NULL)
        return false;
    memset(source, 0, sizeof(*source));
    return copy_text(source->label, sizeof(source->label), label) &&
        copy_text(source->origin, sizeof(source->origin), origin) &&
        (source->target = *target, true);
}

bool video_sources_load_configured(const VideoSourcesSettings *settings,
    VideoSource *sources, size_t capacity, size_t *count,
    char *error, size_t error_capacity)
{
    size_t source_count;
    if (count != NULL)
        *count = 0U;
    if (settings == NULL || count == NULL ||
        (capacity > 0U && sources == NULL))
    {
        set_error(error, error_capacity, "Invalid configured source arguments.");
        return false;
    }
    if (settings->source_label_count > VIDEO_SOURCES_MAX_SOURCES ||
        settings->source_path_count > VIDEO_SOURCES_MAX_SOURCES)
    {
        set_error(error, error_capacity,
                  "Configured source count exceeds native C capacity.");
        return false;
    }
    source_count = settings->source_label_count < settings->source_path_count
        ? settings->source_label_count : settings->source_path_count;
    if (source_count > capacity)
    {
        set_error(error, error_capacity,
                  "Configured source output capacity is too small.");
        return false;
    }
    for (size_t i = 0U; i < source_count; ++i)
    {
        VideoSourceTarget target;
        if (!video_sources_normalize_config_target(
                settings->source_paths[i], &target) ||
            !make_source(&sources[i], settings->source_labels[i],
                         &target, "configured"))
        {
            set_error(error, error_capacity,
                      "Configured video source exceeds C capacity.");
            return false;
        }
    }
    *count = source_count;
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    return true;
}

bool video_sources_default_prefers_internal(
    const VideoSourcesSettings *settings)
{
    char value[VIDEO_SOURCES_LABEL_CAPACITY];
    return settings != NULL &&
        copy_trimmed(value, sizeof(value), settings->default_source) &&
        ascii_equal_casefold(value, "internal");
}

static bool is_device_path_index(const char *path, int *index)
{
    static const char prefix[] = "/dev/video";
    if (path == NULL || index == NULL ||
        strncmp(path, prefix, sizeof(prefix) - 1U) != 0)
        return false;
    return parse_nonnegative_int(path + sizeof(prefix) - 1U, index);
}

static bool target_has_device_index(const VideoSourceTarget *target,
                                   int *device_index)
{
    if (target == NULL || device_index == NULL)
        return false;
    if (target->kind == VIDEO_SOURCE_TARGET_INDEX ||
        target->kind == VIDEO_SOURCE_TARGET_INDEX_BACKEND)
    {
        *device_index = target->index;
        return true;
    }
    return is_device_path_index(target->path, device_index);
}

bool video_sources_configured_source_key(const VideoSourceTarget *target,
    char *key, size_t key_capacity)
{
    char value[VIDEO_SOURCES_TARGET_CAPACITY];
    if (target == NULL || key == NULL || key_capacity == 0U)
        return false;
    if (!source_target_display_value(target, value, sizeof(value)))
        return false;
    return snprintf(key, key_capacity, "target:%s", value) >= 0 &&
        strlen(value) + sizeof("target:") <= key_capacity;
}

size_t video_sources_configured_source_keys(const VideoSourceTarget *target,
    char keys[3][VIDEO_SOURCES_TARGET_CAPACITY])
{
    char value[VIDEO_SOURCES_TARGET_CAPACITY];
    int index;
    size_t count = 0U;
    if (target == NULL || keys == NULL ||
        !source_target_display_value(target, value, sizeof(value)))
        return 0U;
    if (snprintf(keys[count], VIDEO_SOURCES_TARGET_CAPACITY,
        "target:%s", value) < 0 ||
        strlen(value) + sizeof("target:") > VIDEO_SOURCES_TARGET_CAPACITY)
        return 0U;
    ++count;
    if (target->kind == VIDEO_SOURCE_TARGET_INDEX ||
        target->kind == VIDEO_SOURCE_TARGET_INDEX_BACKEND)
        index = target->index;
    else if (!is_device_path_index(target->path, &index))
        return count;
    if (snprintf(keys[count], VIDEO_SOURCES_TARGET_CAPACITY,
        "device:%d", index) < 0)
        return count;
    ++count;
    if (target->kind == VIDEO_SOURCE_TARGET_INDEX ||
        target->kind == VIDEO_SOURCE_TARGET_INDEX_BACKEND)
    {
        if (snprintf(keys[count], VIDEO_SOURCES_TARGET_CAPACITY,
            "target:/dev/video%d", index) >= 0)
            ++count;
    }
    return count;
}

static bool append_target_path(char paths[][VIDEO_SOURCES_TARGET_CAPACITY],
    size_t capacity, size_t *count, const char *path)
{
    if (*count >= capacity ||
        !copy_text(paths[*count], VIDEO_SOURCES_TARGET_CAPACITY, path))
        return false;
    ++*count;
    return true;
}

static int compare_path_strings(const void *left, const void *right)
{
    /* Elements are char[VIDEO_SOURCES_TARGET_CAPACITY] rows, not pointers. */
    return strcmp((const char *)left, (const char *)right);
}

static bool enumerate_index_targets(int max_devices, int preferred_index,
    char paths[][VIDEO_SOURCES_TARGET_CAPACITY], size_t capacity,
    size_t *count, char *error, size_t error_capacity)
{
    *count = 0U;
    (void)preferred_index;
    {
        DIR *directory = opendir("/dev");
        char discovered[VIDEO_SOURCES_MAX_PATHS]
                       [VIDEO_SOURCES_TARGET_CAPACITY];
        size_t discovered_count = 0U;
        struct dirent *entry;
        if (directory == NULL)
        {
            if (errno == ENOENT)
                return true;
            set_error(error, error_capacity,
                      "Failed to enumerate /dev video devices.");
            return false;
        }
        while ((entry = readdir(directory)) != NULL)
        {
            char path[VIDEO_SOURCES_TARGET_CAPACITY];
            if (strncmp(entry->d_name, "video", 5U) != 0)
                continue;
            if (snprintf(path, sizeof(path), "/dev/%s", entry->d_name) < 0 ||
                !append_target_path(discovered, VIDEO_SOURCES_MAX_PATHS,
                                    &discovered_count, path))
            {
                (void)closedir(directory);
                set_error(error, error_capacity,
                          "Too many local camera device paths.");
                return false;
            }
        }
        (void)closedir(directory);
        qsort(discovered, discovered_count, sizeof(discovered[0]),
              compare_path_strings);
        if (max_devices < 0)
            max_devices = 0;
        for (size_t i = 0; i < discovered_count &&
             *count < (size_t)max_devices && *count < capacity; ++i)
            if (!append_target_path(paths, capacity, count, discovered[i]))
            {
                set_error(error, error_capacity,
                          "Camera target output capacity is too small.");
                return false;
            }
        return true;
    }
}

static size_t get_backend_candidates(int backend_ids[2],
    const char *backend_names[2])
{
    backend_ids[0] = VIDEO_SOURCES_BACKEND_V4L2;
    backend_names[0] = "V4L2";
    backend_ids[1] = VIDEO_SOURCES_BACKEND_DEFAULT;
    backend_names[1] = "Default";
    return 2U;
}

static bool target_from_path(const char *path, VideoSourceTarget *target)
{
    int index;
    memset(target, 0, sizeof(*target));
    target->backend = VIDEO_SOURCES_BACKEND_DEFAULT;
    if (parse_nonnegative_int(path, &index))
    {
        target->kind = VIDEO_SOURCE_TARGET_INDEX;
        target->index = index;
        return true;
    }
    target->kind = VIDEO_SOURCE_TARGET_PATH;
    return copy_text(target->path, sizeof(target->path), path);
}

static bool probe_target(const VideoSourcesBackend *backend,
    const VideoSourceTarget *probe_target, bool has_backend,
    int backend_id, const char *backend_name, double timeout_sec,
    VideoSource *source, char *error, size_t error_capacity)
{
    VideoSourceProbeStatus status;
    int width = 0, height = 0;
    char display_target[VIDEO_SOURCES_TARGET_CAPACITY];
    char label[VIDEO_SOURCES_LABEL_CAPACITY];
    VideoSourceTarget full_target;
    if (backend == NULL || backend->probe_camera == NULL)
    {
        set_error(error, error_capacity,
                  "Camera probing callback is not configured.");
        return false;
    }
    status = backend->probe_camera(backend->context, probe_target->kind,
        probe_target->path, probe_target->index, backend_id, backend_name,
        timeout_sec, &width, &height, error, error_capacity);
    if (status != VIDEO_SOURCE_PROBE_FOUND)
    {
        if (status == VIDEO_SOURCE_PROBE_TIMEOUT)
        {
            char warning[VIDEO_SOURCES_ERROR_CAPACITY];
            (void)source_target_display_value(probe_target, display_target,
                                               sizeof(display_target));
            (void)snprintf(warning, sizeof(warning),
                "[WARN] Timed out probing camera source %.350s via %.96s; skipping.",
                display_target, backend_name);
            if (backend->log_warning != NULL)
                backend->log_warning(backend->context, warning);
            else
                (void)puts(warning);
        }
        return false;
    }
    (void)source_target_display_value(probe_target, display_target,
                                       sizeof(display_target));
    {
        int label_length = snprintf(label, sizeof(label),
            "Camera %s (%s %dx%d)", display_target, backend_name,
            width, height);
        if (label_length < 0 || (size_t)label_length >= sizeof(label))
        {
            set_error(error, error_capacity, "Camera label exceeds C capacity.");
            return false;
        }
    }
    full_target = *probe_target;
    if (has_backend)
    {
        /* Python keeps (target, backend): a device path stays a path. */
        if (full_target.kind == VIDEO_SOURCE_TARGET_INDEX)
            full_target.kind = VIDEO_SOURCE_TARGET_INDEX_BACKEND;
        full_target.backend = backend_id;
    }
    if (!make_source(source, label, &full_target, "local"))
    {
        set_error(error, error_capacity, "Camera source exceeds C capacity.");
        return false;
    }
    return true;
}

bool video_sources_scan_local(const VideoSourcesBackend *backend,
    int max_devices, int preferred_index, const char *preferred_name,
    double timeout_sec, VideoSource *sources, size_t capacity, size_t *count,
    char *error, size_t error_capacity)
{
    char target_paths[VIDEO_SOURCES_MAX_PATHS]
                     [VIDEO_SOURCES_TARGET_CAPACITY];
    size_t target_count = 0U, found_count = 0U;
    if (count != NULL)
        *count = 0U;
    if (count == NULL || (capacity > 0U && sources == NULL) ||
        (backend == NULL && capacity > 0U))
    {
        set_error(error, error_capacity, "Invalid local scan arguments.");
        return false;
    }
    if (!(timeout_sec >= 0.1))
        timeout_sec = 0.1;
    if (
        !enumerate_index_targets(max_devices, preferred_index, target_paths,
            VIDEO_SOURCES_MAX_PATHS, &target_count, error, error_capacity))
        return false;
    if (backend == NULL || backend->probe_camera == NULL)
    {
        if (error != NULL && error_capacity > 0U)
            set_error(error, error_capacity,
                      "Camera probing callback is not configured.");
        return false;
    }
    if (timeout_sec != timeout_sec || timeout_sec > 86400.0)
    {
        set_error(error, error_capacity, "Invalid camera probe timeout.");
        return false;
    }
    /* Named devices first (Python: _enumerate_named_local_camera_targets);
     * when any match, only those are probed, via their enumerated backend. */
    if (preferred_name != NULL && preferred_name[0] != '\0' &&
        backend->enumerate_cameras != NULL)
    {
        VideoCameraInfo cameras[VIDEO_SOURCES_MAX_NAMED_CAMERAS];
        size_t camera_count = 0U;
        char enumerate_error[VIDEO_SOURCES_ERROR_CAPACITY] = "";
        if (backend->enumerate_cameras(backend->context, cameras,
                VIDEO_SOURCES_MAX_NAMED_CAMERAS, &camera_count,
                enumerate_error, sizeof(enumerate_error)))
        {
            for (size_t i = 0U; i < camera_count; ++i)
            {
                VideoSourceTarget probe;
                VideoSource found;
                char probe_error[VIDEO_SOURCES_ERROR_CAPACITY] = "";
                char path[VIDEO_SOURCES_TARGET_CAPACITY];
                if (!casefold_contains(cameras[i].name, preferred_name))
                    continue;
                (void)snprintf(path, sizeof(path), "/dev/video%d",
                               cameras[i].index);
                if (!target_from_path(path, &probe))
                    continue;
                if (!probe_target(backend, &probe, cameras[i].has_backend,
                        cameras[i].has_backend ? cameras[i].backend :
                            VIDEO_SOURCES_BACKEND_DEFAULT,
                        "Enumerated", timeout_sec, &found, probe_error,
                        sizeof(probe_error)))
                    continue;
                if (found_count >= capacity)
                    break;
                sources[found_count++] = found;
            }
            if (found_count > 0U)
            {
                *count = found_count;
                if (error != NULL && error_capacity > 0U)
                    error[0] = '\0';
                return true;
            }
        }
    }
    {
        size_t candidates = target_count;
        for (size_t i = 0U; i < candidates; ++i)
        {
            VideoSourceTarget probe;
            int backend_ids[2];
            const char *backend_names[2];
            size_t backend_count;
            if (!target_from_path(target_paths[i], &probe))
            {
                set_error(error, error_capacity,
                          "Invalid enumerated camera target.");
                return false;
            }
            backend_count = get_backend_candidates(backend_ids, backend_names);
            for (size_t j = 0U; j < backend_count; ++j)
            {
                VideoSource found;
                char probe_error[VIDEO_SOURCES_ERROR_CAPACITY] = "";
                bool use_backend = backend_ids[j] != VIDEO_SOURCES_BACKEND_DEFAULT;
                int selected_backend = use_backend ? backend_ids[j] :
                    VIDEO_SOURCES_BACKEND_DEFAULT;
                if (!probe_target(backend, &probe, use_backend,
                    selected_backend, backend_names[j], timeout_sec,
                    &found, probe_error, sizeof(probe_error)))
                    continue;
                {
                    char candidate_key[VIDEO_SOURCES_TARGET_CAPACITY];
                    bool duplicate = false;
                    (void)source_target_display_value(&found.target,
                        candidate_key, sizeof(candidate_key));
                    for (size_t k = 0U; k < found_count; ++k)
                    {
                        char existing_key[VIDEO_SOURCES_TARGET_CAPACITY];
                        (void)source_target_display_value(&sources[k].target,
                            existing_key, sizeof(existing_key));
                        if (strcmp(candidate_key, existing_key) == 0)
                            duplicate = true;
                    }
                    if (!duplicate)
                    {
                        if (found_count >= capacity)
                        {
                            set_error(error, error_capacity,
                                "Local source output capacity is too small.");
                            return false;
                        }
                        sources[found_count++] = found;
                    }
                }
                break;
            }
        }
    }
    *count = found_count;
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    return true;
}

static bool configured_device_exists(const VideoSource *configured,
    size_t configured_count, int index)
{
    for (size_t i = 0U; i < configured_count; ++i)
    {
        int configured_index;
        if (target_has_device_index(&configured[i].target, &configured_index) &&
            configured_index == index)
            return true;
    }
    return false;
}

bool video_sources_merge_local(const VideoSource *configured_sources,
    size_t configured_count, const VideoSource *local_sources,
    size_t local_count, VideoSource *merged_sources, size_t capacity,
    size_t *merged_count, char *error, size_t error_capacity)
{
    size_t output_count = 0U;
    if (merged_count != NULL)
        *merged_count = 0U;
    if (merged_count == NULL ||
        (configured_count > 0U && configured_sources == NULL) ||
        (local_count > 0U && local_sources == NULL) ||
        (capacity > 0U && merged_sources == NULL))
    {
        set_error(error, error_capacity, "Invalid source merge arguments.");
        return false;
    }
    if (configured_count > capacity)
    {
        set_error(error, error_capacity,
                  "Merged source output capacity is too small.");
        return false;
    }
    for (size_t i = 0U; i < configured_count; ++i)
        merged_sources[output_count++] = configured_sources[i];
    for (size_t i = 0U; i < local_count; ++i)
    {
        int index;
        if (target_has_device_index(&local_sources[i].target, &index) &&
            configured_device_exists(configured_sources, configured_count,
                                     index))
            continue;
        if (output_count >= capacity)
        {
            set_error(error, error_capacity,
                      "Merged source output capacity is too small.");
            return false;
        }
        merged_sources[output_count++] = local_sources[i];
    }
    *merged_count = output_count;
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    return true;
}

int video_sources_resolve_default_index(const VideoSource *all_sources,
    size_t all_count, const VideoSource *configured_sources,
    size_t configured_count, const VideoSourcesSettings *settings,
    void (*warning_callback)(void *context, const char *message),
    void *warning_context)
{
    char default_source[VIDEO_SOURCES_LABEL_CAPACITY];
    if (settings == NULL ||
        (all_count > 0U && all_sources == NULL) ||
        (configured_count > 0U && configured_sources == NULL))
        return -1;
    if (!copy_trimmed(default_source, sizeof(default_source),
                      settings->default_source))
        default_source[0] = '\0';
    if (default_source[0] != '\0')
    {
        if (ascii_equal_casefold(default_source, "internal"))
        {
            for (size_t i = 0U; i < all_count; ++i)
                if (strcmp(all_sources[i].origin, "local") == 0)
                    return (int)i;
            return -1;
        }
        for (size_t i = 0U; i < configured_count; ++i)
            if (ascii_equal_casefold(configured_sources[i].label,
                                     default_source))
                return (int)i;
        {
            char warning[VIDEO_SOURCES_ERROR_CAPACITY];
            (void)snprintf(warning, sizeof(warning),
                "[WARN] Unknown video.default_source '%.400s'. Falling back to default_source_index.",
                default_source);
            if (warning_callback != NULL)
                warning_callback(warning_context, warning);
            else
                (void)puts(warning);
        }
    }
    {
        int index = settings->default_source_index;
        if (index < 0 || (size_t)index >= configured_count)
            index = 0;
        return index;
    }
}

static void scanner_lock(LocalVideoSourceScanner *scanner)
{
    (void)pthread_mutex_lock(&scanner->mutex);
}

static void scanner_unlock(LocalVideoSourceScanner *scanner)
{
    (void)pthread_mutex_unlock(&scanner->mutex);
}

static void scanner_signal(LocalVideoSourceScanner *scanner)
{
    (void)pthread_cond_broadcast(&scanner->condition);
}

static void *scanner_worker(void *parameter)
{
    LocalVideoSourceScanner *scanner = (LocalVideoSourceScanner *)parameter;
    char error[VIDEO_SOURCES_ERROR_CAPACITY] = "";
    size_t result_count = 0U;
    bool success = video_sources_scan_local(&scanner->backend,
        scanner->max_devices, scanner->preferred_index,
        scanner->preferred_name, VIDEO_SOURCES_PROBE_TIMEOUT_SEC,
        scanner->results, VIDEO_SOURCES_MAX_SOURCES, &result_count,
        error, sizeof(error));
    scanner_lock(scanner);
    scanner->worker_succeeded = true;
    scanner->result_count = success ? result_count : 0U;
    scanner->error[0] = '\0';
    scanner->done = true;
    scanner_signal(scanner);
    scanner_unlock(scanner);
    return NULL;
}

bool video_sources_scanner_init(LocalVideoSourceScanner *scanner,
    const VideoSourcesBackend *backend, int max_devices,
    int preferred_index, const char *preferred_name,
    char *error, size_t error_capacity)
{
    if (scanner == NULL || backend == NULL)
    {
        set_error(error, error_capacity, "Invalid scanner initialization.");
        return false;
    }
    memset(scanner, 0, sizeof(*scanner));
    scanner->backend = *backend;
    scanner->max_devices = max_devices;
    scanner->preferred_index = preferred_index;
    if (!copy_trimmed(scanner->preferred_name,
        sizeof(scanner->preferred_name), preferred_name))
    {
        set_error(error, error_capacity, "Preferred camera name is too long.");
        return false;
    }
    if (pthread_mutex_init(&scanner->mutex, NULL) != 0)
    {
        set_error(error, error_capacity,
                  "Failed to initialize scanner mutex.");
        return false;
    }
    if (pthread_cond_init(&scanner->condition, NULL) != 0)
    {
        (void)pthread_mutex_destroy(&scanner->mutex);
        set_error(error, error_capacity,
                  "Failed to initialize scanner condition variable.");
        return false;
    }
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    return true;
}

bool video_sources_scanner_start(LocalVideoSourceScanner *scanner,
                                 char *error, size_t error_capacity)
{
    if (scanner == NULL)
    {
        set_error(error, error_capacity, "Scanner is not initialized.");
        return false;
    }
    scanner_lock(scanner);
    if (scanner->started)
    {
        scanner_unlock(scanner);
        return true;
    }
    scanner->started = true;
    if (pthread_create(&scanner->thread, NULL, scanner_worker, scanner) != 0)
    {
        scanner->started = false;
        scanner_unlock(scanner);
        set_error(error, error_capacity, "Failed to start camera scanner.");
        return false;
    }
    scanner_unlock(scanner);
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    return true;
}

bool video_sources_scanner_poll(LocalVideoSourceScanner *scanner,
    VideoSource *sources, size_t capacity, size_t *count, bool *ready,
    char *error, size_t error_capacity)
{
    if (count != NULL)
        *count = 0U;
    if (ready != NULL)
        *ready = false;
    if (scanner == NULL || count == NULL || ready == NULL ||
        (capacity > 0U && sources == NULL))
    {
        set_error(error, error_capacity, "Invalid scanner poll arguments.");
        return false;
    }
    scanner_lock(scanner);
    if (scanner->delivered || !scanner->done)
    {
        scanner_unlock(scanner);
        if (error != NULL && error_capacity > 0U)
            error[0] = '\0';
        return true;
    }
    if (!scanner->worker_succeeded)
    {
        set_error(error, error_capacity, scanner->error);
        scanner_unlock(scanner);
        return false;
    }
    if (scanner->result_count > capacity)
    {
        scanner_unlock(scanner);
        set_error(error, error_capacity,
                  "Scanner poll output capacity is too small.");
        return false;
    }
    if (scanner->result_count > 0U)
        memcpy(sources, scanner->results,
               scanner->result_count * sizeof(scanner->results[0]));
    *count = scanner->result_count;
    *ready = true;
    scanner->delivered = true;
    scanner_unlock(scanner);
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    return true;
}

void video_sources_scanner_dispose(LocalVideoSourceScanner *scanner)
{
    if (scanner == NULL)
        return;
    if (scanner->started)
    {
        (void)pthread_join(scanner->thread, NULL);
    }
    (void)pthread_cond_destroy(&scanner->condition);
    (void)pthread_mutex_destroy(&scanner->mutex);
    memset(scanner, 0, sizeof(*scanner));
}

bool video_sources_build_list(const VideoSourcesSettings *settings,
    const VideoSourcesBackend *backend, VideoSource *sources,
    size_t capacity, size_t *count, int *default_index,
    char *error, size_t error_capacity)
{
    VideoSource configured[VIDEO_SOURCES_MAX_SOURCES];
    VideoSource local[VIDEO_SOURCES_MAX_SOURCES];
    size_t configured_count = 0U, local_count = 0U;
    if (count != NULL)
        *count = 0U;
    if (settings == NULL || count == NULL || default_index == NULL ||
        (capacity > 0U && sources == NULL))
    {
        set_error(error, error_capacity, "Invalid source-list arguments.");
        return false;
    }
    if (!video_sources_load_configured(settings, configured,
        VIDEO_SOURCES_MAX_SOURCES, &configured_count, error, error_capacity) ||
        !video_sources_scan_local(backend, VIDEO_SOURCES_MAX_DEVICES, -1, "",
            VIDEO_SOURCES_PROBE_TIMEOUT_SEC, local,
            VIDEO_SOURCES_MAX_SOURCES, &local_count, error, error_capacity) ||
        !video_sources_merge_local(configured, configured_count, local,
            local_count, sources, capacity, count, error, error_capacity))
        return false;
    if (*count == 0U)
    {
        set_error(error, error_capacity, "No video sources are available.");
        *count = 0U;
        return false;
    }
    *default_index = video_sources_resolve_default_index(sources, *count,
        configured, configured_count, settings, NULL, NULL);
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    return true;
}

const char *video_sources_kind_name(VideoSourceKind kind)
{
    switch (kind)
    {
    case VIDEO_SOURCE_KIND_V4L2_DEVICE: return "V4L2";
    case VIDEO_SOURCE_KIND_CAMERA_INDEX: return "CAMERA";
    case VIDEO_SOURCE_KIND_RTSP: return "RTSP";
    case VIDEO_SOURCE_KIND_NETWORK: return "NETWORK";
    case VIDEO_SOURCE_KIND_FILE: return "FILE";
    case VIDEO_SOURCE_KIND_PIPELINE: return "PIPELINE";
    case VIDEO_SOURCE_KIND_UNKNOWN: break;
    }
    return "UNKNOWN";
}

static bool has_scheme(const char *path)
{
    const char *separator = strstr(path, "://");
    if (separator == NULL || separator == path)
        return false;
    for (const char *c = path; c < separator; ++c)
        if (!isalnum((unsigned char)*c) && *c != '+' && *c != '-' && *c != '.')
            return false;
    return true;
}

/* Copy a URL with any "user:password@" credentials hidden for display. */
static void redact_credentials(const char *path, char *output, size_t capacity)
{
    const char *separator = strstr(path, "://");
    const char *authority = separator != NULL ? separator + 3 : NULL;
    const char *at = authority != NULL ? strchr(authority, '@') : NULL;
    const char *slash = authority != NULL ? strchr(authority, '/') : NULL;
    if (at == NULL || (slash != NULL && slash < at))
    {
        (void)snprintf(output, capacity, "%s", path);
        return;
    }
    (void)snprintf(output, capacity, "%.*s***@%s",
                   (int)(authority - path), path, at + 1);
}

static void read_v4l2_name(int index, char *output, size_t capacity)
{
    char path[96];
    FILE *file;
    output[0] = '\0';
    (void)snprintf(path, sizeof(path),
                   "/sys/class/video4linux/video%d/name", index);
    file = fopen(path, "r");
    if (file == NULL)
        return;
    if (fgets(output, (int)capacity, file) == NULL)
        output[0] = '\0';
    output[strcspn(output, "\r\n")] = '\0';
    (void)fclose(file);
}

bool video_sources_describe(const VideoSource *source,
                            VideoSourceMetadata *metadata)
{
    const VideoSourceTarget *target;
    char label[VIDEO_SOURCES_LABEL_CAPACITY];
    if (source == NULL || metadata == NULL)
        return false;
    memset(metadata, 0, sizeof(*metadata));
    target = &source->target;
    metadata->is_local = strcmp(source->origin, "local") == 0;
    metadata->has_backend = target->backend != VIDEO_SOURCES_BACKEND_DEFAULT;
    metadata->backend = target->backend;
    if (target->kind != VIDEO_SOURCE_TARGET_PATH)
    {
        metadata->kind = VIDEO_SOURCE_KIND_CAMERA_INDEX;
        metadata->has_device_index = true;
        metadata->device_index = target->index;
        (void)snprintf(metadata->display_target,
                       sizeof(metadata->display_target), "%d", target->index);
    }
    else
    {
        const char *path = target->path;
        if (is_device_path_index(path, &metadata->device_index))
        {
            metadata->kind = VIDEO_SOURCE_KIND_V4L2_DEVICE;
            metadata->has_device_index = true;
        }
        else if (strncasecmp(path, "rtsp://", 7U) == 0 ||
                 strncasecmp(path, "rtsps://", 8U) == 0)
            metadata->kind = VIDEO_SOURCE_KIND_RTSP;
        else if (strchr(path, '!') != NULL)
            metadata->kind = VIDEO_SOURCE_KIND_PIPELINE;
        else if (has_scheme(path) && strncasecmp(path, "file://", 7U) != 0)
            metadata->kind = VIDEO_SOURCE_KIND_NETWORK;
        else if (path[0] != '\0')
            metadata->kind = VIDEO_SOURCE_KIND_FILE;
        redact_credentials(path, metadata->display_target,
                           sizeof(metadata->display_target));
    }
    if (metadata->has_device_index)
    {
        char node[64];
        (void)snprintf(node, sizeof(node), "/dev/video%d",
                       metadata->device_index);
        metadata->device_present = access(node, F_OK) == 0;
        read_v4l2_name(metadata->device_index, metadata->device_name,
                       sizeof(metadata->device_name));
    }
    /* Same rule as main.py is_sdi_source(). */
    if (copy_trimmed(label, sizeof(label), source->label))
    {
        for (char *c = label; *c != '\0'; ++c)
            *c = (char)toupper((unsigned char)*c);
        metadata->is_sdi = strcmp(label, "SDI") == 0 ||
                           strncmp(label, "SDI:", 4U) == 0;
    }
    if (target->kind == VIDEO_SOURCE_TARGET_PATH &&
        strncmp(target->path, "/dev/video", 10U) == 0)
        metadata->is_sdi = true;
    return true;
}

bool video_sources_validate(const VideoSource *source, char *error,
                            size_t error_capacity)
{
    VideoSourceMetadata metadata;
    if (source == NULL || !video_sources_describe(source, &metadata))
    {
        set_error(error, error_capacity, "Missing video source.");
        return false;
    }
    if (source->label[0] == '\0')
    {
        set_error(error, error_capacity, "Video source label is empty.");
        return false;
    }
    switch (metadata.kind)
    {
    case VIDEO_SOURCE_KIND_UNKNOWN:
        set_error(error, error_capacity, "Video source target is empty.");
        return false;
    case VIDEO_SOURCE_KIND_RTSP:
    case VIDEO_SOURCE_KIND_NETWORK:
    {
        const char *host = strstr(source->target.path, "://") + 3;
        if (*host == '\0' || *host == '/' || *host == ':')
        {
            set_error(error, error_capacity, "Stream URL has no host.");
            return false;
        }
        for (const char *c = source->target.path; *c != '\0'; ++c)
            if (isspace((unsigned char)*c))
            {
                set_error(error, error_capacity,
                          "Stream URL contains whitespace.");
                return false;
            }
        break;
    }
    case VIDEO_SOURCE_KIND_V4L2_DEVICE:
    case VIDEO_SOURCE_KIND_CAMERA_INDEX:
        if (metadata.device_index < 0 || metadata.device_index > 255)
        {
            set_error(error, error_capacity, "Camera index out of range.");
            return false;
        }
        break;
    case VIDEO_SOURCE_KIND_FILE:
    case VIDEO_SOURCE_KIND_PIPELINE:
        break;
    }
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    return true;
}
