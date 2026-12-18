#include "gui_internal.h"
#include <glib-unix.h>
#include <math.h>

/* Test hook: MAIN_DISPLAY_SNAPSHOT=<png> saves the last frame before exit. */
static void save_snapshot(App *app) {
    const char *path = g_getenv("MAIN_DISPLAY_SNAPSHOT");
    if (!path || !*path || !app->drawing) return;
    int width = gtk_widget_get_allocated_width(app->drawing);
    int height = gtk_widget_get_allocated_height(app->drawing);
    if (width <= 0 || height <= 0) return;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cairo_t *cr = cairo_create(surface);
    gui_paint(app, cr, width, height);
    cairo_destroy(cr);
    if (cairo_surface_write_to_png(surface, path) != CAIRO_STATUS_SUCCESS)
        g_printerr("Cannot write snapshot %s\n", path);
    cairo_surface_destroy(surface);
}
static gboolean close_app(gpointer data) {
    App *app = data;
    app->close_idle = 0;
    save_snapshot(app);
    gtk_widget_destroy(app->window);
    return G_SOURCE_REMOVE;
}
static void destroyed(GtkWidget *widget, gpointer data) {
    (void)widget;
    App *app = data;
    if (app->timer) { g_source_remove(app->timer); app->timer = 0; }
    if (app->video_timer) { g_source_remove(app->video_timer); app->video_timer = 0; }
    for (int i = 0; i < 2; ++i)
        if (app->signal_sources[i]) { g_source_remove(app->signal_sources[i]); app->signal_sources[i] = 0; }
    if (app->close_idle) { g_source_remove(app->close_idle); app->close_idle = 0; }
    gtk_main_quit();
}
static gboolean redraw(gpointer data) {
    App *app = data;
    if (app->services) {
        gui_refresh_services(app, true);
        gtk_context_menu_refresh_sources(app);
    }
    gtk_widget_queue_draw(app->drawing);
    return G_SOURCE_CONTINUE;
}
/* Polls for a newer shared frame; workers never touch GTK. */
static gboolean video_tick(gpointer data) {
    App *app = data;
    /* Also repaint while the target box is still gliding toward its place. */
    if (gui_refresh_services(app, false) || app->target_box_moving)
        gtk_widget_queue_draw(app->drawing);
    return G_SOURCE_CONTINUE;
}
/* Test hook: MAIN_DISPLAY_OPEN_MENU=<root label> opens MENU on that submenu
 * after startup; with MAIN_DISPLAY_SNAPSHOT the open menu is in the PNG. */
static gboolean open_menu_hook(gpointer data) {
    App *app = data;
    const char *wanted = g_getenv("MAIN_DISPLAY_OPEN_MENU");
    if (app->canvas_menu) {
        gtk_context_menu_canvas_open(app, wanted);
        gtk_widget_queue_draw(app->drawing);
        return G_SOURCE_REMOVE;
    }
    gtk_button_clicked(GTK_BUTTON(app->menu_button));
    GList *children = gtk_container_get_children(GTK_CONTAINER(app->menu));
    for (GList *node = children; node && wanted && *wanted; node = node->next) {
        const char *text = gtk_menu_item_get_label(GTK_MENU_ITEM(node->data));
        if (text && g_ascii_strcasecmp(text, wanted) == 0) {
            gtk_menu_shell_select_item(GTK_MENU_SHELL(app->menu), GTK_WIDGET(node->data));
            break;
        }
    }
    g_list_free(children);
    return G_SOURCE_REMOVE;
}
/* In-frame menu: Python acts on left-button release. */
static gboolean button_released(GtkWidget *widget, GdkEventButton *event, gpointer data) {
    App *app = data;
    if (!app->canvas_menu || event->button != 1) return FALSE;
    if (gtk_context_menu_canvas_click(app, event->x, event->y,
                                      gtk_widget_get_allocated_width(widget),
                                      gtk_widget_get_allocated_height(widget))) {
        gtk_widget_queue_draw(widget);
        return TRUE;
    }
    return FALSE;
}
/* main.py handle_mouse(): the manual track flow acts on moves and presses;
 * anything it does not consume continues to the menu (release). */
static gboolean pointer_moved(GtkWidget *widget, GdkEventMotion *event, gpointer data) {
    App *app = data;
    if (!gui_tracking_pointer(app, GUI_POINTER_MOVE, event->x, event->y,
                              gtk_widget_get_allocated_width(widget),
                              gtk_widget_get_allocated_height(widget)))
        return FALSE;
    gtk_widget_queue_draw(widget);
    return TRUE;
}
static gboolean button_pressed(GtkWidget *widget, GdkEventButton *event, gpointer data) {
    App *app = data;
    if (event->type != GDK_BUTTON_PRESS || (event->button != 1 && event->button != 3))
        return FALSE;
    if (!gui_tracking_pointer(app, event->button == 1 ? GUI_POINTER_LEFT_DOWN : GUI_POINTER_RIGHT_DOWN,
                              event->x, event->y, gtk_widget_get_allocated_width(widget),
                              gtk_widget_get_allocated_height(widget)))
        return FALSE;
    gtk_widget_queue_draw(widget);
    return TRUE;
}
static gboolean quit_signal(gpointer data) {
    App *app = data;
    if (!app->close_idle)
        app->close_idle = g_idle_add(close_app, app);
    return G_SOURCE_CONTINUE;
}
static gboolean draw(GtkWidget *widget, cairo_t *cr, gpointer data) {
    App *app = data;
    gui_paint(app, cr, gtk_widget_get_allocated_width(widget), gtk_widget_get_allocated_height(widget));
    if (app->frame_limit && ++app->frames >= app->frame_limit && !app->close_idle)
        app->close_idle = g_idle_add(close_app, app);
    return FALSE;
}
static void toggle_fullscreen(App *app) {
    app->fullscreen = !app->fullscreen;
    if (app->fullscreen) gtk_window_fullscreen(GTK_WINDOW(app->window));
    else gtk_window_unfullscreen(GTK_WINDOW(app->window));
}
static gboolean keyboard(GtkWidget *widget, GdkEventKey *key, gpointer data) {
    (void)widget;
    App *app = data;
    if (key->keyval == GDK_KEY_Escape && gui_tracking_cancel(app)) {
        gtk_widget_queue_draw(app->drawing);    /* Escape cancels an armed selection first */
    } else if (key->keyval == GDK_KEY_Escape && app->canvas_menu && app->canvas_visible) {
        gtk_context_menu_canvas_hide(app);      /* Escape closes an open menu first */
        gtk_widget_queue_draw(app->drawing);
    } else if (key->keyval == GDK_KEY_Escape || key->keyval == GDK_KEY_q || key->keyval == GDK_KEY_Q)
        gtk_widget_destroy(app->window);
    else if (key->keyval == GDK_KEY_F11) toggle_fullscreen(app);
    else if (key->keyval == GDK_KEY_F1 || key->keyval == GDK_KEY_F3) {
        /* main.py: F1 = GBUTTON1 (grid), F3 = GBUTTON3 (next source). */
        if (key->keyval == GDK_KEY_F1) gui_toggle_graticule_mode(app);
        else gui_select_next_video_source(app);
        gtk_widget_queue_draw(app->drawing);
    } else if ((key->keyval == GDK_KEY_m || key->keyval == GDK_KEY_M) && app->canvas_menu) {
        gtk_context_menu_canvas_toggle(app);
        gtk_widget_queue_draw(app->drawing);
    } else if (key->keyval == GDK_KEY_m || key->keyval == GDK_KEY_M)
        gtk_button_clicked(GTK_BUTTON(app->menu_button));
    else if ((key->keyval == GDK_KEY_d || key->keyval == GDK_KEY_D) && app->services)
        gtk_context_menu_set_diagnostics_view(app,
            (HudDiagnosticsView)((app->diagnostics_view + 1) % HUD_DIAG_VIEW_COUNT));
    else return FALSE;
    return TRUE;
}
static gboolean window_state(GtkWidget *widget, GdkEventWindowState *event, gpointer data) {
    (void)widget;
    App *app = data;
    app->fullscreen = (event->new_window_state & GDK_WINDOW_STATE_FULLSCREEN) != 0;
    return FALSE;
}

int gtk_window_manager_run(App *app) {
    const AppConfig *config = app->config;
    app->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    char *title = g_strdup_printf(app->services ? "%s" : "%s - Reference Preview",
                                  config->window.branding_text);
    gtk_window_set_title(GTK_WINDOW(app->window), title);
    g_free(title);
    GdkDisplay *display = gtk_widget_get_display(app->window);
    GdkMonitor *monitor = gdk_display_get_primary_monitor(display);
    GdkSeat *seat = gdk_display_get_default_seat(display);
    GdkDevice *pointer = seat ? gdk_seat_get_pointer(seat) : NULL;
    if (pointer) {
        int x, y;
        gdk_device_get_position(pointer, NULL, &x, &y);
        GdkMonitor *current = gdk_display_get_monitor_at_point(display, x, y);
        if (current) monitor = current;
    }
    if (!monitor && gdk_display_get_n_monitors(display) > 0)
        monitor = gdk_display_get_monitor(display, 0);
    if (app->fullscreen && monitor) {
        GdkRectangle geometry;
        gdk_monitor_get_geometry(monitor, &geometry);
        gtk_window_set_default_size(GTK_WINDOW(app->window), geometry.width, geometry.height);
        gtk_window_move(GTK_WINDOW(app->window), geometry.x, geometry.y);
        for (int i = 0; i < gdk_display_get_n_monitors(display); ++i) {
            if (gdk_display_get_monitor(display, i) == monitor) {
                gtk_window_fullscreen_on_monitor(GTK_WINDOW(app->window),
                    gtk_widget_get_screen(app->window), i);
                break;
            }
        }
    } else {
        gtk_window_set_default_size(GTK_WINDOW(app->window),
            config->window.frame_width, config->window.frame_height);
        if (app->fullscreen) gtk_window_fullscreen(GTK_WINDOW(app->window));
    }
    GtkWidget *overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(app->window), overlay);
    app->drawing = gtk_drawing_area_new();
    gtk_container_add(GTK_CONTAINER(overlay), app->drawing);
    app->canvas_menu = g_ascii_strcasecmp(config->gui.menu_style, "gtk") != 0;
    gtk_widget_add_events(app->drawing, GDK_POINTER_MOTION_MASK | GDK_BUTTON_PRESS_MASK);
    g_signal_connect(app->drawing, "motion-notify-event", G_CALLBACK(pointer_moved), app);
    g_signal_connect(app->drawing, "button-press-event", G_CALLBACK(button_pressed), app);
    app->menu = gtk_context_menu_create(app);
    g_object_ref_sink(app->menu);
    if (app->canvas_menu) {
        /* MENU button and menus are drawn in the frame (main.py layout). */
        gtk_widget_add_events(app->drawing, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
        g_signal_connect(app->drawing, "button-release-event", G_CALLBACK(button_released), app);
    } else {
        app->menu_button = gtk_button_new();
        gtk_button_set_label(GTK_BUTTON(app->menu_button), "MENU");
        gtk_widget_set_name(app->menu_button, "display-menu");
        gtk_menu_attach_to_widget(GTK_MENU(app->menu), app->menu_button, NULL);
        g_signal_connect(app->menu_button, "clicked", G_CALLBACK(gtk_context_menu_popup), app);
        gtk_widget_set_halign(app->menu_button, GTK_ALIGN_END);
        gtk_widget_set_valign(app->menu_button, GTK_ALIGN_END);
        gtk_widget_set_margin_end(app->menu_button, 8);
        gtk_widget_set_margin_bottom(app->menu_button, 8);
        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), app->menu_button);
        g_signal_connect(overlay, "get-child-position", G_CALLBACK(gtk_context_menu_position), app);
    }
    app->css = gtk_css_provider_new();
    gtk_context_menu_fit(app);
    gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(app->window),
        GTK_STYLE_PROVIDER(app->css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_signal_connect(app->window, "destroy", G_CALLBACK(destroyed), app);
    g_signal_connect(app->window, "key-press-event", G_CALLBACK(keyboard), app);
    g_signal_connect(app->window, "window-state-event", G_CALLBACK(window_state), app);
    g_signal_connect(app->drawing, "draw", G_CALLBACK(draw), app);
    gtk_widget_show_all(app->window);
    guint interval = (guint)fmax(1, round(config->window.ui_poll_interval_sec * 1000));
    app->timer = g_timeout_add(interval, redraw, app);
    if (g_getenv("MAIN_DISPLAY_OPEN_MENU"))
        g_timeout_add(1000, open_menu_hook, app);
    if (app->services) {
        app->video_timer = g_timeout_add((guint)config->diagnostics.video_poll_interval_ms,
                                         video_tick, app);
        app->signal_sources[0] = g_unix_signal_add(SIGINT, quit_signal, app);
        app->signal_sources[1] = g_unix_signal_add(SIGTERM, quit_signal, app);
    }
    GdkScreen *screen = g_object_ref(gtk_widget_get_screen(app->window));
    gtk_main();
    gtk_widget_destroy(app->menu);
    g_clear_object(&app->menu);
    gtk_style_context_remove_provider_for_screen(screen, GTK_STYLE_PROVIDER(app->css));
    g_object_unref(screen);
    g_clear_object(&app->css);
    return 0;
}
