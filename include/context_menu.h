#ifndef MAIN_DISPLAY_GTK_CONTEXT_MENU_H
#define MAIN_DISPLAY_GTK_CONTEXT_MENU_H
#include "gui.h"
#include "hud.h"
#include <gtk/gtk.h>
GtkWidget *gtk_context_menu_create(GuiApp *app);
void gtk_context_menu_fit(GuiApp *app);
void gtk_context_menu_popup(GtkButton *button, gpointer data);
gboolean gtk_context_menu_position(GtkOverlay *overlay, GtkWidget *child,
                                    GdkRectangle *allocation, gpointer data);
/* Live-service additions (no-ops without services). */
void gtk_context_menu_refresh_sources(GuiApp *app);
void gtk_context_menu_set_diagnostics_view(GuiApp *app, HudDiagnosticsView view);

/* In-frame menu, a port of modules/context_menu.py: MENU button at the
 * bottom-right of the frame, root column above it, submenu to its left.
 * Coordinates are window pixels; layout scales with the HUD artboard. */
typedef enum {
    CANVAS_MENU_TRACKING, CANVAS_MENU_GRID_SELECT, CANVAS_MENU_OVERLAYS,
    CANVAS_MENU_VIDEO_SOURCE, CANVAS_MENU_QUIT, CANVAS_MENU_ROOT_COUNT
} CanvasMenuRoot;
void gtk_context_menu_canvas_draw(GuiApp *app, cairo_t *cr, int width, int height);
/* Left-button release.  Returns true when the menu consumed the click. */
bool gtk_context_menu_canvas_click(GuiApp *app, double x, double y, int width, int height);
void gtk_context_menu_canvas_toggle(GuiApp *app);
void gtk_context_menu_canvas_hide(GuiApp *app);
/* Opens the menu on the root whose label matches (case-insensitive). */
bool gtk_context_menu_canvas_open(GuiApp *app, const char *root_label);
#endif
