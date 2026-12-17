
#include "tracker_angle_viewer_model.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static double angle_history_duration(double history_seconds)
{
    if (isnan(history_seconds) || history_seconds < 1.0)
        return 1.0;
    return history_seconds;
}

bool angle_history_buffer_init(AngleHistoryBuffer *buffer,
                               double history_seconds)
{
    if (buffer == NULL)
        return false;

    buffer->history_seconds = angle_history_duration(history_seconds);
    buffer->items = NULL;
    buffer->count = 0;
    buffer->capacity = 0;
    return true;
}

bool angle_history_buffer_init_default(AngleHistoryBuffer *buffer)
{
    return angle_history_buffer_init(buffer, 30.0);
}

void angle_history_buffer_trim(AngleHistoryBuffer *buffer, double now_s)
{
    size_t removed = 0;
    double cutoff_s;

    if (buffer == NULL)
        return;

    cutoff_s = now_s - buffer->history_seconds;
    while (removed < buffer->count &&
           buffer->items[removed].timestamp_s < cutoff_s)
        ++removed;

    if (removed != 0)
    {
        size_t remaining = buffer->count - removed;
        memmove(buffer->items, buffer->items + removed,
                remaining * sizeof(*buffer->items));
        buffer->count = remaining;
    }
}

static bool angle_history_buffer_reserve(AngleHistoryBuffer *buffer,
                                         size_t required)
{
    size_t new_capacity;
    AngleSample *new_items;

    if (buffer->capacity >= required)
        return true;

    new_capacity = buffer->capacity == 0 ? 8 : buffer->capacity;
    while (new_capacity < required)
    {
        if (new_capacity > (size_t)-1 / 2)
        {
            new_capacity = required;
            break;
        }
        new_capacity *= 2;
    }

    if (new_capacity > (size_t)-1 / sizeof(*buffer->items))
        return false;

    new_items = (AngleSample *)realloc(
        buffer->items, new_capacity * sizeof(*buffer->items));
    if (new_items == NULL)
        return false;

    buffer->items = new_items;
    buffer->capacity = new_capacity;
    return true;
}

bool angle_history_buffer_append(AngleHistoryBuffer *buffer,
                                double timestamp_s,
                                double value_deg)
{
    if (buffer == NULL || buffer->count == (size_t)-1 ||
        !angle_history_buffer_reserve(buffer, buffer->count + 1))
        return false;

    buffer->items[buffer->count++] =
        (AngleSample){timestamp_s, value_deg};
    angle_history_buffer_trim(buffer, timestamp_s);
    return true;
}

bool angle_history_buffer_latest(const AngleHistoryBuffer *buffer,
                                AngleSample *sample)
{
    if (buffer == NULL || sample == NULL || buffer->count == 0)
        return false;
    *sample = buffer->items[buffer->count - 1];
    return true;
}

size_t angle_history_buffer_length(const AngleHistoryBuffer *buffer)
{
    return buffer == NULL ? 0 : buffer->count;
}

bool angle_history_buffer_copy_samples(const AngleHistoryBuffer *buffer,
                                       AngleSample *output,
                                       size_t output_capacity,
                                       size_t *sample_count)
{
    if (buffer == NULL || sample_count == NULL)
        return false;

    *sample_count = buffer->count;
    if (output_capacity < buffer->count ||
        (buffer->count != 0 && output == NULL))
        return false;
    if (buffer->count != 0)
        memcpy(output, buffer->items, buffer->count * sizeof(*output));
    return true;
}

void angle_history_buffer_clear(AngleHistoryBuffer *buffer)
{
    if (buffer != NULL)
        buffer->count = 0;
}

void angle_history_buffer_destroy(AngleHistoryBuffer *buffer)
{
    if (buffer == NULL)
        return;
    free(buffer->items);
    buffer->items = NULL;
    buffer->count = 0;
    buffer->capacity = 0;
}

bool tracker_angle_store_init(TrackerAngleStore *store,
                              double history_seconds)
{
    double duration;

    if (store == NULL)
        return false;

    duration = angle_history_duration(history_seconds);
    memset(store, 0, sizeof(*store));
    store->tracker_pan.history_seconds = duration;
    store->tracker_tilt.history_seconds = duration;
    store->drive_pan.history_seconds = duration;
    store->drive_tilt.history_seconds = duration;
    return true;
}

bool tracker_angle_store_init_default(TrackerAngleStore *store)
{
    return tracker_angle_store_init(store, 30.0);
}

bool tracker_angle_store_append_tracker(TrackerAngleStore *store,
                                        double timestamp_s,
                                        double pan_deg,
                                        double tilt_deg)
{
    if (store == NULL)
        return false;

    if (!angle_history_buffer_append(&store->tracker_pan, timestamp_s,
                                     pan_deg))
        return false;
    return angle_history_buffer_append(&store->tracker_tilt, timestamp_s,
                                       tilt_deg);
}

bool tracker_angle_store_append_drive(TrackerAngleStore *store,
                                      double timestamp_s,
                                      double pan_deg,
                                      double tilt_deg)
{
    if (store == NULL)
        return false;

    if (!angle_history_buffer_append(&store->drive_pan, timestamp_s,
                                     pan_deg))
        return false;
    return angle_history_buffer_append(&store->drive_tilt, timestamp_s,
                                       tilt_deg);
}

void tracker_angle_store_trim(TrackerAngleStore *store, double now_s)
{
    if (store == NULL)
        return;

    angle_history_buffer_trim(&store->tracker_pan, now_s);
    angle_history_buffer_trim(&store->tracker_tilt, now_s);
    angle_history_buffer_trim(&store->drive_pan, now_s);
    angle_history_buffer_trim(&store->drive_tilt, now_s);
}

AngleHistoryBuffer *tracker_angle_store_series(TrackerAngleStore *store,
                                               size_t index)
{
    if (store == NULL)
        return NULL;

    switch (index)
    {
    case 0:
        return &store->tracker_pan;
    case 1:
        return &store->tracker_tilt;
    case 2:
        return &store->drive_pan;
    case 3:
        return &store->drive_tilt;
    default:
        return NULL;
    }
}

void tracker_angle_store_clear(TrackerAngleStore *store)
{
    if (store == NULL)
        return;

    angle_history_buffer_clear(&store->tracker_pan);
    angle_history_buffer_clear(&store->tracker_tilt);
    angle_history_buffer_clear(&store->drive_pan);
    angle_history_buffer_clear(&store->drive_tilt);
}

void tracker_angle_store_destroy(TrackerAngleStore *store)
{
    if (store == NULL)
        return;

    angle_history_buffer_destroy(&store->tracker_pan);
    angle_history_buffer_destroy(&store->tracker_tilt);
    angle_history_buffer_destroy(&store->drive_pan);
    angle_history_buffer_destroy(&store->drive_tilt);
}