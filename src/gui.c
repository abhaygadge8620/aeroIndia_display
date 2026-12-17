#include "gui_internal.h"
#include <fontconfig/fontconfig.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include "ipc_Channels.h"

static const IpcJsonValue *target_field(const IpcJsonValue *object, const char *key) {
    if (!object || object->type != IPC_JSON_OBJECT) return NULL;
    for (size_t i = 0; i < object->as.object.count; ++i)
        if (strcmp(object->as.object.members[i].key, key) == 0)
            return object->as.object.members[i].value;
    return NULL;
}

static bool target_number(const IpcJsonValue *object, const char *key, double *out) {
    const IpcJsonValue *value = target_field(object, key);
    char *end;
    if (!value || value->type != IPC_JSON_NUMBER) return false;
    *out = strtod(value->as.number, &end);
    return end != value->as.number && *end == '\0' && isfinite(*out);
}

static bool target_string_is(const IpcJsonValue *object, const char *key, const char *expected) {
    const IpcJsonValue *value = target_field(object, key);
    return value && value->type == IPC_JSON_STRING &&
           strcmp(value->as.string.data, expected) == 0;
}

static bool target_decode(const char *json, HudTargetGenerator *target) {
    char error[128];
    IpcJsonValue *packet = ipc_json_loads(json, error, sizeof(error));
    const IpcJsonValue *coordinates = target_field(packet, "coordinates");
    const IpcJsonValue *units = target_field(packet, "units");
    const IpcJsonValue *id = target_field(packet, "target_id");
    HudTargetGenerator parsed = {0};
    double version;
    bool valid = target_number(packet, "protocol_version", &version) && version == 1.0 &&
        target_string_is(packet, "mode", "range_bearing_elevation") &&
        target_number(coordinates, "range", &parsed.range_m) && parsed.range_m >= 0.0 &&
        target_number(coordinates, "bearing", &parsed.bearing_deg) &&
        parsed.bearing_deg >= 0.0 && parsed.bearing_deg < 360.0 &&
        target_number(coordinates, "elevation", &parsed.elevation_deg) &&
        parsed.elevation_deg >= -90.0 && parsed.elevation_deg <= 90.0 &&
        target_string_is(units, "range", "m") &&
        target_string_is(units, "bearing", "deg") &&
        target_string_is(units, "elevation", "deg") &&
        id && id->type == IPC_JSON_STRING && id->as.string.length > 0;
    if (valid) {
        g_strlcpy(parsed.target_id, id->as.string.data, sizeof(parsed.target_id));
        parsed.valid = true;
        *target = parsed;
    }
    ipc_json_free(packet);
    return valid;
}

static int target_open_socket(const TargetGeneratorSettings *settings) {
    struct sockaddr_in address = {0};
    struct ip_mreq membership = {0};
    int one = 1;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0 || settings->port < 1 || settings->port > 65535 ||
        inet_pton(AF_INET, settings->group_ip, &membership.imr_multiaddr) != 1 ||
        !IN_MULTICAST(ntohl(membership.imr_multiaddr.s_addr)) ||
        inet_pton(AF_INET, settings->iface, &membership.imr_interface) != 1) goto failed;
    address.sin_family = AF_INET;
    address.sin_port = htons((uint16_t)settings->port);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) != 0 ||
        bind(fd, (struct sockaddr *)&address, sizeof(address)) != 0 ||
        setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof(membership)) != 0 ||
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) != 0) goto failed;
    return fd;
failed:
    if (fd >= 0) close(fd);
    return -1;
}

static void target_poll(App *app) {
    char packet[4096];
    if (app->target_socket >= 0) {
        for (int i = 0; i < 32; ++i) {
            ssize_t length = recv(app->target_socket, packet, sizeof(packet) - 1, MSG_DONTWAIT | MSG_TRUNC);
            if (length < 0) break;
            if (length >= (ssize_t)sizeof(packet)) continue;
            packet[length] = '\0';
            if (target_decode(packet, &app->target_generator))
                app->target_received_us = g_get_monotonic_time();
        }
    }
    if (app->target_generator.valid &&
        g_get_monotonic_time() - app->target_received_us >
            (gint64)app->config->target_generator.staleness_ms * 1000)
        app->target_generator.valid = false;
}

static void target_only_ppi(const AppConfig *config, AdsbPpiScene *scene) {
    const AdsbSettings *settings = &config->adsb;
    scene->enabled = true;
    scene->north_up = settings->ppi_north_up;
    scene->center_x = settings->ppi_center_x >= 0 && settings->ppi_center_y >= 0 ?
                      settings->ppi_center_x : (int)HUD_LOGICAL_WIDTH / 2;
    scene->center_y = settings->ppi_center_x >= 0 && settings->ppi_center_y >= 0 ?
                      settings->ppi_center_y : (int)HUD_LOGICAL_HEIGHT / 2;
    scene->radius_km = settings->ppi_radius_km > 0 ? settings->ppi_radius_km : 20.0;
    scene->radius_px = settings->ppi_diameter_px > 0 ? settings->ppi_diameter_px / 2 :
                       settings->ppi_pixels_per_km > 0 ?
                       (int)lround(settings->ppi_pixels_per_km * scene->radius_km) :
                       (int)(0.30 * HUD_LOGICAL_HEIGHT);
    if (scene->radius_px < 4) scene->radius_px = 4;
    scene->px_per_km = scene->radius_px / scene->radius_km;
    scene->opacity = CLAMP(settings->ppi_opacity, 0.0, 1.0);
    scene->show_labels = settings->ppi_show_labels;
    scene->ring_count = CLAMP(settings->ppi_ring_count, 0, ADSB_PPI_MAX_RINGS);
    for (int ring = 0; ring < scene->ring_count; ++ring)
        scene->ring_radius_px[ring] = (int)lround(scene->radius_px *
            (double)(ring + 1) / (double)(scene->ring_count + 1));
    g_strlcpy(scene->info, "TARGET GENERATOR PPI", sizeof(scene->info));
}



static char *asset_path(const char *relative) {
    char resolved[MAX_INI_VALUE];
    if (app_resource_path(relative, resolved, sizeof(resolved))) return g_strdup(resolved);
    return g_strdup(relative);
}

static bool load_artwork(App *app, char *error, size_t capacity) {
    GError *failure = NULL;
    char *path = asset_path(app->config->gui.background_image);
    app->background = gdk_pixbuf_new_from_file(path, &failure);
    if (!app->background) {
        g_snprintf(error, capacity, "Cannot load background %s: %s", path, failure->message);
        g_clear_error(&failure);
        g_free(path);
        return false;
    }
    g_free(path);
    path = asset_path(app->config->gui.mockup_image);
    app->mockup = gdk_pixbuf_new_from_file(path, &failure);
    if (!app->mockup) {
        g_snprintf(error, capacity, "Cannot load mockup %s: %s", path, failure->message);
        g_clear_error(&failure);
        g_free(path);
        g_clear_object(&app->background);
        return false;
    }
    g_free(path);
    path = asset_path(app->config->gui.font_directory);
    FcConfigAppFontAddDir(FcConfigGetCurrent(), (const FcChar8 *)path);
    g_free(path);
    return true;
}

static const char *grid_names[] = {"Horizontal", "Vertical", "Both", "Crosshair", "CircleCrosshair", "Blank"};

static int grid_mode_named(const char *name) {
    for (unsigned i = 0; i < G_N_ELEMENTS(grid_names); ++i)
        if (g_ascii_strcasecmp(name, grid_names[i]) == 0) return (int)i;
    return -1;
}

static HudGridMode configured_grid(const AppConfig *config) {
    int mode = grid_mode_named(config->window.default_graticule_mode);
    return mode >= 0 ? (HudGridMode)mode : HUD_GRID_BLANK;
}

void gui_select_grid(App *app, HudGridMode mode) {
    char text[64];
    app->grid = mode;
    g_snprintf(text, sizeof(text), "Grid Selected: %s", grid_names[mode]);
    gui_tracking_set_notice(app, text);
}

/* Next entry of [window] graticule_modes after the current one. */
void gui_toggle_graticule_mode(App *app) {
    const char (*modes)[256] = app->config->window.graticule_modes;
    size_t count = app->config->window.graticule_mode_count, current = 0;
    for (size_t i = 0; i < count; ++i)
        if (grid_mode_named(modes[i]) == (int)app->grid) { current = i; break; }
    for (size_t step = 1; step <= count; ++step) {
        int mode = grid_mode_named(modes[(current + step) % count]);
        if (mode >= 0) { gui_select_grid(app, (HudGridMode)mode); break; }
    }
    main_services_pulse_panel_led(app->services, MAIN_GBUTTON1_LED_ID, "GBUTTON1_LED", 200);
}

void gui_select_next_video_source(App *app) {
    if (app->source_count > 0) {
        size_t start = app->selected_source >= 0 ? (size_t)app->selected_source : 0;
        app->selected_source = (int)((start + 1) % app->source_count);
        main_services_select_video_source(app->services, app->selected_source);
    }
    main_services_pulse_panel_led(app->services, MAIN_GBUTTON3_LED_ID, "GBUTTON3_LED", 200);
}

/* main.py: GBUTTON1 / GBUTTON3 act on the rising edge of the panel input. */
static bool poll_panel_buttons(App *app) {
    bool changed = false;
    bool gbutton1 = main_services_panel_input_pressed(app->services, MAIN_GBUTTON1_ID);
    bool gbutton3 = main_services_panel_input_pressed(app->services, MAIN_GBUTTON3_ID);
    if (gbutton1 && !app->last_gbutton1_pressed) { gui_toggle_graticule_mode(app); changed = true; }
    app->last_gbutton1_pressed = gbutton1;
    if (gbutton3 && !app->last_gbutton3_pressed) { gui_select_next_video_source(app); changed = true; }
    app->last_gbutton3_pressed = gbutton3;
    return changed;
}

void gui_paint(App *app, cairo_t *cr, int width, int height) {
    HudScene scene = {app->config, app->background, app->mockup, app->grid, app->show_mockup,
                      NULL, NULL, NULL, HUD_DIAG_VIEW_OFF, false, false, NULL, NULL, NULL, NULL};
    HudLeftPanel left_panel;
    HudBottomStrip bottom;
    if (app->services) {
        scene.video = app->frame_surface;
        /* Track-flow notices replace the source banner while they last. */
        const char *notice = gui_tracking_notice(app);
        scene.banner = notice ? notice : app->banner;
        scene.diagnostics = app->have_diagnostics ? &app->diagnostics : NULL;
        scene.diagnostics_view = app->diagnostics_view;
        scene.show_status_band = app->config->diagnostics.show_status_band;
        scene.video_unavailable = app->frame_surface == NULL;
        /* Overlays > PPI Overlay (overlay_enabled[2]). */
        scene.ppi = app->overlay_enabled[2] && app->have_ppi ? &app->ppi : NULL;
        scene.target_generator = scene.ppi && app->target_generator.valid ?
                                 &app->target_generator : NULL;
        gui_tracking_left_panel(app, &left_panel);
        scene.left_panel = &left_panel;
        gui_tracking_bottom_strip(app, &bottom);
        scene.bottom = &bottom;
    }
    hud_draw_scene(&scene, cr, width, height);
    gui_tracking_draw(app, cr, width, height);
    if (app->canvas_menu)
        gtk_context_menu_canvas_draw(app, cr, width, height);
}

void gui_release_frame(App *app) {
    if (app->frame_surface) {
        cairo_surface_destroy(app->frame_surface);
        app->frame_surface = NULL;
    }
    vm_shared_frame_unref(app->frame);
    app->frame = NULL;
}

/* main.py notices: "Opening X (Ns left)", retry wait, transient source name. */
static void update_banner(App *app) {
    const VmSessionStatus *video = &app->diagnostics.video;
    switch (video->state) {
    case VM_SESSION_STREAMING:
        if (video->state_elapsed_sec < app->config->diagnostics.source_notice_sec)
            g_snprintf(app->banner, sizeof(app->banner), "%s", video->label);
        else
            app->banner[0] = '\0';
        break;
    case VM_SESSION_OPENING:
        g_snprintf(app->banner, sizeof(app->banner), "Opening %s (%.1fs left)", video->label,
                   fmax(0, video->open_timeout_sec - video->state_elapsed_sec));
        break;
    case VM_SESSION_RETRY_WAIT:
        g_snprintf(app->banner, sizeof(app->banner), "%s unavailable - retry in %.1fs",
                   video->label, video->retry_in_sec);
        break;
    case VM_SESSION_IDLE:
        g_snprintf(app->banner, sizeof(app->banner), "%s",
                   video->source_count ? "Searching video sources..." : "No video source configured");
        break;
    default:
        g_snprintf(app->banner, sizeof(app->banner), "Video stopped");
        break;
    }
}

bool gui_refresh_services(App *app, bool diagnostics_tick) {
    bool changed = false;
    if (!app->services) return false;
    if (diagnostics_tick) {
        target_poll(app);
        main_services_poll(app->services);
        main_services_snapshot(app->services, &app->diagnostics);
        app->have_diagnostics = true;
        gui_tracking_cce_update(app);
        if (app->diagnostics.video.requested_index >= 0)
            app->selected_source = app->diagnostics.video.requested_index;
        update_banner(app);
        /* ADS-B PPI laid out on the HUD artboard (main.py draws it on the
         * frame when the PPI overlay is enabled). */
        AdsbPpiScene_destroy(&app->ppi);
        app->have_ppi = app->overlay_enabled[2] &&
            main_services_adsb_ppi_scene(app->services, (int)HUD_LOGICAL_WIDTH,
                                         (int)HUD_LOGICAL_HEIGHT, &app->ppi);
        if (app->overlay_enabled[2] && !app->have_ppi && app->target_generator.valid) {
            target_only_ppi(app->config, &app->ppi);
            app->have_ppi = true;
        }
        changed = true;
    }
    if (gui_tracking_poll(app))
        changed = true;
    if (poll_panel_buttons(app))
        changed = true;
    VmSharedFrame *frame = main_services_acquire_frame(app->services);
    if (frame == NULL) {
        if (app->frame) {          /* source dropped: back to the splash */
            gui_release_frame(app);
            changed = true;
        }
        return changed;
    }
    if (app->frame && frame->generation == app->frame_generation) {
        vm_shared_frame_unref(frame);
        return changed;
    }
    cairo_surface_t *surface = frame->format == VM_PIXEL_BGRX32
        ? cairo_image_surface_create_for_data(frame->data, CAIRO_FORMAT_RGB24, frame->width,
                                              frame->height, (int)frame->stride)
        : NULL;
    if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        if (surface) cairo_surface_destroy(surface);
        vm_shared_frame_unref(frame);
        return changed;
    }
    gui_release_frame(app);
    app->frame = frame;              /* keeps frame->data alive for the surface */
    app->frame_surface = surface;
    app->frame_generation = frame->generation;
    return true;
}

static bool initialize(App *app, const AppConfig *config, char *error, size_t capacity) {
    app->config = config;
    app->target_socket = -1;
    app->grid = configured_grid(config);
    app->show_mockup = strcmp(config->gui.display_mode, "mockup") == 0;
    app->selected_source = config->video.default_source_index;
    app->overlay_enabled[0] = config->window.artificial_horizon_enabled;
    app->overlay_enabled[1] = config->window.star_field_enabled;
    app->overlay_enabled[2] = config->window.adsb_overlay_enabled;
    app->overlay_enabled[3] = config->window.adsb_cue_overlay_enabled;
    app->overlay_enabled[4] = config->window.radar_cue_overlay_enabled;
    if (config->window.frame_width <= 0 || config->window.frame_height <= 0 ||
        !isfinite(config->window.ui_poll_interval_sec) || config->window.ui_poll_interval_sec <= 0 ||
        config->window.ui_poll_interval_sec > G_MAXUINT / 1000.0 ||
        (strcmp(config->gui.display_mode, "hud") != 0 && !app->show_mockup)) {
        g_snprintf(error, capacity, "Invalid display dimensions, UI interval, or gui.display_mode (hud/mockup).");
        return false;
    }
    return load_artwork(app, error, capacity);
}

int gui_render_preview(const AppConfig *config, const char *output_path, char *error, size_t capacity) {
    App app = {0};
    if (!initialize(&app, config, error, capacity)) return 1;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
        config->window.frame_width, config->window.frame_height);
    cairo_t *cr = cairo_create(surface);
    gui_paint(&app, cr, config->window.frame_width, config->window.frame_height);
    cairo_status_t result = cairo_status(cr);
    if (result == CAIRO_STATUS_SUCCESS) result = cairo_surface_write_to_png(surface, output_path);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    g_clear_object(&app.background);
    g_clear_object(&app.mockup);
    if (result != CAIRO_STATUS_SUCCESS) g_snprintf(error, capacity, "%s", cairo_status_to_string(result));
    return result == CAIRO_STATUS_SUCCESS ? 0 : 1;
}

int gui_run(const AppConfig *config, unsigned int frame_limit, char *error, size_t capacity) {
    return gui_run_with_services(config, NULL, frame_limit, error, capacity);
}

int gui_run_with_services(const AppConfig *config, struct MainServices *services,
                          unsigned int frame_limit, char *error, size_t capacity) {
    if (!gtk_init_check(NULL, NULL)) {
        g_snprintf(error, capacity, "GTK cannot open a graphical display. Run from a Linux desktop or WSLg session.");
        return 1;
    }
    App app = {0};
    if (!initialize(&app, config, error, capacity)) return 1;
    app.frame_limit = frame_limit;
    app.fullscreen = config->gui.fullscreen;
    app.services = services;
    if (services && config->target_generator.enabled) {
        app.target_socket = target_open_socket(&config->target_generator);
        if (app.target_socket < 0)
            g_warning("Cannot join target generator multicast %s:%d on %s",
                      config->target_generator.group_ip, config->target_generator.port,
                      config->target_generator.iface);
    }
    if (services) {
        static const char *views[] = {"off", "sensors", "radar", "adsb"};
        app.diagnostics_view = HUD_DIAG_VIEW_OFF;
        for (int i = 0; i < HUD_DIAG_VIEW_COUNT; ++i)
            if (g_ascii_strcasecmp(config->diagnostics.default_view, views[i]) == 0)
                app.diagnostics_view = (HudDiagnosticsView)i;
        const char *view = g_getenv("MAIN_DISPLAY_DIAG_VIEW");   /* test hook */
        if (view)
            app.diagnostics_view = (HudDiagnosticsView)CLAMP(atoi(view), 0, HUD_DIAG_VIEW_COUNT - 1);
        gui_tracking_init(&app);
        gui_refresh_services(&app, true);
    }
    int result = gtk_window_manager_run(&app);
    gui_tracking_dispose(&app);
    gui_release_frame(&app);
    AdsbPpiScene_destroy(&app.ppi);
    if (app.target_socket >= 0) close(app.target_socket);
    g_clear_object(&app.background);
    g_clear_object(&app.mockup);
    return result;
}
