
/*
 * camera_selector.c
 *
 * Native C camera selector based on the supplied camera_selector.py
 * and camera_selector.h.
 *
 * Uses the legacy OpenCV C API.
 *
 * IMPORTANT:
 * - Does not require Python or C++.
 * - Camera enumeration uses index scanning because the Python
 *   cv2_enumerate_cameras library has no direct equivalent in
 *   the legacy OpenCV C API.
 * - Uses the available Linux capture backend through OpenCV.
 */

#include "camera_selector.h"

#include <stdio.h>
#include <string.h>

#include <opencv2/core/core_c.h>
#include <opencv2/imgproc/imgproc_c.h>
#include <opencv2/highgui/highgui_c.h>
#include <opencv2/videoio/videoio_c.h>

#define SELECTOR_WIDTH          900
#define SELECTOR_HEIGHT         500
#define SELECTOR_PREVIEW_HEIGHT 400
#define SELECTOR_TEXT_START_Y   50
#define SELECTOR_TEXT_STEP      40
#define SELECTOR_PREVIEW_MARGIN 20

#define KEY_ESCAPE 27
#define KEY_ENTER_CR 13
#define KEY_ENTER_LF 10

static const char WINDOW_NAME[] = "Select Camera";

/*
 * Releases the currently open camera.
 */
static void release_capture(CameraSelector *selector)
{
    CvCapture *capture;

    if (selector == NULL || selector->capture_handle == NULL)
    {
        return;
    }

    capture = (CvCapture *)selector->capture_handle;
    cvReleaseCapture(&capture);

    selector->capture_handle = NULL;
}

/*
 * Releases a temporary camera capture used during scanning.
 */
static void release_probe(CvCapture **capture)
{
    if (capture != NULL && *capture != NULL)
    {
        cvReleaseCapture(capture);
    }
}

/*
 * Scans camera indices and removes duplicate camera names.
 *
 * Since the legacy C API does not supply camera names, names are
 * generated as "Camera N". This differs from enumerate_cameras()
 * in the original Python implementation.
 */
static void scan_cameras(CameraSelector *selector)
{
    int device_index;

    if (selector == NULL)
    {
        return;
    }

    release_capture(selector);

    selector->available_count = 0;

    memset(
        selector->available_cams,
        0,
        sizeof(selector->available_cams)
    );

    for (device_index = 0;
         device_index < selector->max_devices &&
         selector->available_count < CAMERA_SELECTOR_MAX_DEVICES;
         ++device_index)
    {
        CvCapture *probe;
        CameraInfo candidate;
        int duplicate;
        int i;

        probe = cvCreateCameraCapture(device_index);

        if (probe == NULL)
        {
            continue;
        }

        /*
         * Reject devices that cannot produce a frame.
         */
        if (cvQueryFrame(probe) == NULL)
        {
            release_probe(&probe);
            continue;
        }

        candidate.index = device_index;

        (void)snprintf(
            candidate.name,
            sizeof(candidate.name),
            "Camera %d",
            device_index
        );

        duplicate = 0;

        for (i = 0; i < selector->available_count; ++i)
        {
            if (strcmp(
                    selector->available_cams[i].name,
                    candidate.name
                ) == 0)
            {
                duplicate = 1;
                break;
            }
        }

        release_probe(&probe);

        if (!duplicate)
        {
            selector->available_cams[
                selector->available_count
            ] = candidate;

            selector->available_count++;
        }
    }
}

/*
 * Opens the camera at the supplied list position.
 *
 * The list position and the physical device index are different
 * concepts and must not be used interchangeably.
 */
static int open_camera_at_position(
    CameraSelector *selector,
    int list_position)
{
    CvCapture *capture;
    int device_index;

    if (selector == NULL ||
        list_position < 0 ||
        list_position >= selector->available_count)
    {
        return 0;
    }

    release_capture(selector);

    device_index = selector->available_cams[list_position].index;

    capture = cvCreateCameraCapture(device_index);

    if (capture == NULL)
    {
        (void)fprintf(
            stderr,
            "Warning: Could not open camera %s.\n",
            selector->available_cams[list_position].name
        );

        return 0;
    }

    selector->capture_handle = capture;

    return 1;
}

/*
 * Draws the camera list and preview.
 */
static int draw_osd(
    CameraSelector *selector,
    int selected_position)
{
    IplImage *canvas;
    CvFont selected_font;
    CvFont normal_font;
    int i;

    canvas = cvCreateImage(
        cvSize(SELECTOR_WIDTH, SELECTOR_HEIGHT),
        IPL_DEPTH_8U,
        3
    );

    if (canvas == NULL)
    {
        return 0;
    }

    cvSet(canvas, cvScalarAll(255.0), NULL);

    cvInitFont(
        &selected_font,
        CV_FONT_HERSHEY_SIMPLEX,
        0.8,
        0.8,
        0.0,
        2,
        8
    );

    cvInitFont(
        &normal_font,
        CV_FONT_HERSHEY_SIMPLEX,
        0.8,
        0.8,
        0.0,
        1,
        8
    );

    for (i = 0; i < selector->available_count; ++i)
    {
        char text[CAMERA_SELECTOR_NAME_LENGTH + 4];
        CvPoint origin;
        CvScalar color;
        CvFont *font;

        origin.x = (i == selected_position) ? 50 : 70;
        origin.y = SELECTOR_TEXT_START_Y + i * SELECTOR_TEXT_STEP;

        if (i == selected_position)
        {
            (void)snprintf(
                text,
                sizeof(text),
                "> %s",
                selector->available_cams[i].name
            );

            color = cvScalar(0, 255, 0, 0);
            font = &selected_font;
        }
        else
        {
            (void)snprintf(
                text,
                sizeof(text),
                "%s",
                selector->available_cams[i].name
            );

            color = cvScalarAll(0);
            font = &normal_font;
        }

        cvPutText(canvas, text, origin, font, color);
    }

    /*
     * Draw the latest camera frame.
     */
    if (selector->capture_handle != NULL)
    {
        CvCapture *capture;
        IplImage *frame;

        capture = (CvCapture *)selector->capture_handle;
        frame = cvQueryFrame(capture);

        if (frame != NULL)
        {
            double source_width;
            double source_height;

            source_width = cvGetCaptureProperty(
                capture,
                CV_CAP_PROP_FRAME_WIDTH
            );

            source_height = cvGetCaptureProperty(
                capture,
                CV_CAP_PROP_FRAME_HEIGHT
            );

            if (source_width > 0.0 && source_height > 0.0)
            {
                double aspect_ratio;
                int preview_width;
                int preview_height;
                int x_offset;
                int y_offset;

                aspect_ratio = source_width / source_height;
                preview_height = SELECTOR_PREVIEW_HEIGHT;
                preview_width = (int)(
                    preview_height * aspect_ratio
                );

                x_offset = SELECTOR_WIDTH -
                           preview_width -
                           SELECTOR_PREVIEW_MARGIN;

                y_offset = (SELECTOR_HEIGHT -
                            preview_height) / 2;

                /*
                 * Never write outside the destination canvas.
                 */
                if (preview_width > 0 &&
                    preview_width <= SELECTOR_WIDTH &&
                    x_offset >= 0 &&
                    y_offset >= 0 &&
                    y_offset + preview_height <= SELECTOR_HEIGHT)
                {
                    IplImage *preview;

                    preview = cvCreateImage(
                        cvSize(preview_width, preview_height),
                        IPL_DEPTH_8U,
                        3
                    );

                    if (preview != NULL)
                    {
                        cvResize(frame, preview, CV_INTER_LINEAR);

                        cvSetImageROI(
                            canvas,
                            cvRect(
                                x_offset,
                                y_offset,
                                preview_width,
                                preview_height
                            )
                        );

                        cvCopy(preview, canvas, NULL);
                        cvResetImageROI(canvas);

                        cvReleaseImage(&preview);
                    }
                }
            }
        }
    }

    cvShowImage(WINDOW_NAME, canvas);
    cvReleaseImage(&canvas);

    return 1;
}

/*
 * Initializes the selector and scans for cameras.
 *
 * Returns 1 on success, 0 on failure.
 */
int camera_selector_init(
    CameraSelector *selector,
    int max_devices)
{
    if (selector == NULL || max_devices <= 0)
    {
        return 0;
    }

    memset(selector, 0, sizeof(*selector));

    if (max_devices > CAMERA_SELECTOR_MAX_DEVICES)
    {
        max_devices = CAMERA_SELECTOR_MAX_DEVICES;
    }

    selector->max_devices = max_devices;
    selector->selected_index = -1;
    selector->capture_handle = NULL;
    selector->window_handle = NULL;
    selector->initialized = 1;

    scan_cameras(selector);

    return 1;
}

/*
 * Opens the selection window.
 *
 * Returns:
 *   1  camera selected
 *   0  cancelled
 *  -1  failure
 *
 * On success:
 *   selector->capture_handle remains open.
 *   selector->selected_index contains the physical device index.
 *
 * The selected camera's information remains in available_cams.
 */
int camera_selector_select(CameraSelector *selector)
{
    int selected_position;
    int key;

    if (selector == NULL || selector->initialized == 0)
    {
        return -1;
    }

    scan_cameras(selector);

    if (selector->available_count <= 0)
    {
        (void)fprintf(stderr, "No camera devices found.\n");
        return -1;
    }

    selected_position = 0;

    cvNamedWindow(WINDOW_NAME, CV_WINDOW_NORMAL);

    /*
     * A non-NULL marker indicates that this module owns an
     * active selector window. It is not a native window handle.
     */
    selector->window_handle = selector;

    if (!open_camera_at_position(selector, selected_position))
    {
        cvDestroyWindow(WINDOW_NAME);
        selector->window_handle = NULL;
        return -1;
    }

    for (;;)
    {
        if (!draw_osd(selector, selected_position))
        {
            release_capture(selector);
            cvDestroyWindow(WINDOW_NAME);
            selector->window_handle = NULL;
            return -1;
        }

        key = cvWaitKey(1) & 0xFF;

        if (key == KEY_ESCAPE)
        {
            release_capture(selector);

            cvDestroyWindow(WINDOW_NAME);
            selector->window_handle = NULL;
            selector->selected_index = -1;

            return 0;
        }

        if (key == 'w' || key == 'W')
        {
            selected_position =
                (selected_position - 1 +
                 selector->available_count) %
                selector->available_count;

            if (!open_camera_at_position(
                    selector,
                    selected_position))
            {
                (void)fprintf(
                    stderr,
                    "Warning: Could not open selected camera.\n"
                );
            }
        }
        else if (key == 's' || key == 'S')
        {
            selected_position =
                (selected_position + 1) %
                selector->available_count;

            if (!open_camera_at_position(
                    selector,
                    selected_position))
            {
                (void)fprintf(
                    stderr,
                    "Warning: Could not open selected camera.\n"
                );
            }
        }
        else if (key == KEY_ENTER_CR || key == KEY_ENTER_LF)
        {
            if (selector->capture_handle == NULL)
            {
                continue;
            }

            /*
             * Preserve the selected physical device index.
             * Do not confuse it with the list position.
             */
            selector->selected_index =
                selector->available_cams[selected_position].index;

            /*
             * Close the selector window, but keep the selected
             * camera open for the caller.
             */
            cvDestroyWindow(WINDOW_NAME);
            selector->window_handle = NULL;

            return 1;
        }
    }
}

/*
 * Releases camera and selector resources.
 */
void camera_selector_release(CameraSelector *selector)
{
    if (selector == NULL)
    {
        return;
    }

    release_capture(selector);

    if (selector->window_handle != NULL)
    {
        cvDestroyWindow(WINDOW_NAME);
        selector->window_handle = NULL;
    }

    selector->available_count = 0;
    selector->selected_index = -1;
    selector->max_devices = 0;
    selector->initialized = 0;

    memset(
        selector->available_cams,
        0,
        sizeof(selector->available_cams)
    );
}
