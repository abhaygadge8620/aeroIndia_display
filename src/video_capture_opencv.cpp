/*
 * Concrete OpenCV capture backend for VideoManager (VmCaptureBackend) and the
 * local camera scanner (VideoSourcesBackend).
 *
 * OpenCV 4 no longer implements the legacy C capture API (cvCreateFileCapture,
 * cvCreateCameraCapture return NULL), so cv::VideoCapture is wrapped here and
 * exposed to the C11 modules through plain C callbacks.  Nothing in this file
 * draws, tracks or controls anything; it only acquires frames.
 */
#include <opencv2/core.hpp>
#include <opencv2/core/utils/logger.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <strings.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern "C" {
#include "video_manager.h"
#include "video_sources.h"
}

namespace {

struct OpenCvCapture {
    cv::VideoCapture capture;
    cv::Mat frame;
    cv::Mat converted;
};

void set_error(char *error, size_t capacity, const char *message)
{
    if (error != nullptr && capacity > 0U)
        (void)snprintf(error, capacity, "%s", message != nullptr ? message : "");
}

int to_opencv_property(VmCaptureProperty property)
{
    switch (property) {
    case VM_PROP_OPEN_TIMEOUT_MS: return cv::CAP_PROP_OPEN_TIMEOUT_MSEC;
    case VM_PROP_READ_TIMEOUT_MS: return cv::CAP_PROP_READ_TIMEOUT_MSEC;
    case VM_PROP_BUFFER_SIZE: return cv::CAP_PROP_BUFFERSIZE;
    case VM_PROP_FOURCC: return cv::CAP_PROP_FOURCC;
    case VM_PROP_FRAME_WIDTH: return cv::CAP_PROP_FRAME_WIDTH;
    case VM_PROP_FRAME_HEIGHT: return cv::CAP_PROP_FRAME_HEIGHT;
    case VM_PROP_FPS: return cv::CAP_PROP_FPS;
    }
    return -1;
}

/* Normalise every decoded frame to 8-bit BGR so consumers see one layout. */
bool export_frame(OpenCvCapture *state, VmFrameView *view, char *error, size_t capacity)
{
    const cv::Mat *source = &state->frame;
    if (state->frame.empty()) {
        set_error(error, capacity, "Empty frame from video source.");
        return false;
    }
    try {
        if (state->frame.depth() != CV_8U) {
            state->frame.convertTo(state->converted, CV_8U);
            source = &state->converted;
        }
        if (source->channels() == 1) {
            cv::cvtColor(*source, state->converted, cv::COLOR_GRAY2BGR);
            source = &state->converted;
        } else if (source->channels() == 4) {
            cv::cvtColor(*source, state->converted, cv::COLOR_BGRA2BGR);
            source = &state->converted;
        } else if (source->channels() != 3) {
            set_error(error, capacity, "Unsupported frame channel count.");
            return false;
        }
    } catch (const cv::Exception &exception) {
        set_error(error, capacity, exception.what());
        return false;
    }
    view->data = source->data;
    view->width = source->cols;
    view->height = source->rows;
    view->channels = 3;
    view->stride = source->step[0];
    return true;
}

bool cv_open(void *context, VmSourceKind kind, const char *path, int index,
             int backend, double open_timeout_sec, double read_timeout_sec,
             bool low_latency, const char *rtsp_transport,
             const char *rtsp_capture_options, void **capture,
             char *error, size_t capacity)
{
    (void)context;
    (void)low_latency;
    (void)rtsp_transport;
    (void)rtsp_capture_options; /* applied through OPENCV_FFMPEG_CAPTURE_OPTIONS */
    if (capture == nullptr)
        return false;
    *capture = nullptr;
    std::unique_ptr<OpenCvCapture> state(new (std::nothrow) OpenCvCapture());
    if (!state) {
        set_error(error, capacity, "Out of memory opening video source.");
        return false;
    }
    const int open_ms = (int)std::max(100.0, open_timeout_sec * 1000.0);
    const int read_ms = (int)std::max(100.0, read_timeout_sec * 1000.0);
    const std::vector<int> timeouts = {
        cv::CAP_PROP_OPEN_TIMEOUT_MSEC, open_ms,
        cv::CAP_PROP_READ_TIMEOUT_MSEC, read_ms
    };
    try {
        bool opened = false;
        if (kind == VM_SOURCE_INDEX) {
            opened = state->capture.open(index, backend);
        } else {
            const std::string target(path != nullptr ? path : "");
            /* FFmpeg honours open/read timeouts; other backends may reject
             * unknown parameters, so fall back to a plain open. */
            if (backend == cv::CAP_FFMPEG || backend == cv::CAP_ANY)
                opened = state->capture.open(target, backend, timeouts);
            /* A failed FFmpeg open already used the full open timeout (e.g.
             * an unreachable host); repeating it only doubles the wait. */
            if (!opened && backend != cv::CAP_FFMPEG)
                opened = state->capture.open(target, backend);
        }
        if (!opened || !state->capture.isOpened()) {
            set_error(error, capacity, "OpenCV could not open the source.");
            return false;
        }
    } catch (const cv::Exception &exception) {
        set_error(error, capacity, exception.what());
        return false;
    }
    *capture = state.release();
    return true;
}

bool cv_is_opened(void *context, void *capture)
{
    (void)context;
    return capture != nullptr && static_cast<OpenCvCapture *>(capture)->capture.isOpened();
}

bool cv_set_property(void *context, void *capture, VmCaptureProperty property, double value)
{
    (void)context;
    int id = to_opencv_property(property);
    if (capture == nullptr || id < 0)
        return false;
    try {
        return static_cast<OpenCvCapture *>(capture)->capture.set(id, value);
    } catch (const cv::Exception &) {
        return false;
    }
}

double cv_get_property(void *context, void *capture, VmCaptureProperty property)
{
    (void)context;
    int id = to_opencv_property(property);
    if (capture == nullptr || id < 0)
        return 0.0;
    try {
        return static_cast<OpenCvCapture *>(capture)->capture.get(id);
    } catch (const cv::Exception &) {
        return 0.0;
    }
}

bool cv_grab(void *context, void *capture)
{
    (void)context;
    if (capture == nullptr)
        return false;
    try {
        return static_cast<OpenCvCapture *>(capture)->capture.grab();
    } catch (const cv::Exception &) {
        return false;
    }
}

bool cv_retrieve(void *context, void *capture, VmFrameView *frame, char *error, size_t capacity)
{
    (void)context;
    OpenCvCapture *state = static_cast<OpenCvCapture *>(capture);
    if (state == nullptr || frame == nullptr)
        return false;
    try {
        if (!state->capture.retrieve(state->frame)) {
            set_error(error, capacity, "Failed to retrieve frame.");
            return false;
        }
    } catch (const cv::Exception &exception) {
        set_error(error, capacity, exception.what());
        return false;
    }
    return export_frame(state, frame, error, capacity);
}

bool cv_read(void *context, void *capture, VmFrameView *frame, char *error, size_t capacity)
{
    (void)context;
    OpenCvCapture *state = static_cast<OpenCvCapture *>(capture);
    if (state == nullptr || frame == nullptr)
        return false;
    try {
        if (!state->capture.read(state->frame)) {
            set_error(error, capacity, "Failed to read frame.");
            return false;
        }
    } catch (const cv::Exception &exception) {
        set_error(error, capacity, exception.what());
        return false;
    }
    return export_frame(state, frame, error, capacity);
}

void cv_release(void *context, void *capture)
{
    (void)context;
    OpenCvCapture *state = static_cast<OpenCvCapture *>(capture);
    if (state == nullptr)
        return;
    try {
        state->capture.release();
    } catch (const cv::Exception &) {
    }
    delete state;
}

double monotonic_seconds()
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

/* Equivalent of `v4l2-ctl --device X --list-formats-ext` with a 1.5 s limit. */
bool cv_probe_v4l2_modes(void *context, const char *device_path, char *output,
                         size_t output_capacity, char *error, size_t capacity)
{
    (void)context;
    if (device_path == nullptr || output == nullptr || output_capacity == 0U)
        return false;
    output[0] = '\0';
    int pipe_fd[2];
    if (pipe(pipe_fd) != 0) {
        set_error(error, capacity, "pipe() failed for v4l2-ctl.");
        return false;
    }
    pid_t child = fork();
    if (child < 0) {
        close(pipe_fd[0]);
        close(pipe_fd[1]);
        set_error(error, capacity, "fork() failed for v4l2-ctl.");
        return false;
    }
    if (child == 0) {
        dup2(pipe_fd[1], STDOUT_FILENO);
        int null_fd = open("/dev/null", O_WRONLY);
        if (null_fd >= 0)
            dup2(null_fd, STDERR_FILENO);
        close(pipe_fd[0]);
        close(pipe_fd[1]);
        execlp("v4l2-ctl", "v4l2-ctl", "--device", device_path, "--list-formats-ext", (char *)nullptr);
        _exit(127);
    }
    close(pipe_fd[1]);
    size_t used = 0U;
    const double deadline = monotonic_seconds() + 1.5;
    bool timed_out = false;
    for (;;) {
        int remaining_ms = (int)((deadline - monotonic_seconds()) * 1000.0);
        if (remaining_ms <= 0) {
            timed_out = true;
            break;
        }
        struct pollfd descriptor = {pipe_fd[0], POLLIN, 0};
        int ready = poll(&descriptor, 1, remaining_ms);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready <= 0) {
            timed_out = ready == 0;
            break;
        }
        char chunk[4096];
        ssize_t count = read(pipe_fd[0], chunk, sizeof(chunk));
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            break;
        size_t copy = std::min((size_t)count, output_capacity - 1U - used);
        memcpy(output + used, chunk, copy);
        used += copy;
    }
    output[used] = '\0';
    close(pipe_fd[0]);
    if (timed_out)
        kill(child, SIGKILL);
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
    if (timed_out || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        set_error(error, capacity, timed_out ? "v4l2-ctl timed out." : "v4l2-ctl unavailable or failed.");
        return false;
    }
    return true;
}

/* ---- Local camera probing (VideoSourcesBackend) ---- */

struct ProbeShared {
    std::mutex mutex;
    std::condition_variable done_condition;
    bool done = false;
    bool found = false;
    int width = 0;
    int height = 0;
};

bool read_sysfs_name(const char *device_name, char *output, size_t capacity)
{
    char path[512];
    (void)snprintf(path, sizeof(path), "/sys/class/video4linux/%s/name", device_name);
    FILE *file = fopen(path, "r");
    if (file == nullptr)
        return false;
    bool ok = fgets(output, (int)capacity, file) != nullptr;
    fclose(file);
    if (ok)
        output[strcspn(output, "\r\n")] = '\0';
    return ok;
}

bool cv_enumerate_cameras(void *context, VideoCameraInfo *cameras, size_t capacity,
                          size_t *count, char *error, size_t error_capacity)
{
    (void)context;
    if (count == nullptr)
        return false;
    *count = 0U;
    DIR *directory = opendir("/sys/class/video4linux");
    if (directory == nullptr)
        return true; /* No V4L2 class: nothing to enumerate. */
    struct dirent *entry;
    while ((entry = readdir(directory)) != nullptr) {
        int index = -1;
        if (sscanf(entry->d_name, "video%d", &index) != 1 || index < 0)
            continue;
        if (*count >= capacity) {
            set_error(error, error_capacity, "Too many cameras for enumeration buffer.");
            break;
        }
        VideoCameraInfo *info = &cameras[*count];
        memset(info, 0, sizeof(*info));
        if (!read_sysfs_name(entry->d_name, info->name, sizeof(info->name)))
            (void)snprintf(info->name, sizeof(info->name), "%s", entry->d_name);
        info->index = index;
        info->has_backend = true;
        info->backend = cv::CAP_V4L2;
        ++*count;
    }
    closedir(directory);
    return true;
}

VideoSourceProbeStatus cv_probe_camera(void *context, VideoSourceTargetKind kind,
                                       const char *path, int index, int backend,
                                       const char *backend_name, double timeout_sec,
                                       int *width, int *height, char *error,
                                       size_t error_capacity)
{
    (void)context;
    (void)backend_name;
    std::shared_ptr<ProbeShared> shared = std::make_shared<ProbeShared>();
    const std::string target(path != nullptr ? path : "");
    const int api = backend == VIDEO_SOURCES_BACKEND_DEFAULT ? cv::CAP_ANY : backend;
    const bool by_index = kind != VIDEO_SOURCE_TARGET_PATH;
    try {
        /* Detached like the Python probe thread: a wedged driver must not
         * block startup; the worker cleans up whenever it returns. */
        std::thread([shared, target, index, api, by_index]() {
            bool found = false;
            int w = 0, h = 0;
            try {
                cv::VideoCapture capture;
                bool opened = by_index ? capture.open(index, api) : capture.open(target, api);
                cv::Mat frame;
                if (opened && capture.isOpened() && capture.read(frame) && !frame.empty()) {
                    found = true;
                    w = (int)capture.get(cv::CAP_PROP_FRAME_WIDTH);
                    h = (int)capture.get(cv::CAP_PROP_FRAME_HEIGHT);
                    if (w <= 0 || h <= 0) {
                        w = frame.cols;
                        h = frame.rows;
                    }
                }
                capture.release();
            } catch (const cv::Exception &) {
                found = false;
            }
            std::lock_guard<std::mutex> lock(shared->mutex);
            shared->found = found;
            shared->width = w;
            shared->height = h;
            shared->done = true;
            shared->done_condition.notify_all();
        }).detach();
    } catch (const std::exception &) {
        set_error(error, error_capacity, "Failed to start camera probe thread.");
        return VIDEO_SOURCE_PROBE_ERROR;
    }
    std::unique_lock<std::mutex> lock(shared->mutex);
    const auto wait = std::chrono::milliseconds((long)(std::max(0.1, timeout_sec) * 1000.0));
    if (!shared->done_condition.wait_for(lock, wait, [&shared]() { return shared->done; }))
        return VIDEO_SOURCE_PROBE_TIMEOUT;
    if (!shared->found)
        return VIDEO_SOURCE_PROBE_UNAVAILABLE;
    if (width != nullptr)
        *width = shared->width;
    if (height != nullptr)
        *height = shared->height;
    return VIDEO_SOURCE_PROBE_FOUND;
}

void cv_log_warning(void *context, const char *message)
{
    (void)context;
    if (message != nullptr)
        (void)fprintf(stderr, "%s\n", message);
}

} // namespace

extern "C" bool video_manager_opencv_backend(VmCaptureBackend *backend)
{
    if (backend == nullptr)
        return false;
    memset(backend, 0, sizeof(*backend));
    backend->open = cv_open;
    backend->is_opened = cv_is_opened;
    backend->set_property = cv_set_property;
    backend->get_property = cv_get_property;
    backend->grab = cv_grab;
    backend->retrieve = cv_retrieve;
    backend->read = cv_read;
    backend->release = cv_release;
    backend->probe_v4l2_modes = cv_probe_v4l2_modes;
    /* Keep OpenCV/FFmpeg chatter (failed probes, RTSP retries) off stderr. */
    cv::utils::logging::setLogLevel(cv::utils::logging::LOG_LEVEL_ERROR);
    return true;
}

extern "C" bool video_sources_opencv_backend(VideoSourcesBackend *backend)
{
    if (backend == nullptr)
        return false;
    memset(backend, 0, sizeof(*backend));
    backend->enumerate_cameras = cv_enumerate_cameras;
    backend->probe_camera = cv_probe_camera;
    backend->log_warning = cv_log_warning;
    cv::utils::logging::setLogLevel(cv::utils::logging::LOG_LEVEL_ERROR);
    return true;
}
