#ifndef MAIN_DISPLAY_MISSILE_MANAGER_H
#define MAIN_DISPLAY_MISSILE_MANAGER_H

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <time.h>

#include <opencv2/core/core_c.h>

#include <opencv2/imgproc/imgproc_c.h>

#define MISSILE_MANAGER_COUNT 4

#define MISSILE_MANAGER_STATE_COUNT 6

typedef struct MissileManager {
    int missile_states[MISSILE_MANAGER_COUNT];
    int led_total;
    int led_active;
    double led_last_update;
    bool led_running;
    double led_step_interval;
    bool led_enabled;
    bool led_off;
} MissileManager;

#ifdef __cplusplus
extern "C"
#endif
void missile_manager_init(MissileManager *manager,
                          const int *initial_states,
                          size_t initial_state_count,
                          int led_total,
                          double led_update_interval,
                          bool led_enabled);

#ifdef __cplusplus
extern "C"
#endif
void missile_manager_init_defaults(MissileManager *manager);

#ifdef __cplusplus
extern "C"
#endif
void missile_manager_start_led_countdown(MissileManager *manager);

#ifdef __cplusplus
extern "C"
#endif
void missile_manager_stop_led_countdown(MissileManager *manager);

#ifdef __cplusplus
extern "C"
#endif
void missile_manager_hide_led_bar(MissileManager *manager);

#ifdef __cplusplus
extern "C"
#endif
void missile_manager_set_missile_state(MissileManager *manager,
                                       int missile_index,
                                       int state_code);

#ifdef __cplusplus
extern "C"
#endif
void missile_manager_draw_led_bar(MissileManager *manager,
                                  IplImage *frame,
                                  bool has_x,
                                  int x,
                                  bool has_y,
                                  int y);

#ifdef __cplusplus
extern "C"
#endif
void missile_manager_draw_missiles(MissileManager *manager, IplImage *frame);

#endif
