/* VideoSession with the real OpenCV backend and synthetic sources:
 *   0  GStreamer videotestsrc pipeline (live 30 fps)
 *   1  ffmpeg MPEG-TS over TCP (network stream; killed and restarted)
 *   2  missing V4L2 device
 *   3  recorded file produced by ffmpeg
 * Parts needing GStreamer or ffmpeg print SKIP when unavailable. */
#include "video_manager.h"
#include "video_sources.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

#define TCP_PORT "56417"

static double now_sec(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void sleep_sec(double s)
{
    struct timespec d = {(time_t)s, (long)((s - (double)(time_t)s) * 1e9)};
    nanosleep(&d, NULL);
}

static bool have_ffmpeg(void)
{
    return system("command -v ffmpeg >/dev/null 2>&1") == 0;
}

static pid_t start_tcp_stream(void)
{
    pid_t pid = fork();
    if (pid == 0)
    {
        if (freopen("/dev/null", "w", stderr) == NULL)
            _exit(126);
        execlp("ffmpeg", "ffmpeg", "-nostdin", "-loglevel", "error", "-re", "-f", "lavfi",
               "-i", "testsrc2=size=640x360:rate=30", "-c:v", "mpeg2video", "-q:v", "6",
               "-f", "mpegts", "tcp://127.0.0.1:" TCP_PORT "?listen=1", (char *)NULL);
        _exit(127);
    }
    sleep_sec(0.5);
    return pid;
}

static void stop_process(pid_t pid)
{
    if (pid > 0)
    {
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
    }
}

static VmSessionSource path_source(const char *label, const char *path)
{
    VmSessionSource s;
    memset(&s, 0, sizeof(s));
    snprintf(s.label, sizeof(s.label), "%s", label);
    snprintf(s.path, sizeof(s.path), "%s", path);
    s.kind = VM_SOURCE_PATH;
    s.is_sdi = strncmp(path, "/dev/video", 10) == 0;
    return s;
}

/* Wait for a frame from `index` (and optionally of a given width). */
static VmSharedFrame *wait_frame(VideoSession *session, int index, int width, double timeout)
{
    double deadline = now_sec() + timeout;
    uint64_t seen = 0;
    while (now_sec() < deadline)
    {
        VmSharedFrame *frame = video_session_acquire_frame(session);
        if (frame != NULL && frame->source_index == index &&
            (width <= 0 || frame->width == width) && frame->generation != seen)
            return frame;
        if (frame != NULL)
            seen = frame->generation;
        vm_shared_frame_unref(frame);
        sleep_sec(0.02);
    }
    return NULL;
}

int main(void)
{
    VmCaptureBackend backend;
    VmSessionOptions options;
    VideoSession session;
    VmSessionStatus status;
    VmSharedFrame *frame;
    char error[256];
    bool ffmpeg = have_ffmpeg();
    pid_t tcp = -1;
    const char *clip = "/tmp/main_display_test_clip.avi";

    CHECK(video_manager_opencv_backend(&backend));
    if (ffmpeg)
        CHECK(system("ffmpeg -nostdin -loglevel error -y -f lavfi -i testsrc=size=400x300:rate=25 "
                     "-t 4 -c:v mjpeg /tmp/main_display_test_clip.avi") == 0);
    VmSessionSource sources[] = {
        path_source("PATTERN", "videotestsrc is-live=true pattern=ball ! videoconvert ! appsink"),
        path_source("NET:TCP", "tcp://127.0.0.1:" TCP_PORT),
        path_source("SDI", "/dev/video99"),
        path_source("FILE", clip),
    };
    video_session_options_init(&options);
    options.open_timeout_sec = 4.0;
    options.frame_timeout_sec = 1.5;
    options.retry_interval_sec = 0.5;
    options.auto_fallback = false;
    CHECK(video_session_init(&session, &backend, &options, error, sizeof(error)));
    CHECK(video_session_set_sources(&session, sources, 4));
    CHECK(video_session_start(&session, 0, error, sizeof(error)));

    /* 0: live pattern, full frame rate (buffered-only draining). */
    frame = wait_frame(&session, 0, 0, 8.0);
    if (frame == NULL)
        printf("SKIP: GStreamer videotestsrc pipeline unavailable\n");
    else
    {
        CHECK(frame->width == 320 && frame->height == 240);
        CHECK(frame->format == VM_PIXEL_BGRX32 && frame->stride == 320U * 4U);
        vm_shared_frame_unref(frame);
        sleep_sec(2.5);
        video_session_get_status(&session, &status);
        printf("pattern: %.1f fps measured\n", status.measured_fps);
        CHECK(status.state == VM_SESSION_STREAMING && status.measured_fps > 20.0);
    }

    if (ffmpeg)
    {
        /* 1: network stream; switch, then lose and recover it. */
        tcp = start_tcp_stream();
        CHECK(video_session_select(&session, 1));
        frame = wait_frame(&session, 1, 640, 10.0);
        CHECK(frame != NULL);
        vm_shared_frame_unref(frame);
        video_session_get_status(&session, &status);
        unsigned int stream_failures = status.stream_failures;
        stop_process(tcp);
        double lost_at = now_sec();
        while (now_sec() - lost_at < 6.0)
        {
            video_session_get_status(&session, &status);
            if (status.stream_failures > stream_failures)
                break;
            sleep_sec(0.05);
        }
        printf("tcp: failure detected after %.2fs (%s)\n", now_sec() - lost_at, status.message);
        CHECK(status.stream_failures > stream_failures);
        CHECK(video_session_acquire_frame(&session) == NULL); /* no stale frame */
        tcp = start_tcp_stream();
        double restarted = now_sec();
        frame = wait_frame(&session, 1, 640, 12.0);
        CHECK(frame != NULL);
        printf("tcp: recovered %.2fs after restart\n", now_sec() - restarted);
        vm_shared_frame_unref(frame);
    }
    else
        printf("SKIP: ffmpeg not installed (network stream and file tests)\n");

    /* 2: missing device -> open failure, retry wait, no frame. */
    CHECK(video_session_select(&session, 2));
    sleep_sec(1.0);
    video_session_get_status(&session, &status);
    CHECK(status.open_failures >= 1);
    CHECK(status.active_index == -1);

    if (ffmpeg)
    {
        /* 3: recorded file. */
        CHECK(video_session_select(&session, 3));
        frame = wait_frame(&session, 3, 400, 8.0);
        CHECK(frame != NULL && frame->height == 300);
        vm_shared_frame_unref(frame);
    }
    video_session_destroy(&session);
    stop_process(tcp);

    /* Repeated startup/shutdown with a real backend. */
    for (int i = 0; i < 8; ++i)
    {
        CHECK(video_session_init(&session, &backend, &options, error, sizeof(error)));
        CHECK(video_session_set_sources(&session, sources, 1));
        CHECK(video_session_start(&session, 0, error, sizeof(error)));
        if (i % 4 == 0)
            vm_shared_frame_unref(wait_frame(&session, 0, 0, 8.0));
        video_session_destroy(&session);
    }

    /* Local camera scan must complete (possibly empty) without hanging. */
    {
        VideoSourcesBackend scan;
        VideoSource found[VIDEO_SOURCES_MAX_SOURCES];
        size_t count = 99;
        double started = now_sec();
        CHECK(video_sources_opencv_backend(&scan));
        CHECK(video_sources_scan_local(&scan, 20, -1, "", 0.75, found,
                                       VIDEO_SOURCES_MAX_SOURCES, &count, error, sizeof(error)));
        printf("local scan: %zu camera(s) in %.2fs\n", count, now_sec() - started);
        for (size_t i = 0; i < count; ++i)
        {
            VideoSourceMetadata metadata;
            CHECK(video_sources_describe(&found[i], &metadata));
            CHECK(metadata.kind == VIDEO_SOURCE_KIND_V4L2_DEVICE);
        }
    }
    if (ffmpeg)
        unlink(clip);
    if (failures == 0)
        printf("test_video_opencv: PASS\n");
    return failures == 0 ? 0 : 1;
}
