#ifndef MAIN_DISPLAY_VIDEO_MANAGER_H
#define MAIN_DISPLAY_VIDEO_MANAGER_H

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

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

#define VM_ERROR_CAPACITY 512U

#define VM_NAME_CAPACITY 128U

#define VM_PATH_CAPACITY 1024U

#define VM_FOURCC_CAPACITY 5U

#define VM_RTSP_OPTIONS_CAPACITY 512U

typedef pthread_mutex_t VmMutex;

typedef pthread_cond_t VmCondition;

typedef pthread_t VmThread;

typedef enum
{
    VM_SOURCE_PATH,
    VM_SOURCE_INDEX
} VmSourceKind;

typedef enum
{
    VM_PROP_OPEN_TIMEOUT_MS,
    VM_PROP_READ_TIMEOUT_MS,
    VM_PROP_BUFFER_SIZE,
    VM_PROP_FOURCC,
    VM_PROP_FRAME_WIDTH,
    VM_PROP_FRAME_HEIGHT,
    VM_PROP_FPS
} VmCaptureProperty;

typedef struct
{
    const unsigned char *data;
    int width;
    int height;
    int channels;
    size_t stride;
} VmFrameView;

typedef struct
{
    unsigned char *data;
    int width;
    int height;
    int channels;
    size_t stride;
} VmOwnedFrame;

typedef struct
{
    void *context;
    bool (*open)(void *context, VmSourceKind source_kind,
                 const char *source_path, int source_index,
                 int backend, double open_timeout_sec,
                 double read_timeout_sec, bool low_latency,
                 const char *rtsp_transport,
                 const char *rtsp_capture_options, void **capture,
                 char *error, size_t error_capacity);
    bool (*is_opened)(void *context, void *capture);
    bool (*set_property)(void *context, void *capture,
                         VmCaptureProperty property, double value);
    double (*get_property)(void *context, void *capture,
                           VmCaptureProperty property);
    bool (*grab)(void *context, void *capture);
    bool (*retrieve)(void *context, void *capture, VmFrameView *frame,
                     char *error, size_t error_capacity);
    bool (*read)(void *context, void *capture, VmFrameView *frame,
                 char *error, size_t error_capacity);
    void (*release)(void *context, void *capture);
    bool (*probe_v4l2_modes)(void *context, const char *device_path,
                             char *output, size_t output_capacity,
                             char *error, size_t error_capacity);
} VmCaptureBackend;

typedef struct
{
    int width;
    int height;
    char fourcc[VM_FOURCC_CAPACITY];
    double fps;
} VmCaptureMode;

typedef struct
{
    VmCaptureBackend backend;
    void *capture;
    VmMutex capture_mutex;
    bool capture_mutex_initialized;
    VmMutex frame_mutex;
    bool frame_mutex_initialized;
    VmCondition frame_condition;
    bool frame_condition_initialized;
    bool stop_requested;
    bool reader_started;
    VmThread reader_thread;
    bool grab_latest;
    int drain_grabs;
    double frame_timeout_sec;
    double frozen_frame_timeout_sec;
    bool wait_for_new_frame;
    VmOwnedFrame latest_frame;
    bool has_latest_frame;
    double latest_frame_time;
    uint32_t latest_frame_signature;
    bool has_signature;
    double latest_frame_change_time;
    uint64_t latest_generation;
    uint64_t last_read_generation;
    int width;
    int height;
    double fps;
    bool is_rtsp;
    bool is_v4l2_device;
    bool first_frame_shape_logged;
    VmSourceKind source_kind;
    char source_path[VM_PATH_CAPACITY];
    int source_index;
    char name[VM_NAME_CAPACITY];
    int source_backend;
    bool has_source_backend;
    bool low_latency;
    char rtsp_transport[32];
    char rtsp_capture_options[VM_RTSP_OPTIONS_CAPACITY];
    double open_timeout_sec;
    int requested_width;
    int requested_height;
    char requested_fourcc[VM_FOURCC_CAPACITY];
    bool has_auto_mode;
    VmCaptureMode auto_mode;
    char error[VM_ERROR_CAPACITY];
} VideoManager;

typedef struct
{
    unsigned char *data;
    int width;
    int height;
    int channels;
    size_t stride;
    uint64_t generation;
    bool is_new_frame;
} VmFrameResult;

#ifdef __cplusplus
extern "C"
#endif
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
                        size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool video_manager_read_frame(VideoManager *manager, VmFrameResult *result);

#ifdef __cplusplus
extern "C"
#endif
bool video_manager_read_frame_with_metadata(VideoManager *manager,
                                            VmFrameResult *result);

#ifdef __cplusplus
extern "C"
#endif
void video_frame_result_destroy(VmFrameResult *result);

/* FreshFrame.detach_capture(): takes the capture handle out of the manager
 * under the capture lock and returns it WITHOUT closing it (NULL when there
 * is none or it was already detached/released).  The reader thread stops
 * reading once the handle is gone, and later reads fail with "Video source
 * has been released.".  The caller now owns the handle: close it with
 * video_manager_release_detached_capture() using a copy of manager->backend.
 * video_manager_release() is still required afterwards to join the reader
 * and free the manager's resources; it does not touch the detached handle. */
#ifdef __cplusplus
extern "C"
#endif
void *video_manager_detach_capture(VideoManager *manager);

/* Closes a handle obtained from video_manager_detach_capture(). */
#ifdef __cplusplus
extern "C"
#endif
void video_manager_release_detached_capture(const VmCaptureBackend *backend,
                                            void *capture);

/* Stops the reader, closes the capture still owned by the manager (if any)
 * and frees all resources.  Unlike video_manager_detach_capture(), this
 * closes the handle. */
#ifdef __cplusplus
extern "C"
#endif
void video_manager_release(VideoManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool video_manager_get_resolution(const VideoManager *manager,
                                  int *width, int *height);

#ifdef __cplusplus
extern "C"
#endif
const char *video_manager_last_error(const VideoManager *manager);

/* OpenCV cv::VideoCapture implementation of VmCaptureBackend
 * (src/video_capture_opencv.cpp). */
#ifdef __cplusplus
extern "C"
#endif
bool video_manager_opencv_backend(VmCaptureBackend *backend);

/* ------------------------------------------------------------------------
 * VideoSession: asynchronous acquisition for one selected source at a time.
 * Ports the open-attempt / switch / retry logic of main.py.  A worker thread
 * owns every VideoManager; open attempts run on helper threads so a hung
 * driver never blocks switching or shutdown.  The GUI only ever receives
 * reference-counted, immutable frame copies.
 * ------------------------------------------------------------------------ */

#define VM_SESSION_MAX_SOURCES 64U

typedef enum
{
    VM_PIXEL_BGR24,  /* 3 bytes per pixel, OpenCV order */
    VM_PIXEL_BGRX32  /* 4 bytes per pixel, matches CAIRO_FORMAT_RGB24 on LE */
} VmPixelFormat;

/* Immutable after publication; release with vm_shared_frame_unref(). */
typedef struct
{
    unsigned char *data;
    int width;
    int height;
    size_t stride;
    VmPixelFormat format;
    uint64_t generation;      /* session-wide, increases per published frame */
    double capture_time;      /* CLOCK_MONOTONIC seconds */
    int source_index;
    int refcount;             /* private: use ref/unref */
} VmSharedFrame;

typedef struct
{
    char label[VM_NAME_CAPACITY];
    VmSourceKind kind;
    char path[VM_PATH_CAPACITY];
    int index;
    bool has_backend;
    int backend;
    bool is_sdi;
} VmSessionSource;

typedef struct
{
    double open_timeout_sec;
    double frame_timeout_sec;
    double frozen_frame_timeout_sec; /* applied to V4L2 sources only */
    double retry_interval_sec;
    int v4l2_width;
    int v4l2_height;
    int sdi_width;                   /* SDI fallback when v4l2 size is 0 */
    int sdi_height;
    char v4l2_fourcc[VM_FOURCC_CAPACITY];
    bool auto_fallback;              /* rotate to next source on failure */
    VmPixelFormat output_format;
} VmSessionOptions;

typedef enum
{
    VM_SESSION_IDLE,
    VM_SESSION_OPENING,
    VM_SESSION_STREAMING,
    VM_SESSION_RETRY_WAIT,
    VM_SESSION_STOPPED
} VmSessionState;

typedef struct
{
    VmSessionState state;
    int requested_index;
    int active_index;            /* source currently delivering frames, -1 */
    char label[VM_NAME_CAPACITY];
    double state_elapsed_sec;
    double retry_in_sec;
    double open_timeout_sec;
    uint64_t frames;             /* frames published since start */
    uint64_t generation;
    double last_frame_age_sec;   /* < 0 when no frame yet for this source */
    double measured_fps;
    int width;
    int height;
    unsigned int open_attempts;
    unsigned int open_failures;
    unsigned int stream_failures;
    size_t source_count;
    char message[VM_ERROR_CAPACITY];
} VmSessionStatus;

typedef struct
{
    VmCaptureBackend backend;
    VmSessionOptions options;
    pthread_mutex_t mutex;
    pthread_cond_t wake;
    bool initialized;
    bool started;
    bool stop_requested;
    pthread_t thread;
    VmSessionSource sources[VM_SESSION_MAX_SOURCES];
    size_t source_count;
    double retry_at[VM_SESSION_MAX_SOURCES];
    int requested_index;
    uint64_t request_serial;
    VmSharedFrame *latest;
    VmSessionStatus status;
    double state_since;
    double fps_window_start;
    uint64_t fps_window_frames;
} VideoSession;

#ifdef __cplusplus
extern "C"
#endif
VmSharedFrame *vm_shared_frame_ref(VmSharedFrame *frame);

#ifdef __cplusplus
extern "C"
#endif
void vm_shared_frame_unref(VmSharedFrame *frame);

#ifdef __cplusplus
extern "C"
#endif
void video_session_options_init(VmSessionOptions *options);

#ifdef __cplusplus
extern "C"
#endif
bool video_session_init(VideoSession *session,
                        const VmCaptureBackend *backend,
                        const VmSessionOptions *options,
                        char *error, size_t error_capacity);

/* Replace the source list (allowed while running; indexes are re-validated). */
#ifdef __cplusplus
extern "C"
#endif
bool video_session_set_sources(VideoSession *session,
                               const VmSessionSource *sources, size_t count);

#ifdef __cplusplus
extern "C"
#endif
bool video_session_start(VideoSession *session, int initial_index,
                         char *error, size_t error_capacity);

/* Request a source; returns immediately.  -1 selects no source. */
#ifdef __cplusplus
extern "C"
#endif
bool video_session_select(VideoSession *session, int index);

/* New reference to the newest frame, or NULL.  Caller must unref. */
#ifdef __cplusplus
extern "C"
#endif
VmSharedFrame *video_session_acquire_frame(VideoSession *session);

#ifdef __cplusplus
extern "C"
#endif
void video_session_get_status(VideoSession *session, VmSessionStatus *status);

#ifdef __cplusplus
extern "C"
#endif
const char *video_session_state_name(VmSessionState state);

/* Stops the worker and waits (bounded) for in-flight open attempts. */
#ifdef __cplusplus
extern "C"
#endif
void video_session_stop(VideoSession *session);

#ifdef __cplusplus
extern "C"
#endif
void video_session_destroy(VideoSession *session);

#endif
