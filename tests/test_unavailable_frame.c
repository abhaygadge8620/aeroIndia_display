/* main_build_video_unavailable_frame(): background, title/detail text,
 * clipping and the tiny-frame (background-only) case. */
#include "main.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

static const unsigned char *px(const MainBgrImage *f, int x, int y)
{
    return f->pixels + (size_t)y * f->stride + (size_t)x * 3U;
}

static int count_colour(const MainBgrImage *f, unsigned char b, unsigned char g, unsigned char r)
{
    int n = 0;
    for (int y = 0; y < f->height; ++y)
        for (int x = 0; x < f->width; ++x)
        {
            const unsigned char *p = px(f, x, y);
            if (p[0] == b && p[1] == g && p[2] == r)
                ++n;
        }
    return n;
}

int main(void)
{
    MainBgrImage frame;
    const char *details[] = {"Current source: SDI", NULL, "", "Retry in: 9.0s"};

    /* Tiny frame: text cannot fit, so the frame stays background-only. */
    CHECK(main_build_video_unavailable_frame(2, 1, "title", NULL, 0, NULL, &frame));
    CHECK(px(&frame, 0, 0)[0] == 24 && px(&frame, 0, 0)[1] == 18 && px(&frame, 0, 0)[2] == 18);
    main_free_video_unavailable_frame(&frame);

    /* No text: plain fill everywhere. */
    CHECK(main_build_video_unavailable_frame(320, 180, NULL, NULL, 0, NULL, &frame));
    CHECK(count_colour(&frame, 24, 18, 18) == 320 * 180);
    main_free_video_unavailable_frame(&frame);

    /* Title + details on the plain fill (1080 rows -> title scale 8). */
    CHECK(main_build_video_unavailable_frame(1920, 1080, "VIDEO UNAVAILABLE",
                                             details, 4, NULL, &frame));
    int white = count_colour(&frame, 255, 255, 255);
    int grey = count_colour(&frame, 200, 206, 206);
    CHECK(white > 0 && grey > 0);
    CHECK(white % 64 == 0);                     /* whole 8x8 title cells */
    CHECK(px(&frame, 0, 0)[0] == 24);           /* corners untouched */
    CHECK(px(&frame, 1919, 1079)[2] == 18);
    {
        /* Title is centred; its first glyph ('V') starts at a lit cell in
         * column 0 of the glyph, rows 0..4 (0x1F). */
        int title_w = ((int)strlen("VIDEO UNAVAILABLE") * 6 - 1) * 8;
        int x0 = (1920 - title_w) / 2;
        bool found = false;
        for (int y = 0; y < 1080 && !found; ++y)
        {
            const unsigned char *p = px(&frame, x0, y);
            found = p[0] == 255 && p[1] == 255 && p[2] == 255;
        }
        CHECK(found);
        const unsigned char *left = px(&frame, x0 - 1, 540);  /* backing, not text */
        CHECK(left[0] < 24 && left[2] < 18);
    }
    main_free_video_unavailable_frame(&frame);

    /* Over a background image: text drawn after the image is composited. */
    unsigned char bg_pixels[4 * 4 * 3];
    memset(bg_pixels, 100, sizeof(bg_pixels));
    MainBgrImageView background = {0, 4, 4, 3, 12, bg_pixels};
    CHECK(main_build_video_unavailable_frame(640, 360, "NO VIDEO", NULL, 0,
                                             &background, &frame));
    CHECK(count_colour(&frame, 255, 255, 255) > 0);
    /* The 4x4 image scales to 360x360 at x 140..500; (150,10) is image,
     * outside the text backing; (10,10) is letterbox. */
    CHECK(px(&frame, 150, 10)[0] == 100);
    CHECK(px(&frame, 10, 10)[0] == 0);
    main_free_video_unavailable_frame(&frame);

    /* Very long line on a narrow frame: shrinks to scale 1 and clips safely. */
    char long_line[400];
    memset(long_line, 'W', sizeof(long_line) - 1);
    long_line[sizeof(long_line) - 1] = '\0';
    const char *long_details[] = {long_line};
    CHECK(main_build_video_unavailable_frame(200, 120, "T", long_details, 1, NULL, &frame));
    CHECK(count_colour(&frame, 200, 206, 206) > 0);
    main_free_video_unavailable_frame(&frame);

    /* Non-ASCII bytes render as '?', never out of bounds. */
    const char utf8[] = "Kamera \xC3\xBC\x01";
    CHECK(main_build_video_unavailable_frame(400, 200, utf8, NULL, 0, NULL, &frame));
    main_free_video_unavailable_frame(&frame);

    if (failures == 0)
        printf("test_unavailable_frame: PASS\n");
    return failures == 0 ? 0 : 1;
}
