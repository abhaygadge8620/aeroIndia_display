/* video_sources: configured loading, metadata/validation, local merge and the
 * local-probe target fix (a /dev/videoN path keeps its path with a backend). */
#include "video_sources.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

static VideoSource make(const char *label, const char *path)
{
    VideoSource source;
    memset(&source, 0, sizeof(source));
    snprintf(source.label, sizeof(source.label), "%s", label);
    snprintf(source.origin, sizeof(source.origin), "configured");
    CHECK(video_sources_normalize_config_target(path, &source.target));
    return source;
}

/* Fake backend: /dev/video0 and /dev/video3 exist, both named cameras. */
static bool fake_enumerate(void *context, VideoCameraInfo *cameras, size_t capacity,
                           size_t *count, char *error, size_t error_capacity)
{
    (void)context; (void)error; (void)error_capacity;
    *count = 0;
    if (capacity < 2)
        return false;
    snprintf(cameras[0].name, sizeof(cameras[0].name), "Integrated Webcam");
    cameras[0].index = 0;
    cameras[0].has_backend = true;
    cameras[0].backend = VIDEO_SOURCES_BACKEND_V4L2;
    snprintf(cameras[1].name, sizeof(cameras[1].name), "Lenovo FHD Webcam");
    cameras[1].index = 3;
    cameras[1].has_backend = true;
    cameras[1].backend = VIDEO_SOURCES_BACKEND_V4L2;
    *count = 2;
    return true;
}

static int probes;
static VideoSourceProbeStatus fake_probe(void *context, VideoSourceTargetKind kind,
    const char *path, int index, int backend, const char *backend_name, double timeout,
    int *width, int *height, char *error, size_t error_capacity)
{
    (void)context; (void)index; (void)backend_name; (void)timeout; (void)error;
    (void)error_capacity;
    ++probes;
    if (kind == VIDEO_SOURCE_TARGET_PATH && strcmp(path, "/dev/video3") == 0 &&
        backend == VIDEO_SOURCES_BACKEND_V4L2)
    {
        *width = 1920;
        *height = 1080;
        return VIDEO_SOURCE_PROBE_FOUND;
    }
    return VIDEO_SOURCE_PROBE_UNAVAILABLE;
}

int main(void)
{
    VideoSourceMetadata metadata;
    char error[256];

    /* Classification and SDI rule. */
    VideoSource sdi = make("SDI", "/dev/video1");
    CHECK(video_sources_describe(&sdi, &metadata));
    CHECK(metadata.kind == VIDEO_SOURCE_KIND_V4L2_DEVICE && metadata.is_sdi);
    CHECK(metadata.has_device_index && metadata.device_index == 1);
    CHECK(video_sources_validate(&sdi, error, sizeof(error)));

    VideoSource rtsp = make("RTSP:DAY", "rtsp://admin:secret@10.0.0.5:554/day1");
    CHECK(video_sources_describe(&rtsp, &metadata));
    CHECK(metadata.kind == VIDEO_SOURCE_KIND_RTSP && !metadata.is_sdi);
    CHECK(strstr(metadata.display_target, "secret") == NULL);
    CHECK(strstr(metadata.display_target, "10.0.0.5:554/day1") != NULL);
    CHECK(video_sources_validate(&rtsp, error, sizeof(error)));

    VideoSource bad_url = make("RTSP:BAD", "rtsp:///nohost");
    CHECK(!video_sources_validate(&bad_url, error, sizeof(error)));
    CHECK(strstr(error, "host") != NULL);
    VideoSource index = make("Cam", "2");
    CHECK(video_sources_describe(&index, &metadata));
    CHECK(metadata.kind == VIDEO_SOURCE_KIND_CAMERA_INDEX && metadata.device_index == 2);
    VideoSource pipeline = make("Pattern", "videotestsrc ! videoconvert ! appsink");
    CHECK(video_sources_describe(&pipeline, &metadata));
    CHECK(metadata.kind == VIDEO_SOURCE_KIND_PIPELINE);
    VideoSource network = make("Net", "tcp://127.0.0.1:5600");
    CHECK(video_sources_describe(&network, &metadata));
    CHECK(metadata.kind == VIDEO_SOURCE_KIND_NETWORK);
    VideoSource label_sdi = make("sdi:main", "rtsp://10.0.0.1/x");
    CHECK(video_sources_describe(&label_sdi, &metadata) && metadata.is_sdi);
    VideoSource empty_label = make("", "/dev/video0");
    CHECK(!video_sources_validate(&empty_label, error, sizeof(error)));
    CHECK(strcmp(video_sources_kind_name(VIDEO_SOURCE_KIND_RTSP), "RTSP") == 0);

    /* Named enumeration: only the matching device is probed, and the result
     * keeps its /dev path together with the V4L2 backend. */
    {
        VideoSourcesBackend backend = {0};
        VideoSource found[8];
        size_t count = 0;
        backend.enumerate_cameras = fake_enumerate;
        backend.probe_camera = fake_probe;
        probes = 0;
        CHECK(video_sources_scan_local(&backend, 20, -1, "lenovo fhd", 0.5, found, 8, &count,
                                       error, sizeof(error)));
        CHECK(count == 1);
        CHECK(probes == 1);
        CHECK(found[0].target.kind == VIDEO_SOURCE_TARGET_PATH);
        CHECK(strcmp(found[0].target.path, "/dev/video3") == 0);
        CHECK(found[0].target.backend == VIDEO_SOURCES_BACKEND_V4L2);
        CHECK(strcmp(found[0].origin, "local") == 0);
        CHECK(strstr(found[0].label, "1920x1080") != NULL);

        /* Merge: a configured /dev/video3 hides the duplicate local camera. */
        VideoSource configured[2] = {make("SDI", "/dev/video3"), make("RTSP", "rtsp://h/x")};
        VideoSource merged[8];
        size_t merged_count = 0;
        CHECK(video_sources_merge_local(configured, 2, found, count, merged, 8, &merged_count,
                                        error, sizeof(error)));
        CHECK(merged_count == 2);
        VideoSource other = make("SDI", "/dev/video7");
        CHECK(video_sources_merge_local(&other, 1, found, count, merged, 8, &merged_count,
                                        error, sizeof(error)));
        CHECK(merged_count == 2 && strcmp(merged[1].origin, "local") == 0);

        /* Internal default resolves to the first local source. */
        VideoSourcesSettings settings;
        memset(&settings, 0, sizeof(settings));
        snprintf(settings.default_source, sizeof(settings.default_source), "internal");
        CHECK(video_sources_default_prefers_internal(&settings));
        CHECK(video_sources_resolve_default_index(merged, merged_count, &other, 1, &settings,
                                                  NULL, NULL) == 1);
    }
    if (failures == 0)
        printf("test_video_sources: PASS\n");
    return failures == 0 ? 0 : 1;
}
