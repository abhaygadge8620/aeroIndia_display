
#ifndef CAMERA_SELECTOR_H
#define CAMERA_SELECTOR_H

#include <stddef.h>

#define CAMERA_SELECTOR_MAX_DEVICES 10
#define CAMERA_SELECTOR_NAME_LENGTH 256

typedef struct
{
    int index;
    char name[CAMERA_SELECTOR_NAME_LENGTH];
} CameraInfo;

typedef struct
{
    int max_devices;
    int available_count;
    int selected_index;

    CameraInfo available_cams[CAMERA_SELECTOR_MAX_DEVICES];

    void *window_handle;
    void *capture_handle;

    int initialized;
} CameraSelector;

/*
 * Initializes the selector and scans for cameras.
 * Returns 1 on success, 0 on failure.
 */
#ifdef __cplusplus
extern "C" {
#endif

int camera_selector_init(
    CameraSelector *selector,
    int max_devices);

/*
 * Opens the selector window.
 * W = previous camera
 * S = next camera
 * ENTER = select camera
 * ESC = cancel
 *
 * Returns:
 *   1  selected successfully
 *   0  cancelled
 *  -1  failure
 */
int camera_selector_select(
    CameraSelector *selector);

/* Releases camera and window resources. */
void camera_selector_release(
    CameraSelector *selector);

#ifdef __cplusplus
}
#endif

#endif
