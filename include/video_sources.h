#ifndef MAIN_DISPLAY_VIDEO_SOURCES_H
#define MAIN_DISPLAY_VIDEO_SOURCES_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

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

typedef enum
{
    VIDEO_SOURCE_TARGET_PATH,
    VIDEO_SOURCE_TARGET_INDEX,
    VIDEO_SOURCE_TARGET_INDEX_BACKEND
} VideoSourceTargetKind;

typedef struct
{
    VideoSourceTargetKind kind;
    char path[VIDEO_SOURCES_TARGET_CAPACITY];
    int index;
    int backend;
} VideoSourceTarget;

typedef struct
{
    char label[VIDEO_SOURCES_LABEL_CAPACITY];
    VideoSourceTarget target;
    char origin[VIDEO_SOURCES_ORIGIN_CAPACITY];
} VideoSource;

typedef struct
{
    char name[VIDEO_SOURCES_LABEL_CAPACITY];
    int index;
    bool has_backend;
    int backend;
} VideoCameraInfo;

typedef enum
{
    VIDEO_SOURCE_PROBE_FOUND,
    VIDEO_SOURCE_PROBE_UNAVAILABLE,
    VIDEO_SOURCE_PROBE_TIMEOUT,
    VIDEO_SOURCE_PROBE_ERROR
} VideoSourceProbeStatus;

typedef struct
{
    void *context;
    bool (*enumerate_cameras)(void *context, VideoCameraInfo *cameras,
        size_t capacity, size_t *count, char *error, size_t error_capacity);
    VideoSourceProbeStatus (*probe_camera)(void *context,
        VideoSourceTargetKind target_kind, const char *path, int index,
        int backend, const char *backend_name, double timeout_sec,
        int *width, int *height, char *error, size_t error_capacity);
    void (*log_warning)(void *context, const char *message);
} VideoSourcesBackend;

typedef struct
{
    char default_source[VIDEO_SOURCES_LABEL_CAPACITY];
    int default_source_index;
    char source_labels[VIDEO_SOURCES_MAX_SOURCES]
                      [VIDEO_SOURCES_LABEL_CAPACITY];
    size_t source_label_count;
    char source_paths[VIDEO_SOURCES_MAX_SOURCES]
                     [VIDEO_SOURCES_TARGET_CAPACITY];
    size_t source_path_count;
} VideoSourcesSettings;

typedef struct
{
    VideoSourcesBackend backend;
    int max_devices;
    int preferred_index;
    char preferred_name[VIDEO_SOURCES_LABEL_CAPACITY];
    bool started;
    bool done;
    bool delivered;
    bool worker_succeeded;
    size_t result_count;
    VideoSource results[VIDEO_SOURCES_MAX_SOURCES];
    char error[VIDEO_SOURCES_ERROR_CAPACITY];
    pthread_mutex_t mutex;
    pthread_cond_t condition;
    pthread_t thread;
} LocalVideoSourceScanner;

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_normalize_config_target(const char *source_path,
                                           VideoSourceTarget *target);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_load_configured(const VideoSourcesSettings *settings,
    VideoSource *sources, size_t capacity, size_t *count,
    char *error, size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_default_prefers_internal(
    const VideoSourcesSettings *settings);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_configured_source_key(const VideoSourceTarget *target,
    char *key, size_t key_capacity);

#ifdef __cplusplus
extern "C"
#endif
size_t video_sources_configured_source_keys(const VideoSourceTarget *target,
    char keys[3][VIDEO_SOURCES_TARGET_CAPACITY]);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_scan_local(const VideoSourcesBackend *backend,
    int max_devices, int preferred_index, const char *preferred_name,
    double timeout_sec, VideoSource *sources, size_t capacity, size_t *count,
    char *error, size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_merge_local(const VideoSource *configured_sources,
    size_t configured_count, const VideoSource *local_sources,
    size_t local_count, VideoSource *merged_sources, size_t capacity,
    size_t *merged_count, char *error, size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
int video_sources_resolve_default_index(const VideoSource *all_sources,
    size_t all_count, const VideoSource *configured_sources,
    size_t configured_count, const VideoSourcesSettings *settings,
    void (*warning_callback)(void *context, const char *message),
    void *warning_context);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_scanner_init(LocalVideoSourceScanner *scanner,
    const VideoSourcesBackend *backend, int max_devices,
    int preferred_index, const char *preferred_name,
    char *error, size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_scanner_start(LocalVideoSourceScanner *scanner,
                                 char *error, size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_scanner_poll(LocalVideoSourceScanner *scanner,
    VideoSource *sources, size_t capacity, size_t *count, bool *ready,
    char *error, size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
void video_sources_scanner_dispose(LocalVideoSourceScanner *scanner);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_build_list(const VideoSourcesSettings *settings,
    const VideoSourcesBackend *backend, VideoSource *sources,
    size_t capacity, size_t *count, int *default_index,
    char *error, size_t error_capacity);

/* Classification of a source target for diagnostics and validation. */
typedef enum
{
    VIDEO_SOURCE_KIND_UNKNOWN,
    VIDEO_SOURCE_KIND_V4L2_DEVICE,
    VIDEO_SOURCE_KIND_CAMERA_INDEX,
    VIDEO_SOURCE_KIND_RTSP,
    VIDEO_SOURCE_KIND_NETWORK,
    VIDEO_SOURCE_KIND_FILE,
    VIDEO_SOURCE_KIND_PIPELINE
} VideoSourceKind;

typedef struct
{
    VideoSourceKind kind;
    bool is_sdi;          /* main.py is_sdi_source(): label SDI or /dev/video */
    bool is_local;        /* discovered by the local camera scanner */
    bool has_backend;
    int backend;
    bool has_device_index;
    int device_index;
    bool device_present;  /* /dev/videoN exists right now */
    char device_name[VIDEO_SOURCES_LABEL_CAPACITY];     /* sysfs V4L2 name */
    char display_target[VIDEO_SOURCES_TARGET_CAPACITY]; /* credentials hidden */
} VideoSourceMetadata;

#ifdef __cplusplus
extern "C"
#endif
const char *video_sources_kind_name(VideoSourceKind kind);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_describe(const VideoSource *source,
                            VideoSourceMetadata *metadata);

#ifdef __cplusplus
extern "C"
#endif
bool video_sources_validate(const VideoSource *source, char *error,
                            size_t error_capacity);

/* OpenCV-backed enumeration and probing (src/video_capture_opencv.cpp). */
#ifdef __cplusplus
extern "C"
#endif
bool video_sources_opencv_backend(VideoSourcesBackend *backend);

#endif
