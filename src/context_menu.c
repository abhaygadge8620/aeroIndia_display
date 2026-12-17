#include "gui_internal.h"
#include <math.h>

static void grid_selected(GtkMenuItem *item, gpointer data) {
    App *app = data;
    gui_select_grid(app, (HudGridMode)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "grid")));
    gtk_widget_queue_draw(app->drawing);
}
static void quit_selected(GtkMenuItem *item, gpointer data) {
    (void)item;
    App *app = data;
    gtk_widget_destroy(app->window);
}
static const char *overlay_names[] = {
    "Artificial Horizon", "Star Field", "PPI Overlay", "ADSB Boxes", "Radar Boxes",
    "Article M1", "Article M2", "Article M3", "Article M4"
};
static void overlay_selected(GtkMenuItem *item, gpointer data) {
    App *app = data;
    int index = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "overlay"));
    app->overlay_enabled[index] = !app->overlay_enabled[index];
    char *label = g_strdup_printf("%s: %s", overlay_names[index], app->overlay_enabled[index] ? "ON" : "OFF");
    gtk_menu_item_set_label(item, label);
    g_free(label);
}
static void source_selected(GtkMenuItem *item, gpointer data) {
    App *app = data;
    app->selected_source = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "source"));
    /* Non-blocking: the video worker opens the source asynchronously. */
    if (app->services)
        main_services_select_video_source(app->services, app->selected_source);
}
/* Tracking > Slew to Point / Track Remote / Drop Active Track. */
static void tracking_action(App *app, int action) {
    if (action == 0) gui_tracking_request_slew_point(app);
    else if (action == 1) gui_tracking_request_remote(app);
    else gui_tracking_request_drop(app);
    if (app->drawing) gtk_widget_queue_draw(app->drawing);
}
static void tracking_selected(GtkMenuItem *item, gpointer data) {
    tracking_action(data, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "track")));
}
static void diagnostics_selected(GtkMenuItem *item, gpointer data) {
    App *app = data;
    gtk_context_menu_set_diagnostics_view(app,
        (HudDiagnosticsView)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "diag")));
}
static void cancel_quit(GtkMenuItem *item, gpointer data) {
    (void)item;
    App *app = data;
    gtk_menu_popdown(GTK_MENU(app->menu));
}
static void update_selection(GtkWidget *menu, gpointer data) {
    App *app = data;
    GList *children = gtk_container_get_children(GTK_CONTAINER(menu));
    for (GList *node = children; node; node = node->next) {
        GtkWidget *item = node->data;
        gpointer value;
        bool selected = false;
        if (g_object_get_data(G_OBJECT(item), "grid-choice")) {
            value = g_object_get_data(G_OBJECT(item), "grid");
            selected = GPOINTER_TO_INT(value) == (int)app->grid;
        } else if (g_object_get_data(G_OBJECT(item), "source-choice")) {
            value = g_object_get_data(G_OBJECT(item), "source");
            selected = GPOINTER_TO_INT(value) == app->selected_source;
        } else if (g_object_get_data(G_OBJECT(item), "diag-choice")) {
            value = g_object_get_data(G_OBJECT(item), "diag");
            selected = GPOINTER_TO_INT(value) == (int)app->diagnostics_view;
        }
        GtkStyleContext *style = gtk_widget_get_style_context(item);
        if (selected) gtk_style_context_add_class(style, "reference-selected");
        else gtk_style_context_remove_class(style, "reference-selected");
    }
    g_list_free(children);
}
static GtkWidget *reference_menu(bool submenu) {
    GtkWidget *menu = gtk_menu_new();
    gtk_menu_set_reserve_toggle_size(GTK_MENU(menu), FALSE);
    gtk_widget_set_direction(menu, GTK_TEXT_DIR_RTL);
    gtk_style_context_add_class(gtk_widget_get_style_context(menu),
        submenu ? "reference-submenu" : "reference-menu");
    /* Keep the preferred left side; slide or scroll inside monitor bounds. */
    g_object_set(menu, "anchor-hints", GDK_ANCHOR_SLIDE_X | GDK_ANCHOR_SLIDE_Y |
        GDK_ANCHOR_RESIZE_X | GDK_ANCHOR_RESIZE_Y,
        "rect-anchor-dx", submenu ? -12 : 0, NULL);
    return menu;
}
static GtkWidget *append_item(GtkWidget *menu, const char *label, GCallback callback, App *app) {
    GtkWidget *item = gtk_menu_item_new_with_label(label);
    gtk_widget_set_direction(item, GTK_TEXT_DIR_RTL);
    GtkWidget *text = gtk_bin_get_child(GTK_BIN(item));
    gtk_widget_set_direction(text, GTK_TEXT_DIR_LTR);
    gtk_label_set_xalign(GTK_LABEL(text), 0);
    gtk_label_set_ellipsize(GTK_LABEL(text), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(text), 42);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    if (callback) g_signal_connect(item, "activate", callback, app);
    return item;
}
static GtkWidget *append_submenu(GtkWidget *parent, const char *label, App *app) {
    GtkWidget *item = append_item(parent, label, NULL, app);
    GtkWidget *menu = reference_menu(true);
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(item), menu);
    GtkWidget *heading = append_item(menu, label, NULL, app);
    gtk_widget_set_sensitive(heading, FALSE);
    gtk_style_context_add_class(gtk_widget_get_style_context(heading), "submenu-heading");
    return menu;
}
static void append_source_item(App *app, const char *label, int index) {
    GtkWidget *item = append_item(app->sources_menu, label, G_CALLBACK(source_selected), app);
    g_object_set_data(G_OBJECT(item), "source-choice", GINT_TO_POINTER(1));
    g_object_set_data(G_OBJECT(item), "source", GINT_TO_POINTER(index));
    gtk_widget_set_tooltip_text(item, app->services
        ? "Switch the live video source (opens asynchronously)."
        : "Preview selection only; no video stream is opened.");
    gtk_widget_show(item);
}
/* Rebuild the source items when the service's list changes (e.g. local
 * cameras found after startup).  Deferred while the submenu is open. */
void gtk_context_menu_refresh_sources(App *app) {
    uint64_t generation = 0;
    if (!app->services) return;
    size_t count = main_services_video_sources(app->services, app->source_labels,
                                               VM_SESSION_MAX_SOURCES, &generation);
    if (generation == app->sources_generation && app->sources_generation != 0) return;
    /* In-frame menu cache (labels above, origins here). */
    app->source_count = count;
    for (size_t i = 0; i < count; ++i)
        app->source_local[i] = main_services_video_source_is_local(app->services, i);
    /* GTK popup items: rebuilt later if the submenu is open right now. */
    if (!app->sources_menu || gtk_widget_get_mapped(app->sources_menu)) return;
    app->sources_generation = generation;
    char (*labels)[VM_NAME_CAPACITY] = app->source_labels;
    GList *children = gtk_container_get_children(GTK_CONTAINER(app->sources_menu));
    for (GList *node = children; node; node = node->next)
        if (g_object_get_data(G_OBJECT(node->data), "source-choice"))
            gtk_widget_destroy(GTK_WIDGET(node->data));
    g_list_free(children);
    for (size_t i = 0; i < count; ++i)
        append_source_item(app, labels[i], (int)i);
}
void gtk_context_menu_set_diagnostics_view(App *app, HudDiagnosticsView view) {
    app->diagnostics_view = view < HUD_DIAG_VIEW_COUNT ? view : HUD_DIAG_VIEW_OFF;
    gtk_widget_queue_draw(app->drawing);
}
void gtk_context_menu_fit(App *app) {
    if (!app->css) return;
    GdkDisplay *display = gtk_widget_get_display(app->window);
    GdkWindow *window = gtk_widget_get_window(app->window);
    GdkMonitor *monitor = window ? gdk_display_get_monitor_at_window(display, window) : NULL;
    if (!monitor) monitor = gdk_display_get_primary_monitor(display);
    GdkRectangle area = {0, 0, app->config->window.frame_width, app->config->window.frame_height};
    if (monitor) gdk_monitor_get_workarea(monitor, &area);
    int main_width = MAX(72, MIN(240, area.width / 5));
    int submenu_width = MAX(90, MIN(680, area.width - main_width - 48));
    if (window && app->menu_button) {
        int x, y, origin_x, origin_y, minimum, natural;
        gtk_widget_get_preferred_width(app->menu, &minimum, &natural);
        if (gtk_widget_translate_coordinates(app->menu_button, app->window, 0, 0, &x, &y)) {
            gdk_window_get_origin(window, &origin_x, &origin_y);
            int left_space = origin_x + x - area.x - MAX(main_width, natural) - 104;
            submenu_width = MIN(submenu_width, MAX(90, left_space));
        }
    }
    int font_size = CLAMP(area.height / 55, 12, 18);
    int row_height = CLAMP(area.height / 22, 22, 42);
    char *css = g_strdup_printf(
        "#display-menu {background-image:none;background-color:#071219;color:#e6e8e6;"
        "border:1px solid #778387;border-radius:0;font-family:Inter;font-size:10px;padding:5px;}"
        ".reference-menu,.reference-submenu {background-color:#090d0e;border:1px solid #454b43;"
        "border-radius:0;padding:3px;box-shadow:none;}"
        ".reference-menu > menuitem {min-width:%dpx;} .reference-submenu > menuitem {min-width:%dpx;}"
        ".reference-menu menuitem,.reference-submenu menuitem {background-color:#090d0e;"
        "min-height:%dpx;padding:2px 8px;}"
        ".reference-menu label,.reference-submenu label {color:#c6cac4;font-family:Inter;font-size:%dpx;}"
        ".reference-menu menuitem:hover,.reference-submenu menuitem:hover,"
        ".reference-submenu menuitem.reference-selected {background-color:#282720;}"
        ".submenu-heading label {color:#959991;}"
        "menuitem:disabled label {color:#959991;}",
        main_width, submenu_width, row_height, font_size);
    gtk_css_provider_load_from_data(app->css, css, -1, NULL);
    g_free(css);
}
void gtk_context_menu_popup(GtkButton *button, gpointer data) {
    App *app = data;
    if (gtk_widget_get_mapped(app->menu)) {
        gtk_menu_popdown(GTK_MENU(app->menu));
        return;
    }
    gtk_context_menu_fit(app);
    GdkEvent *event = gtk_get_current_event();
    if (!event) {
        event = gdk_event_new(GDK_KEY_PRESS);
        event->key.window = g_object_ref(gtk_widget_get_window(GTK_WIDGET(button)));
        event->key.keyval = GDK_KEY_Menu;
        event->key.time = GDK_CURRENT_TIME;
        GdkSeat *seat = gdk_display_get_default_seat(gtk_widget_get_display(GTK_WIDGET(button)));
        if (seat) gdk_event_set_device(event, gdk_seat_get_keyboard(seat));
    }
    gtk_menu_popup_at_widget(GTK_MENU(app->menu), GTK_WIDGET(button),
        GDK_GRAVITY_NORTH_WEST, GDK_GRAVITY_SOUTH_EAST, event);
    if (event) gdk_event_free(event);
}
GtkWidget *gtk_context_menu_create(App *app) {
    GtkWidget *menu = reference_menu(false);
    GtkWidget *tracking = append_submenu(menu, "Tracking", app);
    const char *actions[] = {"Slew to Point", "Track Remote", "Drop Active Track"};
    for (unsigned i = 0; i < G_N_ELEMENTS(actions); ++i) {
        GtkWidget *item = append_item(tracking, actions[i],
                                      app->services ? G_CALLBACK(tracking_selected) : NULL, app);
        g_object_set_data(G_OBJECT(item), "track", GINT_TO_POINTER(i));
        if (!app->services) {
            gtk_widget_set_sensitive(item, FALSE);
            gtk_widget_set_tooltip_text(item, "Unavailable: no tracking backend is connected.");
        }
    }
    GtkWidget *grids = append_submenu(menu, "Grid Select", app);
    const char *names[] = {"Horizontal", "Vertical", "Both", "Crosshair", "CircleCrosshair", "Blank"};
    for (unsigned i = 0; i < G_N_ELEMENTS(names); ++i) {
        GtkWidget *item = append_item(grids, names[i], G_CALLBACK(grid_selected), app);
        g_object_set_data(G_OBJECT(item), "grid-choice", GINT_TO_POINTER(1));
        g_object_set_data(G_OBJECT(item), "grid", GINT_TO_POINTER(i));
    }
    g_signal_connect(grids, "show", G_CALLBACK(update_selection), app);
    GtkWidget *overlays = append_submenu(menu, "Overlays", app);
    for (unsigned i = 0; i < G_N_ELEMENTS(overlay_names); ++i) {
        char *label = g_strdup_printf("%s: %s", overlay_names[i], app->overlay_enabled[i] ? "ON" : "OFF");
        GtkWidget *item = append_item(overlays, label, G_CALLBACK(overlay_selected), app);
        g_free(label);
        g_object_set_data(G_OBJECT(item), "overlay", GINT_TO_POINTER(i));
        gtk_widget_set_tooltip_text(item, "Display-only menu state; no device or telemetry backend is connected.");
    }
    GtkWidget *sources = append_submenu(menu, "Video Source", app);
    app->sources_menu = sources;
    if (app->services) {
        gtk_context_menu_refresh_sources(app);
    } else {
        app->source_count = MIN(app->config->video.source_count, (size_t)VM_SESSION_MAX_SOURCES);
        for (size_t i = 0; i < app->source_count; ++i) {
            g_snprintf(app->source_labels[i], VM_NAME_CAPACITY, "%s",
                       app->config->video.source_labels[i]);
            app->source_local[i] = false;
            append_source_item(app, app->config->video.source_labels[i], (int)i);
        }
    }
    g_signal_connect(sources, "show", G_CALLBACK(update_selection), app);
    if (app->services) {
        /* Independent read-only views: one at a time, never over video. */
        GtkWidget *diagnostics = append_submenu(menu, "Diagnostics", app);
        app->diagnostics_menu = diagnostics;
        for (int view = 0; view < HUD_DIAG_VIEW_COUNT; ++view) {
            GtkWidget *item = append_item(diagnostics, hud_diagnostics_view_name((HudDiagnosticsView)view),
                                          G_CALLBACK(diagnostics_selected), app);
            g_object_set_data(G_OBJECT(item), "diag-choice", GINT_TO_POINTER(1));
            g_object_set_data(G_OBJECT(item), "diag", GINT_TO_POINTER(view));
            gtk_widget_set_tooltip_text(item, "Read-only diagnostic view (key D cycles).");
        }
        g_signal_connect(diagnostics, "show", G_CALLBACK(update_selection), app);
    }
    GtkWidget *quit = append_submenu(menu, "Quit", app);
    GList *children = gtk_container_get_children(GTK_CONTAINER(quit));
    gtk_menu_item_set_label(GTK_MENU_ITEM(children->data), "Confirm Quit");
    g_list_free(children);
    append_item(quit, "Cancel", G_CALLBACK(cancel_quit), app);
    append_item(quit, "Quit Application", G_CALLBACK(quit_selected), app);
    gtk_widget_show_all(menu);
    return menu;
}

/* ======================================================================
 * In-frame menu: port of modules/context_menu.py (ContextMenuManager).
 * All geometry is in Python frame pixels (1080 rows high) and mapped onto
 * the HUD artboard, so the menu keeps its proportions at any window size.
 * ====================================================================== */

enum {
    CM_BUTTON_SIZE = 44, CM_MARGIN = 10, CM_ROOT_WIDTH = 180, CM_ROOT_ROW = 36,
    CM_TITLE_H = 30, CM_HEADER_H = 24, CM_ROW_H = 32, CM_OVERLAY_COUNT = 9,
    CM_MAX_ITEMS = VM_SESSION_MAX_SOURCES + 16
};
#define CM_FRAME_HEIGHT 1080.0

typedef enum {
    CM_ITEM_VIDEO, CM_ITEM_GRID, CM_ITEM_OVERLAY, CM_ITEM_TRACK,
    CM_ITEM_QUIT_CANCEL, CM_ITEM_QUIT_CONFIRM
} CmItemKind;
typedef struct { double x1, y1, x2, y2; } CmRect;
typedef struct { CmItemKind kind; int value; CmRect rect; } CmItem;
typedef struct {
    double origin_x, origin_y, scale, frame_w, frame_h;
    CmRect button, root, rows[CANVAS_MENU_ROOT_COUNT], submenu;
    CmItem items[CM_MAX_ITEMS];
    size_t item_count;
} CmLayout;

static const char *cm_root_labels[CANVAS_MENU_ROOT_COUNT] = {
    "Tracking", "Grid Select", "Overlays", "Video Source", "Quit"
};
static const char *cm_titles[CANVAS_MENU_ROOT_COUNT] = {
    "Tracking", "Grid Select", "Overlays", "Video Source", "Confirm Quit"
};
static const char *cm_grid_names[] = {
    "Horizontal", "Vertical", "Both", "Crosshair", "CircleCrosshair", "Blank"
};
/* Python colours (BGR in the source) as RGB 0..1. */
static const double cm_panel_fill[3] = {10 / 255.0, 12 / 255.0, 14 / 255.0};
static const double cm_panel_border[3] = {42 / 255.0, 47 / 255.0, 44 / 255.0};
static const double cm_text[3] = {230 / 255.0, 232 / 255.0, 230 / 255.0};
static const double cm_text_secondary[3] = {168 / 255.0, 174 / 255.0, 170 / 255.0};
static const double cm_active_fill[3] = {40 / 255.0, 38 / 255.0, 34 / 255.0};

static bool cm_inside(const CmRect *r, double x, double y) {
    return x >= r->x1 && x <= r->x2 && y >= r->y1 && y <= r->y2;
}

/* Grid entries come from [window] graticule_modes, as in main.py. */
static int cm_grid_mode(const App *app, size_t index) {
    const char *name = app->config->window.graticule_modes[index];
    for (unsigned i = 0; i < G_N_ELEMENTS(cm_grid_names); ++i)
        if (g_ascii_strcasecmp(name, cm_grid_names[i]) == 0) return (int)i;
    return -1;
}

static void cm_add(CmLayout *layout, CmItemKind kind, int value, double x, double width, double *y) {
    if (layout->item_count >= CM_MAX_ITEMS) return;
    layout->items[layout->item_count++] = (CmItem){kind, value, {x + 6, *y, x + width - 6, *y + CM_ROW_H}};
    *y += CM_ROW_H;
}

static void cm_layout(const App *app, int width, int height, CmLayout *layout) {
    memset(layout, 0, sizeof(*layout));
    double art = fmax(1e-6, fmin(width / HUD_LOGICAL_WIDTH, height / HUD_LOGICAL_HEIGHT));
    layout->origin_x = (width - HUD_LOGICAL_WIDTH * art) / 2;
    layout->origin_y = (height - HUD_LOGICAL_HEIGHT * art) / 2;
    layout->scale = HUD_LOGICAL_HEIGHT * art / CM_FRAME_HEIGHT;
    layout->frame_w = HUD_LOGICAL_WIDTH * art / layout->scale;
    layout->frame_h = CM_FRAME_HEIGHT;
    const double fw = layout->frame_w, fh = layout->frame_h;

    /* menu_button_rect() / menu_anchor_for_frame() / _clamp_anchor() */
    double bx2 = fmax(CM_MARGIN + CM_BUTTON_SIZE, fw - CM_MARGIN);
    double by2 = fmax(CM_MARGIN + CM_BUTTON_SIZE, fh - CM_MARGIN);
    layout->button = (CmRect){bx2 - CM_BUTTON_SIZE, by2 - CM_BUTTON_SIZE, bx2, by2};
    double root_h = CM_ROOT_ROW * CANVAS_MENU_ROOT_COUNT;
    double ax = fmin(fmax(10, bx2 - CM_ROOT_WIDTH), fmax(10, fw - CM_ROOT_WIDTH - 10));
    double ay = fmin(fmax(10, layout->button.y1 - root_h), fmax(10, fh - root_h - 10));
    layout->root = (CmRect){ax, ay, fmin(fw - 10, ax + CM_ROOT_WIDTH), fmin(fh - 10, ay + root_h)};
    for (int i = 0; i < CANVAS_MENU_ROOT_COUNT; ++i)
        layout->rows[i] = (CmRect){ax, ay + i * CM_ROOT_ROW, layout->root.x2, ay + (i + 1) * CM_ROOT_ROW};

    /* _build_layout(): submenu size, then to the left when it cannot fit right. */
    double sub_w = fmin(520, fmax(260, floor(fw / 3)));
    size_t configured = 0, local = 0;
    for (size_t i = 0; i < app->source_count; ++i)
        app->source_local[i] ? ++local : ++configured;
    double sub_h = CM_TITLE_H;
    switch (app->canvas_root) {
    case CANVAS_MENU_VIDEO_SOURCE:
        sub_h += (double)(configured + local) * CM_ROW_H +
                 ((configured && local) ? 2 : (configured || local) ? 1 : 0) * CM_HEADER_H;
        break;
    case CANVAS_MENU_GRID_SELECT:
        sub_h += (double)app->config->window.graticule_mode_count * CM_ROW_H;
        break;
    case CANVAS_MENU_OVERLAYS: sub_h += CM_OVERLAY_COUNT * CM_ROW_H; break;
    case CANVAS_MENU_TRACKING: sub_h += 3 * CM_ROW_H; break;
    default: sub_h += 2 * CM_ROW_H; break;
    }
    double sx = layout->root.x2 + 8 + sub_w <= fw - 10 ? layout->root.x2 + 8 : fmax(10, ax - sub_w - 8);
    double sy = fmin(fmax(10, layout->button.y1 - sub_h), fh - sub_h - 10);
    layout->submenu = (CmRect){sx, sy, sx + sub_w, sy + sub_h};

    double y = sy + CM_TITLE_H;
    switch (app->canvas_root) {
    case CANVAS_MENU_VIDEO_SOURCE:
        for (int section = 0; section < 2; ++section) {   /* configured, then local */
            bool any = false;
            for (size_t i = 0; i < app->source_count; ++i)
                if (app->source_local[i] == (section == 1)) any = true;
            if (!any) continue;
            y += CM_HEADER_H;                               /* blank section header */
            for (size_t i = 0; i < app->source_count; ++i)
                if (app->source_local[i] == (section == 1))
                    cm_add(layout, CM_ITEM_VIDEO, (int)i, sx, sub_w, &y);
        }
        break;
    case CANVAS_MENU_GRID_SELECT:
        for (size_t i = 0; i < app->config->window.graticule_mode_count; ++i)
            cm_add(layout, CM_ITEM_GRID, (int)i, sx, sub_w, &y);
        break;
    case CANVAS_MENU_OVERLAYS:
        for (int i = 0; i < CM_OVERLAY_COUNT; ++i)
            cm_add(layout, CM_ITEM_OVERLAY, i, sx, sub_w, &y);
        break;
    case CANVAS_MENU_TRACKING:
        for (int i = 0; i < 3; ++i)
            cm_add(layout, CM_ITEM_TRACK, i, sx, sub_w, &y);
        break;
    default:
        cm_add(layout, CM_ITEM_QUIT_CANCEL, 0, sx, sub_w, &y);
        cm_add(layout, CM_ITEM_QUIT_CONFIRM, 0, sx, sub_w, &y);
        break;
    }
}

/* _draw_text_in_rect(): Inter Medium, ink box vertically centred. */
static void cm_draw_text(cairo_t *cr, const char *text, const CmRect *rect, double size,
                         const double color[3], double pad, bool center) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_from_string("Inter Medium");
    pango_font_description_set_weight(font, PANGO_WEIGHT_MEDIUM);
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, text, -1);
    PangoRectangle ink;
    pango_layout_get_extents(layout, &ink, NULL);
    double ix = ink.x / (double)PANGO_SCALE, iy = ink.y / (double)PANGO_SCALE;
    double iw = ink.width / (double)PANGO_SCALE, ih = ink.height / (double)PANGO_SCALE;
    double x = center ? rect->x1 + ((rect->x2 - rect->x1) - iw) / 2 - ix : rect->x1 + pad - ix;
    double y = rect->y1 + ((rect->y2 - rect->y1) - ih) / 2 - iy;
    cairo_save(cr);
    cairo_rectangle(cr, rect->x1, rect->y1, rect->x2 - rect->x1, rect->y2 - rect->y1);
    cairo_clip(cr);
    cairo_move_to(cr, x, y);
    cairo_set_source_rgb(cr, color[0], color[1], color[2]);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);
    pango_font_description_free(font);
    g_object_unref(layout);
}

static void cm_panel(cairo_t *cr, const CmRect *rect) {
    cairo_rectangle(cr, rect->x1, rect->y1, rect->x2 - rect->x1, rect->y2 - rect->y1);
    cairo_set_source_rgb(cr, cm_panel_fill[0], cm_panel_fill[1], cm_panel_fill[2]);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, cm_panel_border[0], cm_panel_border[1], cm_panel_border[2]);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

static void cm_fill(cairo_t *cr, const CmRect *rect, const double color[3]) {
    cairo_rectangle(cr, rect->x1, rect->y1, rect->x2 - rect->x1, rect->y2 - rect->y1);
    cairo_set_source_rgb(cr, color[0], color[1], color[2]);
    cairo_fill(cr);
}

static bool cm_item_selected(const App *app, const CmItem *item) {
    switch (item->kind) {
    case CM_ITEM_VIDEO: return item->value == app->selected_source;
    case CM_ITEM_GRID: return cm_grid_mode(app, (size_t)item->value) == (int)app->grid;
    case CM_ITEM_OVERLAY: return app->overlay_enabled[item->value];
    /* _active_tracking_source(): armed slew point, else a remote tracker box. */
    case CM_ITEM_TRACK:
        if (app->track_mode == GUI_TRACK_SLEW_POINT) return item->value == 0;
        return item->value == 1 && gui_tracking_remote_active(app);
    default: return false;
    }
}

static void cm_item_label(const App *app, const CmItem *item, char *out, size_t size) {
    static const char *tracking[] = {"Slew to Point", "Track Remote", "Drop Active Track"};
    switch (item->kind) {
    case CM_ITEM_VIDEO: g_snprintf(out, size, "%s", app->source_labels[item->value]); break;
    case CM_ITEM_GRID: g_snprintf(out, size, "%s", app->config->window.graticule_modes[item->value]); break;
    case CM_ITEM_OVERLAY:
        g_snprintf(out, size, "%s: %s", overlay_names[item->value],
                   app->overlay_enabled[item->value] ? "ON" : "OFF");
        break;
    case CM_ITEM_TRACK: g_snprintf(out, size, "%s", tracking[item->value]); break;
    case CM_ITEM_QUIT_CANCEL: g_snprintf(out, size, "Cancel"); break;
    case CM_ITEM_QUIT_CONFIRM: g_snprintf(out, size, "Quit Application"); break;
    }
}

void gtk_context_menu_canvas_draw(App *app, cairo_t *cr, int width, int height) {
    CmLayout layout;
    char label[VM_NAME_CAPACITY + 32];
    cm_layout(app, width, height, &layout);
    cairo_save(cr);
    cairo_translate(cr, layout.origin_x, layout.origin_y);
    cairo_scale(cr, layout.scale, layout.scale);
    cm_panel(cr, &layout.button);
    cm_draw_text(cr, "MENU", &layout.button, 13, cm_text, 0, true);
    if (app->canvas_visible) {
        cm_panel(cr, &layout.root);
        cm_panel(cr, &layout.submenu);
        for (int i = 0; i < CANVAS_MENU_ROOT_COUNT; ++i) {
            if (i == app->canvas_root) cm_fill(cr, &layout.rows[i], cm_active_fill);
            cm_draw_text(cr, cm_root_labels[i], &layout.rows[i], 14, cm_text, 10, false);
        }
        CmRect title = {layout.submenu.x1, layout.submenu.y1, layout.submenu.x2,
                        layout.submenu.y1 + CM_TITLE_H};
        cm_draw_text(cr, cm_titles[app->canvas_root], &title, 15, cm_text_secondary, 10, false);
        for (size_t i = 0; i < layout.item_count; ++i) {
            const CmItem *item = &layout.items[i];
            if (cm_item_selected(app, item)) cm_fill(cr, &item->rect, cm_active_fill);
            cm_item_label(app, item, label, sizeof(label));
            /* Tracking actions need live services; greyed out in preview. */
            cm_draw_text(cr, label, &item->rect, 13,
                         item->kind == CM_ITEM_TRACK && !app->services ? cm_text_secondary : cm_text,
                         8, false);
        }
    }
    cairo_restore(cr);
}

void gtk_context_menu_canvas_hide(App *app) {
    app->canvas_visible = false;
}

void gtk_context_menu_canvas_toggle(App *app) {
    if (app->canvas_visible) {
        app->canvas_visible = false;
        return;
    }
    app->canvas_visible = true;
    app->canvas_root = CANVAS_MENU_TRACKING;    /* show_menu() default */
}

bool gtk_context_menu_canvas_open(App *app, const char *root_label) {
    for (int i = 0; i < CANVAS_MENU_ROOT_COUNT; ++i)
        if (root_label && g_ascii_strcasecmp(root_label, cm_root_labels[i]) == 0) {
            app->canvas_visible = true;
            app->canvas_root = i;
            return true;
        }
    return false;
}

static gboolean cm_quit_idle(gpointer data) {
    App *app = data;
    if (app->window) gtk_widget_destroy(app->window);
    return G_SOURCE_REMOVE;
}

/* handle_mouse() on left-button release. */
bool gtk_context_menu_canvas_click(App *app, double window_x, double window_y, int width, int height) {
    CmLayout layout;
    cm_layout(app, width, height, &layout);
    double x = (window_x - layout.origin_x) / layout.scale;
    double y = (window_y - layout.origin_y) / layout.scale;
    if (cm_inside(&layout.button, x, y)) {
        gtk_context_menu_canvas_toggle(app);
        return true;
    }
    if (!app->canvas_visible) return false;
    for (int i = 0; i < CANVAS_MENU_ROOT_COUNT; ++i)
        if (cm_inside(&layout.rows[i], x, y)) {
            app->canvas_root = i;
            return true;
        }
    for (size_t i = 0; i < layout.item_count; ++i) {
        const CmItem *item = &layout.items[i];
        if (!cm_inside(&item->rect, x, y)) continue;
        switch (item->kind) {
        case CM_ITEM_VIDEO:
            app->canvas_visible = false;
            app->selected_source = item->value;
            if (app->services)      /* asynchronous: never blocks the GUI */
                main_services_select_video_source(app->services, item->value);
            break;
        case CM_ITEM_GRID: {
            int mode = cm_grid_mode(app, (size_t)item->value);
            app->canvas_visible = false;
            if (mode >= 0) gui_select_grid(app, (HudGridMode)mode);
            break;
        }
        case CM_ITEM_OVERLAY:
            app->canvas_visible = false;
            app->overlay_enabled[item->value] = !app->overlay_enabled[item->value];
            break;
        case CM_ITEM_TRACK:
            if (!app->services) break;          /* preview: no action, menu stays open */
            app->canvas_visible = false;        /* main.py hides, then calls the action */
            tracking_action(app, item->value);
            break;
        case CM_ITEM_QUIT_CANCEL:
            app->canvas_visible = false;
            break;
        case CM_ITEM_QUIT_CONFIRM:
            app->canvas_visible = false;
            if (app->window) g_idle_add(cm_quit_idle, app);   /* not inside the event */
            break;
        }
        return true;
    }
    app->canvas_visible = false;    /* click elsewhere closes the menu */
    return true;
}

/* Keep the menu anchored to the supplied HUD's logical artboard. */
gboolean gtk_context_menu_position(GtkOverlay *overlay, GtkWidget *child,
                              GdkRectangle *allocation, gpointer data) {
    App *app = data;
    if (child != app->menu_button) return FALSE;
    int width = gtk_widget_get_allocated_width(GTK_WIDGET(overlay));
    int height = gtk_widget_get_allocated_height(GTK_WIDGET(overlay));
    double scale = fmin(width / HUD_LOGICAL_WIDTH, height / HUD_LOGICAL_HEIGHT);
    allocation->width = MAX(36, (int)round(35 * scale));
    allocation->height = MAX(36, (int)round(40 * scale));
    allocation->x = (int)round((width - HUD_LOGICAL_WIDTH * scale) / 2 + 1528 * scale)
                    - allocation->width;
    allocation->y = (int)round((height - HUD_LOGICAL_HEIGHT * scale) / 2 + 952 * scale)
                    - allocation->height;
    return TRUE;
}

