/* video_manager_detach_capture (port of FreshFrame.detach_capture): the handle
 * is handed over without being closed, the reader stops using it, and
 * video_manager_release only closes a handle the manager still owns. */
#include "video_manager.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

typedef struct
{
    unsigned char pixels[4 * 4 * 3];
    int reads;          /* updated only under the manager's capture lock */
    int releases;
} FakeCapture;

static FakeCapture fake;

static bool fake_open(void *context, VmSourceKind kind, const char *path, int index,
                      int backend, double open_timeout, double read_timeout,
                      bool low_latency, const char *transport, const char *options,
                      void **capture, char *error, size_t error_capacity)
{
    (void)context; (void)kind; (void)path; (void)index; (void)backend;
    (void)open_timeout; (void)read_timeout; (void)low_latency; (void)transport;
    (void)options; (void)error; (void)error_capacity;
    *capture = &fake;
    return true;
}

static bool fake_is_opened(void *context, void *capture)
{
    (void)context;
    return capture == &fake;
}

static double fake_get_property(void *context, void *capture, VmCaptureProperty property)
{
    (void)context; (void)capture;
    return property == VM_PROP_FRAME_WIDTH || property == VM_PROP_FRAME_HEIGHT ? 4.0 : 0.0;
}

static bool fake_grab(void *context, void *capture)
{
    (void)context;
    return capture == &fake;
}

static bool fake_read(void *context, void *capture, VmFrameView *frame,
                      char *error, size_t error_capacity)
{
    FakeCapture *cap = (FakeCapture *)capture;
    struct timespec pause = {0, 2000000L};
    (void)context; (void)error; (void)error_capacity;
    nanosleep(&pause, NULL);
    ++cap->reads;
    cap->pixels[0] = (unsigned char)cap->reads;
    frame->data = cap->pixels;
    frame->width = 4;
    frame->height = 4;
    frame->channels = 3;
    frame->stride = 12;
    return true;
}

static void fake_release(void *context, void *capture)
{
    (void)context;
    ++((FakeCapture *)capture)->releases;
}

static VmCaptureBackend fake_backend(void)
{
    VmCaptureBackend backend;
    memset(&backend, 0, sizeof(backend));
    backend.open = fake_open;
    backend.is_opened = fake_is_opened;
    backend.get_property = fake_get_property;
    backend.grab = fake_grab;
    backend.retrieve = fake_read;
    backend.read = fake_read;
    backend.release = fake_release;
    return backend;
}

static bool open_manager(VideoManager *manager, bool threaded)
{
    VmCaptureBackend backend = fake_backend();
    char error[VM_ERROR_CAPACITY] = "";
    memset(&fake, 0, sizeof(fake));
    return video_manager_init(manager, &backend, VM_SOURCE_PATH, "fake.avi", 0,
                              false, 0, "Fake", false, "udp", false, 1, 0, threaded,
                              true, 1.0, 1.0, 0.0, 0, 0, "", false,
                              error, sizeof(error));
}

int main(void)
{
    VideoManager manager;
    VmFrameResult frame;
    VmCaptureBackend backend;
    struct timespec pause = {0, 50000000L};

    /* Threaded: detach after frames arrive; reader stops, handle stays open. */
    CHECK(open_manager(&manager, true));
    memset(&frame, 0, sizeof(frame));
    CHECK(video_manager_read_frame(&manager, &frame));
    video_frame_result_destroy(&frame);
    backend = manager.backend;
    void *detached = video_manager_detach_capture(&manager);
    CHECK(detached == &fake);
    CHECK(fake.releases == 0);
    nanosleep(&pause, NULL);
    int reads_after_detach = fake.reads;
    nanosleep(&pause, NULL);
    CHECK(fake.reads == reads_after_detach);          /* reader no longer reads */
    CHECK(video_manager_detach_capture(&manager) == NULL);
    video_manager_release(&manager);
    CHECK(fake.releases == 0);                         /* release leaves it open */
    video_manager_release_detached_capture(&backend, detached);
    CHECK(fake.releases == 1);

    /* Unthreaded: reads fail after detach with the Python message. */
    CHECK(open_manager(&manager, false));
    memset(&frame, 0, sizeof(frame));
    CHECK(video_manager_read_frame(&manager, &frame));
    video_frame_result_destroy(&frame);
    backend = manager.backend;
    detached = video_manager_detach_capture(&manager);
    CHECK(detached == &fake && fake.releases == 0);
    CHECK(!video_manager_read_frame(&manager, &frame));
    CHECK(strcmp(video_manager_last_error(&manager), "Video source has been released.") == 0);
    video_manager_release(&manager);
    CHECK(fake.releases == 0);
    video_manager_release_detached_capture(&backend, detached);
    CHECK(fake.releases == 1);

    /* Without detaching, release closes the handle exactly once. */
    CHECK(open_manager(&manager, true));
    video_manager_release(&manager);
    CHECK(fake.releases == 1);

    /* NULL safety. */
    CHECK(video_manager_detach_capture(NULL) == NULL);
    video_manager_release_detached_capture(NULL, &fake);
    video_manager_release_detached_capture(&backend, NULL);
    CHECK(fake.releases == 1);

    if (failures == 0)
        printf("test_video_detach: PASS\n");
    return failures == 0 ? 0 : 1;
}
