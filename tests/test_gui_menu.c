/* In-frame menu (port of modules/context_menu.py): geometry and click
 * behaviour.  A 1728x1080 window maps 1:1 onto Python frame pixels. */
#include "../src/gui_internal.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

#define W 1728
#define H 1080

/* Python geometry at frame 1728x1080: button (1674,1026)-(1718,1070); root
 * column x 1538..1718 from y 846 in 36 px rows; submenu x 1010..1530. */
static bool click(App *app, double x, double y) { return gtk_context_menu_canvas_click(app, x, y, W, H); }
static double root_row(int index) { return 846 + 36 * index + 18; }

static void pixel(cairo_surface_t *surface, int x, int y, int *r, int *g, int *b)
{
    cairo_surface_flush(surface);
    const unsigned char *p = cairo_image_surface_get_data(surface) +
        (size_t)y * (size_t)cairo_image_surface_get_stride(surface) + (size_t)x * 4U;
    *b = p[0]; *g = p[1]; *r = p[2];
}

int main(void)
{
    AppConfig config = app_config_init();
    App app;
    memset(&app, 0, sizeof(app));
    app.config = &config;
    app.canvas_menu = true;
    app.grid = HUD_GRID_BLANK;
    app.selected_source = 0;
    app.source_count = 3;
    snprintf(app.source_labels[0], VM_NAME_CAPACITY, "SDI");
    snprintf(app.source_labels[1], VM_NAME_CAPACITY, "RTSP:DAY");
    snprintf(app.source_labels[2], VM_NAME_CAPACITY, "Camera /dev/video2");
    app.source_local[2] = true;

    /* Clicks outside a closed menu are not consumed. */
    CHECK(!click(&app, 400, 400));
    /* MENU button (bottom-right) opens on Tracking, like show_menu(). */
    CHECK(click(&app, 1696, 1048));
    CHECK(app.canvas_visible && app.canvas_root == CANVAS_MENU_TRACKING);

    /* Tracking items are shown but unavailable: no action, menu stays open.
     * Tracking submenu: 30 + 3*32 = 126 px, so y 900..1026. */
    CHECK(click(&app, 1100, 900 + 30 + 16));
    CHECK(app.canvas_visible && app.canvas_root == CANVAS_MENU_TRACKING);

    /* Root rows switch the submenu. */
    CHECK(click(&app, 1600, root_row(1)));
    CHECK(app.canvas_visible && app.canvas_root == CANVAS_MENU_GRID_SELECT);
    /* Grid submenu: 6 rows, bottom-aligned with the button top (y 804..1026),
     * left of the root column. Third row is "Both". */
    CHECK(click(&app, 1100, 804 + 30 + 2 * 32 + 16));
    CHECK(!app.canvas_visible && app.grid == HUD_GRID_BOTH);

    /* Overlays: 9 rows (y 708..1026); row 4 is "ADSB Boxes" (display state only). */
    CHECK(click(&app, 1696, 1048));
    CHECK(click(&app, 1600, root_row(2)));
    bool before = app.overlay_enabled[3];
    CHECK(click(&app, 1100, 708 + 30 + 3 * 32 + 16));
    CHECK(!app.canvas_visible && app.overlay_enabled[3] != before);

    /* Video Source: configured header + 2 rows, local header + 1 row.
     * Height 30 + 3*32 + 2*24 = 174, so y 852..1026. */
    CHECK(click(&app, 1696, 1048));
    CHECK(click(&app, 1600, root_row(3)));
    CHECK(click(&app, 1100, 852 + 30 + 24 + 32 + 16));          /* RTSP:DAY */
    CHECK(!app.canvas_visible && app.selected_source == 1);
    CHECK(click(&app, 1696, 1048));
    CHECK(click(&app, 1600, root_row(3)));
    CHECK(click(&app, 1100, 852 + 30 + 24 + 2 * 32 + 24 + 16)); /* local camera */
    CHECK(app.selected_source == 2);
    /* A click on the blank section header is not an item: it closes the menu. */
    CHECK(click(&app, 1696, 1048));
    CHECK(click(&app, 1600, root_row(3)));
    CHECK(click(&app, 1100, 852 + 30 + 10));
    CHECK(!app.canvas_visible && app.selected_source == 2);

    /* Quit: Cancel closes without quitting. */
    CHECK(click(&app, 1696, 1048));
    CHECK(click(&app, 1600, root_row(4)));
    CHECK(app.canvas_root == CANVAS_MENU_QUIT);
    CHECK(click(&app, 1100, 1026 - 94 + 30 + 16));
    CHECK(!app.canvas_visible);

    /* Clicking elsewhere closes an open menu (and consumes the click). */
    CHECK(click(&app, 1696, 1048));
    CHECK(click(&app, 300, 300));
    CHECK(!app.canvas_visible);
    /* MENU toggles closed again. */
    gtk_context_menu_canvas_toggle(&app);
    CHECK(app.canvas_visible);
    CHECK(click(&app, 1696, 1048));
    CHECK(!app.canvas_visible);
    CHECK(gtk_context_menu_canvas_open(&app, "video source") && app.canvas_root == CANVAS_MENU_VIDEO_SOURCE);
    CHECK(!gtk_context_menu_canvas_open(&app, "Diagnostics"));

    /* Rendering: highlighted root row and selected item use Python's active fill
     * (34,38,40 BGR); panels use (14,12,10 BGR). */
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
    cairo_t *cr = cairo_create(surface);
    int r, g, b;
    gtk_context_menu_canvas_open(&app, "Grid Select");
    gtk_context_menu_canvas_draw(&app, cr, W, H);
    CHECK(cairo_status(cr) == CAIRO_STATUS_SUCCESS);
    pixel(surface, 1710, (int)root_row(1) + 14, &r, &g, &b);     /* active root row */
    CHECK(r == 40 && g == 38 && b == 34);
    pixel(surface, 1510, 804 + 30 + 2 * 32 + 28, &r, &g, &b);    /* "Both" selected */
    CHECK(r == 40 && g == 38 && b == 34);
    pixel(surface, 1510, 804 + 30 + 28, &r, &g, &b);             /* plain row */
    CHECK(r == 10 && g == 12 && b == 14);
    /* Scaled window keeps the same proportions (2560x1600 -> x1.4815). */
    cairo_surface_t *big = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 2560, 1600);
    cairo_t *bcr = cairo_create(big);
    gtk_context_menu_canvas_draw(&app, bcr, 2560, 1600);
    CHECK(gtk_context_menu_canvas_click(&app, 1696 * 1.48148, 1048 * 1.48148, 2560, 1600));
    CHECK(!app.canvas_visible);
    cairo_destroy(bcr);
    cairo_surface_destroy(big);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);

    if (failures == 0)
        printf("test_gui_menu: PASS\n");
    return failures == 0 ? 0 : 1;
}
