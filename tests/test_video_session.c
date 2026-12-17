/* VideoSession tests with a synthetic capture backend (no devices needed).
 * Source paths encode behaviour:
 *   "ok:<value>"      endless frames filled with <value>
 *   "fail"            open fails immediately
 *   "hang:<ms>"       open blocks for <ms>, then fails
 *   "stall:<n>:<v>"   n frames of <v>, then grab() fails forever        */
#include "video_manager.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

enum { W = 64, H = 48 };

typedef struct
{
    int value;
    int remaining; /* < 0: unlimited */
    unsigned char pixels[W * H * 3];
} FakeCapture;

static atomic_int live_captures;

static void sleep_ms(int ms)
{
    struct timespec delay = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&delay, NULL);
}

static double now_sec(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static bool fake_open(void *context, VmSourceKind kind, const char *path,
                      int index, int backend, double open_timeout_sec,
                      double read_timeout_sec, bool low_latency,
                      const char *transport, const char *options,
                      void **capture, char *error, size_t capacity)
{
    (void)context; (void)kind; (void)index; (void)backend;
    (void)open_timeout_sec; (void)read_timeout_sec; (void)low_latency;
    (void)transport; (void)options;
    FakeCapture *fake;
    int a = 0, b = 0;
    *capture = NULL;
    if (sscanf(path, "hang:%d", &a) == 1)
    {
        sleep_ms(a);
        snprintf(error, capacity, "hung source gave up");
        return false;
    }
    if (strcmp(path, "fail") == 0)
    {
        snprintf(error, capacity, "synthetic open failure");
        return false;
    }
    fake = calloc(1, sizeof(*fake));
    if (fake == NULL)
        return false;
    if (sscanf(path, "ok:%d", &a) == 1)
    {
        fake->value = a;
        fake->remaining = -1;
    }
    else if (sscanf(path, "stall:%d:%d", &a, &b) == 2)
    {
        fake->value = b;
        fake->remaining = a;
    }
    else
    {
        free(fake);
        return false;
    }
    atomic_fetch_add(&live_captures, 1);
    *capture = fake;
    return true;
}

static bool fake_is_opened(void *context, void *capture)
{
    (void)context;
    return capture != NULL;
}

static double fake_get(void *context, void *capture, VmCaptureProperty p)
{
    (void)context; (void)capture;
    return p == VM_PROP_FRAME_WIDTH ? W : p == VM_PROP_FRAME_HEIGHT ? H :
           p == VM_PROP_FPS ? 100.0 : 0.0;
}

static bool fake_set(void *context, void *capture, VmCaptureProperty p,
                     double v)
{
    (void)context; (void)capture; (void)p; (void)v;
    return true;
}

static bool fake_grab(void *context, void *capture)
{
    FakeCapture *fake = capture;
    (void)context;
    sleep_ms(10);
    if (fake->remaining == 0)
        return false;
    if (fake->remaining > 0)
        --fake->remaining;
    return true;
}

static bool fake_retrieve(void *context, void *capture, VmFrameView *frame,
                          char *error, size_t capacity)
{
    FakeCapture *fake = capture;
    static atomic_int counter;
    (void)context; (void)error; (void)capacity;
    memset(fake->pixels, fake->value, sizeof(fake->pixels));
    fake->pixels[sizeof(fake->pixels) - 1] = (unsigned char)atomic_fetch_add(&counter, 1);
    frame->data = fake->pixels;
    frame->width = W;
    frame->height = H;
    frame->channels = 3;
    frame->stride = W * 3;
    return true;
}

static bool fake_read(void *context, void *capture, VmFrameView *frame,
                      char *error, size_t capacity)
{
    return fake_grab(context, capture) &&
           fake_retrieve(context, capture, frame, error, capacity);
}

static void fake_release(void *context, void *capture)
{
    (void)context;
    if (capture != NULL)
        atomic_fetch_sub(&live_captures, 1);
    free(capture);
}

static VmCaptureBackend fake_backend(void)
{
    VmCaptureBackend backend;
    memset(&backend, 0, sizeof(backend));
    backend.open = fake_open;
    backend.is_opened = fake_is_opened;
    backend.set_property = fake_set;
    backend.get_property = fake_get;
    backend.grab = fake_grab;
    backend.retrieve = fake_retrieve;
    backend.read = fake_read;
    backend.release = fake_release;
    return backend;
}

static VmSessionSource source(const char *label, const char *path, bool sdi)
{
    VmSessionSource s;
    memset(&s, 0, sizeof(s));
    snprintf(s.label, sizeof(s.label), "%s", label);
    snprintf(s.path, sizeof(s.path), "%s", path);
    s.kind = VM_SOURCE_PATH;
    s.is_sdi = sdi;
    return s;
}

/* Wait until a frame from `index` whose first byte equals `value` arrives. */
static bool wait_for_frame(VideoSession *session, int index, int value,
                           double timeout)
{
    double deadline = now_sec() + timeout;
    while (now_sec() < deadline)
    {
        VmSharedFrame *frame = video_session_acquire_frame(session);
        bool match = frame != NULL && frame->source_index == index &&
                     frame->data[0] == value && frame->data[3] == 0xFF;
        vm_shared_frame_unref(frame);
        if (match)
            return true;
        sleep_ms(10);
    }
    return false;
}

static void init_session(VideoSession *session, const VmSessionSource *sources,
                         size_t count, bool auto_fallback)
{
    VmCaptureBackend backend = fake_backend();
    VmSessionOptions options;
    char error[256];
    video_session_options_init(&options);
    options.open_timeout_sec = 0.3;
    options.frame_timeout_sec = 0.3;
    options.retry_interval_sec = 0.4;
    options.auto_fallback = auto_fallback;
    CHECK(video_session_init(session, &backend, &options, error, sizeof(error)));
    CHECK(video_session_set_sources(session, sources, count));
}

static atomic_bool stress_stop;

static void *stress_reader(void *context)
{
    VideoSession *session = context;
    while (!atomic_load(&stress_stop))
    {
        VmSessionStatus status;
        VmSharedFrame *frame = video_session_acquire_frame(session);
        if (frame != NULL)
        {
            /* Immutable copy: every byte but the counter equals byte 0. */
            if (frame->data[W * 4 + 1] != frame->data[0])
                ++failures;
            vm_shared_frame_unref(frame);
        }
        video_session_get_status(session, &status);
    }
    return NULL;
}

int main(void)
{
    VideoSession session;
    VmSessionStatus status;
    VmSharedFrame *held;
    const VmSessionSource sources[] = {
        source("A", "ok:10", false),
        source("B", "ok:200", false),
        source("BROKEN", "fail", false),
        source("HUNG", "hang:1500", false),
        source("STALL", "stall:15:77", false),
        source("SDI", "stall:15:99", true),
    };
    double t0;

    /* Start, stream, switch. */
    init_session(&session, sources, 6, false);
    CHECK(video_session_start(&session, 0, NULL, 0));
    CHECK(wait_for_frame(&session, 0, 10, 2.0));
    video_session_get_status(&session, &status);
    CHECK(status.state == VM_SESSION_STREAMING);
    CHECK(status.active_index == 0 && status.width == W && status.height == H);
    CHECK(video_session_select(&session, 1));
    CHECK(wait_for_frame(&session, 1, 200, 2.0));
    CHECK(!video_session_select(&session, 99));

    /* Frame ownership: a held frame survives later frames. */
    held = video_session_acquire_frame(&session);
    CHECK(held != NULL);
    sleep_ms(100);
    CHECK(held != NULL && held->data[0] == 200);

    /* Open failure -> retry wait, no stale frame from the previous source. */
    CHECK(video_session_select(&session, 2));
    sleep_ms(200);
    video_session_get_status(&session, &status);
    CHECK(status.open_failures >= 1);
    CHECK(status.state == VM_SESSION_RETRY_WAIT || status.state == VM_SESSION_OPENING);
    {
        VmSharedFrame *frame = video_session_acquire_frame(&session);
        CHECK(frame == NULL);
        vm_shared_frame_unref(frame);
    }

    /* Hung open: switching away is not blocked by the stuck attempt. */
    CHECK(video_session_select(&session, 3));
    sleep_ms(150);
    video_session_get_status(&session, &status);
    CHECK(status.state == VM_SESSION_OPENING);
    t0 = now_sec();
    CHECK(video_session_select(&session, 0));
    CHECK(wait_for_frame(&session, 0, 10, 2.0));
    CHECK(now_sec() - t0 < 1.0);

    /* Stall on a plain source -> stream failure, frames resume after backoff. */
    CHECK(video_session_select(&session, 4));
    CHECK(wait_for_frame(&session, 4, 77, 2.0));
    t0 = now_sec();
    while (now_sec() - t0 < 2.0)
    {
        video_session_get_status(&session, &status);
        if (status.stream_failures >= 1)
            break;
        sleep_ms(10);
    }
    CHECK(status.stream_failures >= 1);
    CHECK(wait_for_frame(&session, 4, 77, 3.0)); /* reopened after 0.4 s */

    /* SDI loses its stream -> reinitialised without the long backoff. */
    CHECK(video_session_select(&session, 5));
    CHECK(wait_for_frame(&session, 5, 99, 2.0));
    video_session_get_status(&session, &status);
    {
        unsigned int before = status.open_attempts;
        t0 = now_sec();
        while (now_sec() - t0 < 3.0)
        {
            video_session_get_status(&session, &status);
            if (status.open_attempts > before && status.state == VM_SESSION_STREAMING)
                break;
            sleep_ms(10);
        }
        CHECK(status.open_attempts > before);
        CHECK(strstr(status.message, "SDI") != NULL || status.state == VM_SESSION_STREAMING);
    }

    /* Concurrent readers while sources switch rapidly. */
    {
        pthread_t readers[4];
        atomic_store(&stress_stop, false);
        for (int i = 0; i < 4; ++i)
            CHECK(pthread_create(&readers[i], NULL, stress_reader, &session) == 0);
        for (int i = 0; i < 40; ++i)
        {
            CHECK(video_session_select(&session, i % 2));
            sleep_ms(25);
        }
        atomic_store(&stress_stop, true);
        for (int i = 0; i < 4; ++i)
            pthread_join(readers[i], NULL);
    }
    video_session_destroy(&session);
    /* The held frame outlives the session. */
    CHECK(held->data[0] == 200 && held->width == W);
    vm_shared_frame_unref(held);
    CHECK(atomic_load(&live_captures) == 0);

    /* Auto fallback rotates away from a stalled non-RTSP, non-SDI source. */
    {
        const VmSessionSource rotation[] = {
            source("STALL", "stall:5:50", false),
            source("GOOD", "ok:60", false),
        };
        init_session(&session, rotation, 2, true);
        CHECK(video_session_start(&session, 0, NULL, 0));
        CHECK(wait_for_frame(&session, 1, 60, 3.0));
        video_session_get_status(&session, &status);
        CHECK(status.requested_index == 1);
        video_session_destroy(&session);
    }

    /* Repeated startup/shutdown. */
    for (int i = 0; i < 25; ++i)
    {
        init_session(&session, sources, 2, false);
        CHECK(video_session_start(&session, i % 2, NULL, 0));
        if (i % 5 == 0)
            CHECK(wait_for_frame(&session, i % 2, i % 2 ? 200 : 10, 2.0));
        video_session_destroy(&session);
    }
    CHECK(atomic_load(&live_captures) == 0);

    /* Start with no selection and an empty list. */
    init_session(&session, NULL, 0, true);
    CHECK(video_session_start(&session, 3, NULL, 0));
    sleep_ms(150);
    video_session_get_status(&session, &status);
    CHECK(status.state == VM_SESSION_IDLE && status.active_index == -1);
    video_session_destroy(&session);

    if (failures == 0)
        printf("test_video_session: PASS\n");
    return failures == 0 ? 0 : 1;
}
