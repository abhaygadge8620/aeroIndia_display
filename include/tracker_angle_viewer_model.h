#ifndef MAIN_DISPLAY_TRACKER_ANGLE_VIEWER_MODEL_H
#define MAIN_DISPLAY_TRACKER_ANGLE_VIEWER_MODEL_H

#include <stdbool.h>

#include <stddef.h>

#include <stdlib.h>

#include <string.h>

#include <math.h>

typedef struct
{
    double timestamp_s;
    double value_deg;
} AngleSample;

typedef struct
{
    double history_seconds;
    AngleSample *items;
    size_t count;
    size_t capacity;
} AngleHistoryBuffer;

typedef struct
{
    AngleHistoryBuffer tracker_pan;
    AngleHistoryBuffer tracker_tilt;
    AngleHistoryBuffer drive_pan;
    AngleHistoryBuffer drive_tilt;
} TrackerAngleStore;

#ifdef __cplusplus
extern "C"
#endif
bool angle_history_buffer_init(AngleHistoryBuffer *buffer,
                               double history_seconds);

#ifdef __cplusplus
extern "C"
#endif
bool angle_history_buffer_init_default(AngleHistoryBuffer *buffer);

#ifdef __cplusplus
extern "C"
#endif
void angle_history_buffer_trim(AngleHistoryBuffer *buffer, double now_s);

#ifdef __cplusplus
extern "C"
#endif
bool angle_history_buffer_append(AngleHistoryBuffer *buffer,
                                double timestamp_s,
                                double value_deg);

#ifdef __cplusplus
extern "C"
#endif
bool angle_history_buffer_latest(const AngleHistoryBuffer *buffer,
                                AngleSample *sample);

#ifdef __cplusplus
extern "C"
#endif
size_t angle_history_buffer_length(const AngleHistoryBuffer *buffer);

#ifdef __cplusplus
extern "C"
#endif
bool angle_history_buffer_copy_samples(const AngleHistoryBuffer *buffer,
                                       AngleSample *output,
                                       size_t output_capacity,
                                       size_t *sample_count);

#ifdef __cplusplus
extern "C"
#endif
void angle_history_buffer_clear(AngleHistoryBuffer *buffer);

#ifdef __cplusplus
extern "C"
#endif
void angle_history_buffer_destroy(AngleHistoryBuffer *buffer);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_angle_store_init(TrackerAngleStore *store,
                              double history_seconds);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_angle_store_init_default(TrackerAngleStore *store);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_angle_store_append_tracker(TrackerAngleStore *store,
                                        double timestamp_s,
                                        double pan_deg,
                                        double tilt_deg);

#ifdef __cplusplus
extern "C"
#endif
bool tracker_angle_store_append_drive(TrackerAngleStore *store,
                                      double timestamp_s,
                                      double pan_deg,
                                      double tilt_deg);

#ifdef __cplusplus
extern "C"
#endif
void tracker_angle_store_trim(TrackerAngleStore *store, double now_s);

#ifdef __cplusplus
extern "C"
#endif
AngleHistoryBuffer *tracker_angle_store_series(TrackerAngleStore *store,
                                               size_t index);

#ifdef __cplusplus
extern "C"
#endif
void tracker_angle_store_clear(TrackerAngleStore *store);

#ifdef __cplusplus
extern "C"
#endif
void tracker_angle_store_destroy(TrackerAngleStore *store);

#endif
