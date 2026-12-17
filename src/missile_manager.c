#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "missile_manager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include <opencv2/core/core_c.h>
#include <opencv2/imgproc/imgproc_c.h>

#define MISSILE_MANAGER_COUNT 4
#define MISSILE_MANAGER_STATE_COUNT 6

static const double missile_state_color_values[MISSILE_MANAGER_STATE_COUNT][3] = {
    { 255.0, 255.0, 255.0 },
    { 255.0, 0.0, 0.0 },
    { 0.0, 165.0, 255.0 },
    { 0.0, 255.0, 0.0 },
    { 0.0, 0.0, 0.0 },
    { 0.0, 0.0, 255.0 }
};

static const char *const missile_state_labels[MISSILE_MANAGER_STATE_COUNT] = {
    "AVAIL",
    "SEL",
    "ACT",
    "LOCK",
    "FIRED",
    "MISFIRE"
};

static double missile_manager_wall_time(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0) {
        return (double)time(NULL);
    }
    return (double)now.tv_sec + (double)now.tv_nsec / 1000000000.0;
}

static int missile_manager_clamp_state_count(size_t state_count)
{
    return state_count < MISSILE_MANAGER_COUNT
        ? (int)state_count
        : MISSILE_MANAGER_COUNT;
}

void missile_manager_init(MissileManager *manager,
                          const int *initial_states,
                          size_t initial_state_count,
                          int led_total,
                          double led_update_interval,
                          bool led_enabled)
{
    int index;
    int count;

    if (manager == NULL) {
        return;
    }

    manager->missile_states[0] = 0;
    manager->missile_states[1] = 0;
    manager->missile_states[2] = 0;
    manager->missile_states[3] = 0;
    manager->led_total = led_total < 0 ? 0 : led_total;
    manager->led_active = manager->led_total;
    manager->led_last_update = missile_manager_wall_time();
    manager->led_running = false;
    manager->led_step_interval = !(led_update_interval >= 1e-3)
        ? 1e-3
        : led_update_interval;
    manager->led_enabled = led_enabled;
    manager->led_off = !led_enabled;

    if (initial_states == NULL) {
        return;
    }
    count = missile_manager_clamp_state_count(initial_state_count);
    for (index = 0; index < count; ++index) {
        int state = initial_states[index];
        if (state >= 0 && state <= 5) {
            manager->missile_states[index] = state;
        } else {
            (void)printf(
                "[WARNING] Ignoring invalid missile state %d for index %d\n",
                state,
                index);
        }
    }
}

void missile_manager_init_defaults(MissileManager *manager)
{
    static const int default_states[] = { 0, 1, 2, 5 };
    missile_manager_init(manager, default_states, 4U, 30, 1.0, true);
}

void missile_manager_start_led_countdown(MissileManager *manager)
{
    if (manager == NULL || !manager->led_enabled) {
        return;
    }
    manager->led_active = manager->led_total;
    manager->led_last_update = missile_manager_wall_time();
    manager->led_running = true;
    manager->led_off = false;
}

void missile_manager_stop_led_countdown(MissileManager *manager)
{
    if (manager != NULL) {
        manager->led_running = false;
    }
}

void missile_manager_hide_led_bar(MissileManager *manager)
{
    if (manager != NULL) {
        manager->led_off = true;
    }
}

void missile_manager_set_missile_state(MissileManager *manager,
                                       int missile_index,
                                       int state_code)
{
    if (manager == NULL) {
        return;
    }
    if (missile_index >= 0 && missile_index < MISSILE_MANAGER_COUNT &&
        state_code >= 0 && state_code <= 5) {
        manager->missile_states[missile_index] = state_code;
    } else {
        (void)printf(
            "[WARNING] Invalid missile index %d or state code %d\n",
            missile_index,
            state_code);
    }
}

void missile_manager_draw_led_bar(MissileManager *manager,
                                  IplImage *frame,
                                  bool has_x,
                                  int x,
                                  bool has_y,
                                  int y)
{
    int bar_x;
    int bar_y;
    int index;
    int height;
    double elapsed;

    if (manager == NULL || frame == NULL ||
        manager->led_off || !manager->led_enabled ||
        manager->led_total <= 0) {
        return;
    }

    height = frame->height;
    elapsed = missile_manager_wall_time() - manager->led_last_update;
    if (manager->led_running && elapsed >= manager->led_step_interval) {
        manager->led_active = manager->led_active > 0
            ? manager->led_active - 1
            : 0;
        manager->led_last_update = missile_manager_wall_time();
    }

    bar_x = has_x ? x : 22;
    bar_y = has_y ? y : height - 50;
    for (index = 0; index < manager->led_total; ++index) {
        int led_x = bar_x + index * (7 + 3);
        CvScalar color;

        if (index < 10) {
            color = cvScalar(0, 0, 255, 0);
        } else if (index < 20) {
            color = cvScalar(0, 165, 255, 0);
        } else {
            color = cvScalar(0, 255, 0, 0);
        }

        if (index >= manager->led_active) {
            color = cvScalar(40, 40, 40, 0);
        }

        cvRectangle(frame,
                    cvPoint(led_x, bar_y),
                    cvPoint(led_x + 7, bar_y + 20),
                    color,
                    -1,
                    8,
                    0);
        cvRectangle(frame,
                    cvPoint(led_x, bar_y),
                    cvPoint(led_x + 7, bar_y + 20),
                    cvScalar(50, 50, 50, 0),
                    1,
                    8,
                    0);
    }
}

void missile_manager_draw_missiles(MissileManager *manager, IplImage *frame)
{
    int height;
    int index;
    int center_y;
    bool blink;
    CvFont font;

    if (manager == NULL || frame == NULL) {
        return;
    }

    height = frame->height;
    center_y = height - 100;
    blink = ((int64_t)(missile_manager_wall_time() * 2.0) % 2) == 0;
    cvInitFont(&font,
               CV_FONT_HERSHEY_SIMPLEX,
               0.5,
               0.5,
               0.0,
               1,
               CV_AA);

    for (index = 0; index < MISSILE_MANAGER_COUNT; ++index) {
        int center_x = 50 + index * 80;
        int state = manager->missile_states[index];
        CvScalar olive_green = cvScalar(34, 139, 34, 0);
        CvScalar color;
        CvPoint left_fin[3];
        CvPoint right_fin[3];
        CvPoint *left_contours[1];
        CvPoint *right_contours[1];
        int contour_sizes[1] = { 3 };
        char missile_id[16];
        CvSize text_size;
        int baseline;
        int text_x;
        int text_y;
        int written;

        if (state < 0 || state >= MISSILE_MANAGER_STATE_COUNT) {
            continue;
        }
        color = cvScalar(missile_state_color_values[state][0],
                         missile_state_color_values[state][1],
                         missile_state_color_values[state][2],
                         0.0);

        cvCircle(frame,
                 cvPoint(center_x, center_y),
                 20,
                 olive_green,
                 2,
                 8,
                 0);

        if ((state == 2 || state == 5) && !blink) {
            color = cvScalar(0, 0, 0, 0);
        }
        cvCircle(frame,
                 cvPoint(center_x, center_y),
                 14,
                 color,
                 -1,
                 8,
                 0);

        left_fin[0] = cvPoint(center_x - 20, center_y);
        left_fin[1] = cvPoint(center_x - 20 - 10, center_y - 10);
        left_fin[2] = cvPoint(center_x - 20 - 10, center_y + 10);
        left_contours[0] = left_fin;
        cvFillPoly(frame, left_contours, contour_sizes, 1, olive_green, 8, 0);

        right_fin[0] = cvPoint(center_x + 20, center_y);
        right_fin[1] = cvPoint(center_x + 20 + 10, center_y - 10);
        right_fin[2] = cvPoint(center_x + 20 + 10, center_y + 10);
        right_contours[0] = right_fin;
        cvFillPoly(frame, right_contours, contour_sizes, 1, olive_green, 8, 0);

        cvGetTextSize(missile_state_labels[state],
                      &font,
                      &text_size,
                      &baseline);
        (void)baseline;
        text_x = center_x - text_size.width / 2;
        text_y = center_y + 20 + 20;
        cvPutText(frame,
                  missile_state_labels[state],
                  cvPoint(text_x, text_y),
                  &font,
                  color);

        written = snprintf(missile_id, sizeof(missile_id), "M%d", index + 1);
        if (written < 0 || (size_t)written >= sizeof(missile_id)) {
            continue;
        }
        cvGetTextSize(missile_id, &font, &text_size, &baseline);
        text_x = center_x - text_size.width / 2;
        text_y = center_y - 20 - 10;
        cvPutText(frame,
                  missile_id,
                  cvPoint(text_x, text_y),
                  &font,
                  cvScalar(255, 255, 255, 0));
    }
}
