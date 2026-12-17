#include "hud.h"
#include "hud_ulm_paths.h"
#include <gdk/gdk.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>

/* A fixed illustration, deliberately independent of sensors, camera projection,
 * telemetry, picking, tracking and every physical control interface. */
static void stroke(cairo_t *cr, double x1, double y1, double x2, double y2,
                   double width, double alpha) {
    cairo_set_source_rgba(cr, .79, .82, .79, alpha);
    cairo_set_line_width(cr, width);
    cairo_move_to(cr, x1, y1);
    cairo_line_to(cr, x2, y2);
    cairo_stroke(cr);
}
static void label(cairo_t *cr, double x, double y, double size, const char *value,
                  double alpha, bool centered, bool yellow) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_new();
    pango_font_description_set_family(font, "Inter");
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    pango_font_description_set_weight(font, yellow ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, value, -1);
    int w, h;
    pango_layout_get_pixel_size(layout, &w, &h);
    (void)h;
    if (centered)
        x -= w / 2.;
    cairo_move_to(cr, x, y);
    pango_cairo_layout_path(cr, layout);
    cairo_set_source_rgba(cr, 0, 0, 0, yellow ? 1 : .4);
    cairo_set_line_width(cr, yellow ? 3.2 : .9);
    cairo_stroke(cr);
    cairo_move_to(cr, x, y);
    cairo_set_source_rgba(cr, yellow ? 1 : .78, yellow ? .88 : .81,
                          yellow ? 0 : .78, alpha);
    pango_cairo_show_layout(cr, layout);
    pango_font_description_free(font);
    g_object_unref(layout);
}
static void triangle(cairo_t *cr, double x, double y, bool left) {
    cairo_set_source_rgb(cr, .85, .88, .85);
    cairo_move_to(cr, x, y);
    cairo_line_to(cr, x + (left ? 10 : -6), y + (left ? -6 : -10));
    cairo_line_to(cr, x + (left ? 10 : 6), y + (left ? 6 : -10));
    cairo_close_path(cr);
    cairo_fill(cr);
}
static void badge(cairo_t *cr, double x, double y, double w, const char *value,
                  bool red) {
    cairo_set_source_rgba(cr, .1, .15, .16, .65);
    cairo_rectangle(cr, x, y, w, 23);
    cairo_set_line_width(cr, 1.2);
    cairo_stroke(cr);
    if (*value)
        label(cr, x + 9, y + 1, 17, value, .94, false, false);
    cairo_set_source_rgb(cr, red ? .94 : .25, red ? .26 : .62, red ? .28 : .98);
    cairo_arc(cr, x + w - 15, y + 11.5, 4.3, 0, 6.283185307);
    cairo_fill(cr);
}
/* draw_status_pill(): badge with main.py's health (ok) / standby dot. */
static void status_pill(cairo_t *cr, double x, double y, double w, const char *value, bool ok) {
    cairo_set_source_rgba(cr, .1, .15, .16, .65);
    cairo_rectangle(cr, x, y, w, 23);
    cairo_set_line_width(cr, 1.2);
    cairo_stroke(cr);
    label(cr, x + 9, y + 1, 17, value, .94, false, false);
    if (ok) cairo_set_source_rgb(cr, 95 / 255.0, 235 / 255.0, 95 / 255.0);
    else cairo_set_source_rgb(cr, 80 / 255.0, 160 / 255.0, 255 / 255.0);
    cairo_arc(cr, x + w - 15, y + 11.5, 4.3, 0, 6.283185307);
    cairo_fill(cr);
}
static void corners(cairo_t *cr, double x, double y, double dx, double dy) {
    stroke(cr, x, y, x + dx, y, 2, .9);
    stroke(cr, x, y, x, y + dy, 2, .9);
}
static void draw_link_badges(cairo_t *cr, const MainDiagnostics *diag, bool labelled);
static void draw_status_band(cairo_t *cr, const MainDiagnostics *diag);
static void draw_left_panel(cairo_t *cr, const HudLeftPanel *panel);
static void draw_bottom_strip(cairo_t *cr, const HudBottomStrip *bottom,
                              const MainDiagnostics *diag);
static void draw_detail_view(cairo_t *cr, const MainDiagnostics *diag,
                             HudDiagnosticsView view);
static double text_width(cairo_t *cr, double size, const char *value, bool bold);
static void text(cairo_t *cr, double x, double y, double size, const char *value,
                 double r, double g, double b, bool bold, bool mono, double max_width);

/* Degree label in the reference style: "0°", "+5°", "-10°". */
static void degree_text(char *out, size_t size, int degrees) {
    if (degrees == 0)
        snprintf(out, size, "0\xC2\xB0");
    else
        snprintf(out, size, "%+d\xC2\xB0", degrees);
}

/* Live ELEVATION tape: same 17.15 px/deg and +-14 deg window as the
 * reference, scrolled so the fixed pointer (y 480) reads `tilt`. */
static void live_elevation_tape(cairo_t *cr, double tilt) {
    char number[32];
    snprintf(number, sizeof(number), "%+.2f\xC2\xB0", tilt);
    label(cr, 1474, 180, 18, "ELEVATION", .8, true, false);
    label(cr, 1474, 204, 16, number, .95, true, false);
    int base = (int)floor(tilt);
    for (int deg = base - 15; deg <= base + 15; ++deg) {
        double offset = deg - tilt;
        if (fabs(offset) > 14.0)
            continue;
        double y = 480 - offset * 17.15;
        bool major = deg % 5 == 0;
        stroke(cr, 1450 - (major ? 9 : 0), y, 1458, y, major ? 2.8 : 1.1, major ? .95 : .5);
        if (major) {
            degree_text(number, sizeof(number), deg);
            label(cr, 1473, y - 11, 18, number, .9, false, false);
        }
    }
    triangle(cr, 1441, 480, true);
}

/* Live PAN tape: same 16.3 px/deg and +-20 deg window as the reference,
 * scrolled so the fixed pointer (x 768) reads `pan`; labels wrap at 180. */
static void live_pan_tape(cairo_t *cr, double pan) {
    char number[32];
    char title[48];
    snprintf(title, sizeof(title), "PAN %+.2f\xC2\xB0", pan);
    label(cr, 768, 700, 18, title, .85, true, false);
    triangle(cr, 768, 737, false);
    int base = (int)floor(pan);
    for (int deg = base - 21; deg <= base + 21; ++deg) {
        double offset = deg - pan;
        if (fabs(offset) > 20.0)
            continue;
        double x = 768 + offset * 16.3;
        bool major = deg % 5 == 0;
        stroke(cr, x, 765, x, major ? 783 : 773, major ? 2 : 1.1, major ? .95 : .6);
        if (major) {
            int wrapped = ((deg % 360) + 540) % 360 - 180;   /* -180..179 */
            degree_text(number, sizeof(number), wrapped);
            label(cr, x, 737, 19, number, .9, true, false);
        }
    }
}

/* Live HEADING tape: reference geometry (29.2 px/deg, a tick every 0.5 deg,
 * major + label every 5 deg, x 477..1061) scrolled so the fixed pointer
 * (x 768) reads `heading`; labels wrap 000..355 like the mockup. */
static void live_heading_tape(cairo_t *cr, double heading) {
    char number[32];
    heading = fmod(heading, 360.0);
    if (heading < 0)
        heading += 360.0;
    snprintf(number, sizeof(number), "HEADING %05.1f\xC2\xB0", heading);
    label(cr, 768, 18, 18, number, .85, true, false);
    triangle(cr, 768, 53, false);
    int first = (int)floor((heading - 10.5) * 2.0), last = (int)ceil((heading + 10.5) * 2.0);
    for (int half = first; half <= last; ++half) {
        double x = 768 + (half / 2.0 - heading) * 29.2;
        if (x < 477 - 0.01 || x > 1061 + 0.01)
            continue;
        bool major = half % 10 == 0;                 /* multiple of 5 deg */
        stroke(cr, x, 75, x, major ? 93 : 82, major ? 2 : 1.2, major ? .95 : .55);
        if (major) {
            int value = ((half / 2) % 360 + 360) % 360;
            snprintf(number, sizeof(number), "%03d", value);
            label(cr, x, 48, 19, number, .9, true, false);
        }
    }
}

static void hud_draw_layer(cairo_t *cr, int width, int height, HudGridMode grid,
                           const char *banner, const MainDiagnostics *diag,
                           HudDiagnosticsView view, bool status_band,
                           bool video_unavailable, bool live_pan_tilt,
                           double pan_deg, double tilt_deg, bool live_heading,
                           double heading_deg, const HudLeftPanel *left_panel,
                           const HudBottomStrip *bottom) {
    double scale = fmin(width / HUD_LOGICAL_WIDTH, height / HUD_LOGICAL_HEIGHT);
    if (scale <= 0)
        return;
    cairo_save(cr);
    cairo_translate(cr, (width - HUD_LOGICAL_WIDTH * scale) / 2,
                        (height - HUD_LOGICAL_HEIGHT * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_rectangle(cr, 0, 0, HUD_LOGICAL_WIDTH, HUD_LOGICAL_HEIGHT);
    cairo_clip(cr);

    if (diag)
        draw_link_badges(cr, diag, status_band);
    else
        for (int i = 0; i < 3; ++i)
            badge(cr, 29 + i * 80, 82, 71, "", true);
    stroke(cr, 206, 160, 206, 836, 1.2, .78);
    if (left_panel)
        draw_left_panel(cr, left_panel);
    corners(cr, 230, 144, 60, 68);
    corners(cr, 1306, 144, -60, 68);
    corners(cr, 230, 816, 60, -68);
    corners(cr, 1306, 816, -60, -68);

    if (live_heading) {
        live_heading_tape(cr, heading_deg);
    } else {
    /* Reference artwork (no heading source). */
    label(cr, 768, 18, 18, "HEADING", .85, true, false);
    triangle(cr, 768, 53, false);
    for (int i = 0; i <= 40; ++i) {
        double x = 477 + i * 14.6;
        bool major = i % 10 == 2;
        stroke(cr, x, 75, x, major ? 93 : 82, major ? 2 : 1.2, major ? .95 : .55);
    }
    for (int i = 0; i < 4; ++i) {
        char number[16];
        snprintf(number, sizeof(number), "%d", 145 + i * 5);
        label(cr, 506 + i * 146, 48, 19, number, .9, true, false);
    }
    }

    /* These are fixed artboard decorations, never video-space coordinates. */
    bool horizontal = grid == HUD_GRID_HORIZONTAL || grid == HUD_GRID_BOTH;
    bool vertical = grid == HUD_GRID_VERTICAL || grid == HUD_GRID_BOTH;
    if (horizontal || vertical) {
        for (int i = -12; i <= 12; ++i) {
            double x = 768 + i * 15.3;
            double y = 480 + i * 16.9;
            bool major = i % 5 == 0;
            if (horizontal)
                stroke(cr, x, 480 - (major ? 8 : 4), x, 480 + (major ? 8 : 4),
                       major ? 2 : 1, .65);
            if (vertical && i >= -8 && i <= 8)
                stroke(cr, 768 - (major ? 8 : 4), y, 768 + (major ? 8 : 4), y,
                       major ? 2 : 1, .65);
        }
        if (vertical) {
            label(cr, 790, 388, 16, "5", .7, false, false);
            label(cr, 790, 558, 16, "5", .7, false, false);
        }
        if (horizontal) {
            label(cr, 614, 502, 16, "10", .7, true, false);
            label(cr, 691, 502, 16, "5", .7, true, false);
            label(cr, 922, 502, 16, "10", .7, true, false);
        }
    }
    if (grid != HUD_GRID_BLANK) {
        if (horizontal || grid == HUD_GRID_CROSSHAIR || grid == HUD_GRID_CIRCLE_CROSSHAIR)
            stroke(cr, 759, 480, 777, 480, 2.1, 1);
        if (vertical || grid == HUD_GRID_CROSSHAIR || grid == HUD_GRID_CIRCLE_CROSSHAIR)
            stroke(cr, 768, 471, 768, 489, 2.1, 1);
        if (grid == HUD_GRID_CIRCLE_CROSSHAIR) {
            cairo_set_source_rgba(cr, .85, .88, .85, .9);
            cairo_set_line_width(cr, 1.5);
            cairo_arc(cr, 768, 480, 22, 0, 6.283185307);
            cairo_stroke(cr);
        }
    }

    if (live_pan_tilt) {
        live_elevation_tape(cr, tilt_deg);
        live_pan_tape(cr, pan_deg);
    } else {
    /* Reference artwork (no fresh drive telemetry). */
    label(cr, 1474, 180, 18, "ELEVATION", .8, true, false);
    for (int i = -14; i <= 14; ++i) {
        double y = 480 - i * 17.15;
        bool major = i % 5 == 0;
        stroke(cr, 1450 - (major ? 9 : 0), y, 1458, y, major ? 2.8 : 1.1,
               major ? .95 : .5);
        if (major) {
            char number[24];
            if (i == 0)
                snprintf(number, sizeof(number), "0\xC2\xB0");
            else
                snprintf(number, sizeof(number), "%+d\xC2\xB0", i);
            label(cr, 1473, y - 11, 18, number, .9, false, false);
        }
    }
    triangle(cr, 1441, 480, true);

    label(cr, 768, 700, 18, "PAN", .85, true, false);
    triangle(cr, 768, 737, false);
    for (int i = -20; i <= 20; ++i) {
        double x = 768 + i * 16.3;
        bool major = i % 5 == 0;
        stroke(cr, x, 765, x, major ? 783 : 773, major ? 2 : 1.1, major ? .95 : .6);
        if (major) {
            char number[24];
            if (i == 0)
                snprintf(number, sizeof(number), "0\xC2\xB0");
            else
                snprintf(number, sizeof(number), "%+d\xC2\xB0", i);
            label(cr, x, 737, 19, number, .9, true, false);
        }
    }
    }
    if (diag) {
        /* draw_gap_status_indicators(): CCE engagement (CMBT blinks while
         * COMBAT is requested but unconfirmed) and the panel launch key. */
        bool show_left = !diag->engagement_blink || (g_get_real_time() / 500000) % 2 == 0;
        if (show_left)
            status_pill(cr, 684, 814, 78, diag->engagement_status,
                        strcmp(diag->engagement_status, "CMBT") == 0);
        status_pill(cr, 775, 814, 78, diag->launch_status,
                    strcmp(diag->launch_status, "ARMD") == 0);
    } else {
        badge(cr, 684, 814, 78, "STBY", false);
        badge(cr, 775, 814, 78, "SAFE", false);
    }
    stroke(cr, 14, 837, 1522, 837, 1.4, .9);
    for (int i = 0; i < 6; ++i)
        stroke(cr, 692 + i * 129, 850, 692 + i * 129, 944, 1.1, .18);

    if (diag && status_band)
        draw_status_band(cr, diag);      /* diagnostics use the same cells */
    else if (diag && bottom)
        draw_bottom_strip(cr, bottom, diag);

    /* Without live services the banner is the fixed reference illustration;
     * with services it carries the video session state. */
    const char *notice = banner ? banner : "Opening RTSP:LOW_LIGHT (14.7s left)";
    if (*notice) {
        /* draw_status_banner(): text wider than the frame less 60 px shrinks
         * to fit, down to font scale 0.4 of the notice's 1.2. */
        double size = 27, width = text_width(cr, size, notice, true);
        if (width > HUD_LOGICAL_WIDTH - 60) {
            size = fmax(27 * 0.4 / 1.2, size * (HUD_LOGICAL_WIDTH - 60) / width);
            width = text_width(cr, size, notice, true);
        }
        double banner_width = fmax(585, width + 40);
        cairo_set_source_rgba(cr, 0, 0, 0, .45);
        /* Reference geometry (x = 476, width 585), widened symmetrically. */
        cairo_rectangle(cr, 476 - (banner_width - 585) / 2, 136, banner_width, 54);
        cairo_fill(cr);
        label(cr, 768, 138 + (27 - size) / 2, size, notice, 1, true, true);
    }
    /* main.py: "VIDEO UNAVAILABLE" in white below the notice while no
     * frame is available. */
    if (video_unavailable) {
        const char *title = "VIDEO UNAVAILABLE";
        double title_width = text_width(cr, 27, title, true);
        double top = *notice ? 190 : 136;
        cairo_set_source_rgba(cr, 0, 0, 0, .45);
        cairo_rectangle(cr, 768 - (title_width + 40) / 2, top, title_width + 40, 50);
        cairo_fill(cr);
        text(cr, 768 - title_width / 2, top + 2, 27, title, 1, 1, 1, true, false, 0);
    }
    if (diag && view != HUD_DIAG_VIEW_OFF)
        draw_detail_view(cr, diag, view);
    cairo_restore(cr);
}

void hud_draw(cairo_t *cr, int width, int height, const AppConfig *config,
              const char *video, HudGridMode grid) {
    /* These parameters remain in the shared display API, but never position
     * or calibrate the reference artwork. Live values stay in diagnostics. */
    (void)config;
    (void)video;
    hud_draw_layer(cr, width, height, grid, NULL, NULL, HUD_DIAG_VIEW_OFF, false, false,
                   false, 0.0, 0.0, false, 0.0, NULL, NULL);
}

const char *hud_diagnostics_view_name(HudDiagnosticsView view) {
    switch (view) {
    case HUD_DIAG_VIEW_SENSORS: return "Sensor Details";
    case HUD_DIAG_VIEW_RADAR: return "Radar List";
    case HUD_DIAG_VIEW_ADSB: return "ADS-B List";
    default: return "Off";
    }
}

/* ---- Live diagnostics: read-only presentation of copied snapshots ---- */

static void state_color(MainLinkState state, double *r, double *g, double *b) {
    switch (state) {
    case MAIN_LINK_OK: *r = .27; *g = .82; *b = .42; break;
    case MAIN_LINK_STALE: *r = 1; *g = .72; *b = .15; break;
    case MAIN_LINK_DISABLED: *r = .45; *g = .48; *b = .5; break;
    default: *r = .94; *g = .26; *b = .28; break;
    }
}

static PangoLayout *text_layout(cairo_t *cr, double size, const char *value,
                                bool bold, bool mono) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_new();
    pango_font_description_set_family(font, mono ? "JetBrains Mono" : "Inter");
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    pango_font_description_set_weight(font, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, value, -1);
    pango_font_description_free(font);
    return layout;
}

static double text_width(cairo_t *cr, double size, const char *value, bool bold) {
    int w, h;
    PangoLayout *layout = text_layout(cr, size, value, bold, false);
    pango_layout_get_pixel_size(layout, &w, &h);
    g_object_unref(layout);
    return w;
}

/* Outlined text (readable over live video), ellipsized to max_width. */
static void text(cairo_t *cr, double x, double y, double size, const char *value,
                 double r, double g, double b, bool bold, bool mono, double max_width) {
    PangoLayout *layout = text_layout(cr, size, value, bold, mono);
    if (max_width > 0) {
        pango_layout_set_width(layout, (int)(max_width * PANGO_SCALE));
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    }
    cairo_move_to(cr, x, y);
    pango_cairo_layout_path(cr, layout);
    cairo_set_source_rgba(cr, 0, 0, 0, .55);
    cairo_set_line_width(cr, 2.2);
    cairo_stroke(cr);
    cairo_move_to(cr, x, y);
    cairo_set_source_rgb(cr, r, g, b);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static void dot(cairo_t *cr, double x, double y, double radius, MainLinkState state) {
    double r, g, b;
    state_color(state, &r, &g, &b);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_arc(cr, x, y, radius, 0, 6.283185307);
    cairo_fill(cr);
}

static void age_text(char *out, size_t size, const MainLinkHealth *link) {
    if (link->state == MAIN_LINK_DISABLED || link->state == MAIN_LINK_ERROR ||
        link->age_sec < 0)
        snprintf(out, size, "%s", main_link_state_name(link->state));
    else
        snprintf(out, size, "%s %.1fs", main_link_state_name(link->state), link->age_sec);
}

static MainLinkState video_link_state(const VmSessionStatus *video) {
    switch (video->state) {
    case VM_SESSION_STREAMING:
        return video->last_frame_age_sec >= 0 && video->last_frame_age_sec <= 1.0
            ? MAIN_LINK_OK : MAIN_LINK_STALE;
    case VM_SESSION_OPENING: return MAIN_LINK_NO_DATA;
    case VM_SESSION_IDLE: return MAIN_LINK_DISABLED;
    default: return MAIN_LINK_ERROR;
    }
}

/* main.py link pills: WCS (fresh WcsStatus), LCS (drive telemetry, or the
 * WcsStatus links.drive_telemetry state when it reports one), CAM (video). */
static void draw_link_badges(cairo_t *cr, const MainDiagnostics *diag, bool labelled) {
    const char *names[3] = {"WCS", "LCS", "CAM"};
    MainLinkState lcs = diag->drive.state;
    if (diag->wcs_fresh && diag->wcs_has_drive_link)
        lcs = diag->wcs_drive_link_ok ? MAIN_LINK_OK : MAIN_LINK_ERROR;
    MainLinkState states[3] = {
        diag->wcs.state == MAIN_LINK_DISABLED ? MAIN_LINK_DISABLED
            : diag->wcs_link_ok ? MAIN_LINK_OK : MAIN_LINK_ERROR,
        lcs,
        diag->video.state == VM_SESSION_STREAMING ? MAIN_LINK_OK : MAIN_LINK_ERROR
    };
    for (int i = 0; i < 3; ++i) {
        double x = 29 + i * 80;
        cairo_set_source_rgba(cr, .1, .15, .16, .65);
        cairo_rectangle(cr, x, 82, 71, 23);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);
        /* Unlabelled boxes are the reference artwork; the dots carry state. */
        if (labelled)
            text(cr, x + 7, 84, 15, names[i], .85, .88, .85, false, false, 0);
        dot(cr, x + 71 - 15, 82 + 11.5, 4.3, states[i]);
    }
}

/* Ink height, which main.py's _measure_text() advances by. */
static int ink_height(cairo_t *cr, double size, const char *value, bool mono) {
    PangoRectangle ink;
    PangoLayout *layout = text_layout(cr, size, value, false, mono);
    pango_layout_get_pixel_extents(layout, &ink, NULL);
    g_object_unref(layout);
    return ink.height;
}

/* draw_hud_panels() left column: its 1792x1024 layout (left_x 48, left_y 170,
 * label 16 px, value 19 px) scaled onto the artboard, left of the divider. */
static void draw_left_panel(cairo_t *cr, const HudLeftPanel *panel) {
    static const char *labels[] = {"RANGE", "TGT SPD", "ELEVATION", "FOV", "MODE",
                                   "TRACKING STATUS", "TRACKING PROFILE"};
    const char *values[] = {panel->range, panel->target_speed, panel->elevation, panel->fov,
                            panel->mode, panel->tracking_status, panel->tracking_profile};
    const double sx = HUD_LOGICAL_WIDTH / 1792.0, sy = HUD_LOGICAL_HEIGHT / 1024.0;
    const double x = round(48 * sx), title_size = fmax(11, round(16 * sy));
    const double value_size = fmax(15, round(19 * sy));
    const double item_gap = fmax(24, round(30 * sy)), label_value_gap = fmax(6, round(8 * sy));
    double y = round(170 * sy);
    for (size_t i = 0; i < G_N_ELEMENTS(labels); ++i) {
        /* TRACKING STATUS turns the health colour when LOCKED. */
        bool locked = i == 5 && g_ascii_strcasecmp(values[i], "LOCKED") == 0;
        double label_h = ink_height(cr, title_size, labels[i], false);
        text(cr, x, y, title_size, labels[i], 168 / 255.0, 174 / 255.0, 170 / 255.0,
             false, false, 0);
        y += label_h + label_value_gap;
        text(cr, x, y, value_size, values[i], (locked ? 95 : 230) / 255.0,
             (locked ? 235 : 232) / 255.0, (locked ? 95 : 230) / 255.0, false, true, 0);
        y += ink_height(cr, value_size, values[i], true) + item_gap;
    }
}

/* ---- Bottom strip: draw_hud_panels() bottom sections ---------------------
 * Python's 1792x1024 layout scaled onto the artboard: 150 px sections from
 * x 71 (ULM 5 wide, then SKR, TGT VEL, MOTION, NAV, WSDS, VIDEO), titles at
 * y 910, rows from 938 every 24, label 14 px, value 15 px at the section's
 * value offset.  The separators are already part of the HUD artwork. */
#define BOTTOM_SX (HUD_LOGICAL_WIDTH / 1792.0)
#define BOTTOM_SY (HUD_LOGICAL_HEIGHT / 1024.0)

static const double hud_text_secondary[3] = {168 / 255.0, 174 / 255.0, 170 / 255.0};
static const double hud_text_primary[3] = {230 / 255.0, 232 / 255.0, 230 / 255.0};

/* Minimal SVG path-data interpreter (M L H V C A Z, absolute and relative),
 * enough for the generated ULM paths. */
static bool svg_numbers(const char **p, double *out, int count) {
    for (int i = 0; i < count; ++i) {
        char *end;
        while (**p == ' ' || **p == ',' || **p == '\n' || **p == '\t' || **p == '\r') ++*p;
        out[i] = g_ascii_strtod(*p, &end);
        if (end == *p) return false;
        *p = end;
    }
    return true;
}

/* SVG elliptical arc, endpoint to centre parameterisation (SVG 1.1 F.6.5). */
static void svg_arc(cairo_t *cr, double x1, double y1, double rx, double ry, double phi_deg,
                    bool large, bool sweep, double x2, double y2) {
    rx = fabs(rx);
    ry = fabs(ry);
    if (rx == 0 || ry == 0 || (x1 == x2 && y1 == y2)) {
        cairo_line_to(cr, x2, y2);
        return;
    }
    double phi = phi_deg * G_PI / 180, c = cos(phi), s = sin(phi);
    double dx = (x1 - x2) / 2, dy = (y1 - y2) / 2;
    double x1p = c * dx + s * dy, y1p = -s * dx + c * dy;
    double lambda = x1p * x1p / (rx * rx) + y1p * y1p / (ry * ry);
    if (lambda > 1) {
        rx *= sqrt(lambda);
        ry *= sqrt(lambda);
    }
    double num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p;
    double den = rx * rx * y1p * y1p + ry * ry * x1p * x1p;
    double coef = (large != sweep ? 1 : -1) * sqrt(fmax(0, num / den));
    double cxp = coef * rx * y1p / ry, cyp = -coef * ry * x1p / rx;
    double cx = c * cxp - s * cyp + (x1 + x2) / 2, cy = s * cxp + c * cyp + (y1 + y2) / 2;
    double t1 = atan2((y1p - cyp) / ry, (x1p - cxp) / rx);
    double dt = atan2((-y1p - cyp) / ry, (-x1p - cxp) / rx) - t1;
    if (sweep && dt < 0) dt += 2 * G_PI;
    else if (!sweep && dt > 0) dt -= 2 * G_PI;
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_rotate(cr, phi);
    cairo_scale(cr, rx, ry);
    if (sweep) cairo_arc(cr, 0, 0, 1, t1, t1 + dt);
    else cairo_arc_negative(cr, 0, 0, 1, t1, t1 + dt);
    cairo_restore(cr);
}

static void svg_path(cairo_t *cr, const char *d) {
    const char *p = d;
    char cmd = 0;
    double x = 0, y = 0, start_x = 0, start_y = 0, v[7];
    for (;;) {
        while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\t' || *p == '\r') ++p;
        if (!*p) return;
        if (g_ascii_isalpha(*p) && *p != 'e' && *p != 'E') {
            cmd = *p++;
            if (cmd == 'z' || cmd == 'Z') {
                cairo_close_path(cr);
                x = start_x;
                y = start_y;
                continue;
            }
        }
        bool rel = g_ascii_islower(cmd);
        double ox = rel ? x : 0, oy = rel ? y : 0;
        switch (g_ascii_toupper(cmd)) {
        case 'M':
            if (!svg_numbers(&p, v, 2)) return;
            x = start_x = ox + v[0];
            y = start_y = oy + v[1];
            cairo_move_to(cr, x, y);
            cmd = rel ? 'l' : 'L';          /* further pairs are implicit lineto */
            break;
        case 'L':
            if (!svg_numbers(&p, v, 2)) return;
            x = ox + v[0];
            y = oy + v[1];
            cairo_line_to(cr, x, y);
            break;
        case 'H':
            if (!svg_numbers(&p, v, 1)) return;
            x = ox + v[0];
            cairo_line_to(cr, x, y);
            break;
        case 'V':
            if (!svg_numbers(&p, v, 1)) return;
            y = oy + v[0];
            cairo_line_to(cr, x, y);
            break;
        case 'C':
            if (!svg_numbers(&p, v, 6)) return;
            cairo_curve_to(cr, ox + v[0], oy + v[1], ox + v[2], oy + v[3], ox + v[4], oy + v[5]);
            x = ox + v[4];
            y = oy + v[5];
            break;
        case 'A':
            if (!svg_numbers(&p, v, 7)) return;
            svg_arc(cr, x, y, v[0], v[1], v[2], v[3] != 0, v[4] != 0, ox + v[5], oy + v[6]);
            x = ox + v[5];
            y = oy + v[6];
            break;
        default:
            return;
        }
    }
}

/* Generated paths come as literal pieces; each is joined once and kept. */
static void ulm_svg_path(cairo_t *cr, const char *const *pieces) {
    static const char *const *keys[3];
    static char *joined[3];
    size_t slot = 0;
    while (slot < 3 && keys[slot] && keys[slot] != pieces) ++slot;
    if (slot == 3) return;
    if (!keys[slot]) {
        keys[slot] = pieces;
        joined[slot] = g_strjoinv(" ", (char **)pieces);
    }
    cairo_save(cr);
    cairo_scale(cr, 0.26458333, 0.26458333);    /* the paths' transform */
    cairo_new_path(cr);
    svg_path(cr, joined[slot]);
    cairo_restore(cr);                          /* path keeps device coordinates */
}

/* _ulm_state_fill() */
static void ulm_state_fill(const char *status, bool misfire_visible, double rgb[3]) {
    double r = 255, g = 255, b = 255;
    if (g_ascii_strcasecmp(status, "AVL") == 0) { g = 140; b = 0; }
    else if (g_ascii_strcasecmp(status, "ACTIVE") == 0) { r = 95; g = 235; b = 95; }
    else if (g_ascii_strcasecmp(status, "MISFIRE") == 0 && misfire_visible) { g = 48; b = 48; }
    rgb[0] = r / 255;
    rgb[1] = g / 255;
    rgb[2] = b / 255;
}

/* _build_ulm_tile_rgba(): assets/ulm.svg in its viewBox units.  main.py
 * blanks the tier title and slot labels, recolours the two status circles
 * (path1072 left, path1072-7 right) and writes the BCU count (text1142). */
static void ulm_tile(cairo_t *cr, const double left[3], const double right[3], const char *bcu) {
    cairo_save(cr);
    cairo_translate(cr, -38.930483, -100.45748);
    ulm_svg_path(cr, ULM_OUTLINE_PATH);
    cairo_set_source_rgb(cr, 0x1a / 255.0, 0x5f / 255.0, 0xb4 / 255.0);
    cairo_set_line_width(cr, 0.386392 * 0.26458333);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_stroke(cr);
    cairo_new_path(cr);
    cairo_arc(cr, 50.270832, 120.45757, 10.392954, 0, 2 * G_PI);
    cairo_set_source_rgb(cr, left[0], left[1], left[2]);
    cairo_fill(cr);
    cairo_arc(cr, 124.1467, 120.45757, 10.392954, 0, 2 * G_PI);
    cairo_set_source_rgb(cr, right[0], right[1], right[2]);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0xec / 255.0, 0xec / 255.0, 0xec / 255.0);
    ulm_svg_path(cr, ULM_LOBE_A_PATH);
    cairo_fill(cr);
    ulm_svg_path(cr, ULM_LOBE_B_PATH);
    cairo_fill(cr);
    if (bcu && *bcu) {
        PangoLayout *layout = pango_cairo_create_layout(cr);
        PangoFontDescription *font = pango_font_description_from_string("Franklin Gothic Heavy Heavy Italic");
        PangoRectangle logical;
        pango_font_description_set_absolute_size(font, 14.1111 * PANGO_SCALE);
        pango_layout_set_font_description(layout, font);
        pango_layout_set_text(layout, bcu, -1);
        pango_layout_get_extents(layout, NULL, &logical);
        double baseline = pango_layout_get_baseline(layout) / (double)PANGO_SCALE;
        cairo_move_to(cr, 87.105408 - logical.width / (2.0 * PANGO_SCALE), 125.31516 - baseline);
        cairo_set_source_rgb(cr, 0, 0, 0);       /* the SVG text has no fill: black */
        pango_cairo_show_layout(cr, layout);
        pango_font_description_free(font);
        g_object_unref(layout);
    }
    cairo_restore(cr);
}

/* The tile's ink bounds: main.py crops each rendered tile to its alpha. */
static void ulm_tile_bounds(double *x, double *y, double *w, double *h) {
    static double bounds[4];
    static bool ready;
    if (!ready) {
        static const double grey[3] = {1, 1, 1};
        cairo_surface_t *recording = cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
        cairo_t *cr = cairo_create(recording);
        ulm_tile(cr, grey, grey, NULL);
        cairo_destroy(cr);
        cairo_recording_surface_ink_extents(recording, &bounds[0], &bounds[1], &bounds[2], &bounds[3]);
        cairo_surface_destroy(recording);
        ready = true;
    }
    *x = bounds[0];
    *y = bounds[1];
    *w = fmax(1e-6, bounds[2]);
    *h = fmax(1e-6, bounds[3]);
}

static const char *named_status(const MainNamedStatus *items, size_t count, const char *label,
                                 const char *fallback) {
    for (size_t i = 0; i < count; ++i)
        if (g_ascii_strcasecmp(items[i].label, label) == 0) return items[i].status;
    return fallback;
}

/* Text centred on (cx, cy) by its ink box, like _draw_ulm_centered_text(). */
static void centered_text(cairo_t *cr, double cx, double cy, const char *family, double size,
                          const char *value, const double rgb[3], double alpha, bool outline_only) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_new();
    PangoRectangle ink;
    pango_font_description_set_family(font, family);
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    pango_font_description_set_weight(font, PANGO_WEIGHT_MEDIUM);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, value, -1);
    pango_layout_get_pixel_extents(layout, &ink, NULL);
    cairo_move_to(cr, cx - ink.width / 2.0 - ink.x, cy - ink.height / 2.0 - ink.y);
    cairo_set_source_rgba(cr, rgb[0], rgb[1], rgb[2], alpha);
    if (outline_only) {
        pango_cairo_layout_path(cr, layout);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    } else {
        pango_cairo_show_layout(cr, layout);
    }
    pango_font_description_free(font);
    g_object_unref(layout);
}

static double ink_width(cairo_t *cr, const char *family, double size, const char *value) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_new();
    PangoRectangle ink;
    pango_font_description_set_family(font, family);
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, value, -1);
    pango_layout_get_pixel_extents(layout, &ink, NULL);
    pango_font_description_free(font);
    g_object_unref(layout);
    return ink.width;
}

/* _build_ulm_section_patch(): tiles in two columns (Second/First Right on
 * the left, Second/First Left on the right) with the BCU Life timer between. */
static void draw_ulm_section(cairo_t *cr, const HudBottomStrip *bottom,
                             const MainCceStatuses *cce, double x0, double y0, double width,
                             double height) {
    /* Index order of bottom->ulm_enabled: First_Left, First_Right, Second_Left, Second_Right. */
    static const char *const left_labels[4] = {"M1.4", "M1.1", "M2.4", "M2.1"};
    static const char *const right_labels[4] = {"M1.2", "M1.3", "M2.2", "M2.3"};
    static const char *const bcu_groups[4] = {"BTM_LFT", "BTM_RGHT", "TOP_LFT", "TOP_RGHT"};
    static const int columns[2][2] = {{3, 1}, {2, 0}};
    if (!(bottom->ulm_enabled[0] || bottom->ulm_enabled[1] || bottom->ulm_enabled[2] ||
          bottom->ulm_enabled[3]))
        return;
    double bx, by, bw, bh;
    ulm_tile_bounds(&bx, &by, &bw, &bh);
    const double aspect = bw / bh;
    const double col_gap = fmin(25 * BOTTOM_SX, width - 2);
    const double row_gap = fmin(20, fmax(1, round(height * 0.01)));
    const double tile_h = fmax(1, (height - row_gap) / 2);
    struct { int tier; double y, h; char anchor; } tiles[2][2];
    int tile_count[2] = {0, 0}, column_count = 0;
    double desired[2] = {0, 0};
    for (int c = 0; c < 2; ++c) {
        int enabled[2], n = 0;
        for (int t = 0; t < 2; ++t)
            if (bottom->ulm_enabled[columns[c][t]]) enabled[n++] = columns[c][t];
        if (n == 0) continue;
        int k = column_count++;
        if (n == 1) {
            tiles[k][0].tier = enabled[0];
            tiles[k][0].y = 0;
            tiles[k][0].h = height;
            tiles[k][0].anchor = 's';
        } else {
            tiles[k][0].tier = columns[c][0];
            tiles[k][0].y = 0;
            tiles[k][0].h = tile_h;
            tiles[k][0].anchor = 't';
            tiles[k][1].tier = columns[c][1];
            tiles[k][1].y = tile_h + row_gap;
            tiles[k][1].h = tile_h;
            tiles[k][1].anchor = 'b';
        }
        tile_count[k] = n;
        for (int t = 0; t < n; ++t) desired[k] = fmax(desired[k], tiles[k][t].h * aspect);
    }
    double available = fmax(1, width - (column_count - 1) * col_gap);
    double width_scale = fmin(1.0, available / fmax(1, desired[0] + desired[1]));
    double column_width[2] = {0, 0}, column_scale[2] = {1, 1};
    for (int k = 0; k < column_count; ++k) {
        column_width[k] = fmax(1, round(desired[k] * width_scale));
        column_scale[k] = column_width[k] / fmax(1, desired[k]);
    }

    /* BCU Life timer block. */
    const double title_size = fmax(11, 16 * BOTTOM_SY);
    const double label_size = fmax(10, title_size);
    const double value_size = fmax(18, fmax(36, 58 * BOTTOM_SY));
    char timer_text[16];
    if (bottom->bcu_timer_active)
        g_snprintf(timer_text, sizeof(timer_text), "%d", (int)ceil(bottom->bcu_timer_remaining_sec));
    else
        g_strlcpy(timer_text, "27", sizeof(timer_text));
    double timer_block = fmax(ink_width(cr, "Inter", label_size, "BCU Life"),
                              ink_width(cr, "ASTERA", value_size, timer_text) + 2) +
                         fmax(16, round(width * 0.02));
    double column_x[2], timer_cx;
    if (column_count >= 2) {
        double total = column_width[0] + col_gap + timer_block + col_gap + column_width[1];
        double start = fmax(0, round((width - total) / 2));
        column_x[0] = start;
        column_x[1] = start + column_width[0] + col_gap + timer_block + col_gap;
        timer_cx = start + column_width[0] + col_gap + timer_block / 2;
    } else {
        column_x[0] = 0;
        timer_cx = width / 2;
    }

    for (int k = 0; k < column_count; ++k) {
        for (int t = 0; t < tile_count[k]; ++t) {
            int tier = tiles[k][t].tier;
            double fitted_h = tiles[k][t].h * column_scale[k];
            double fitted_w = tiles[k][t].h * aspect * column_scale[k];
            double tile_y = tiles[k][t].anchor == 't' ? tiles[k][t].y
                : tiles[k][t].anchor == 'b' ? tiles[k][t].y + fmax(0, tiles[k][t].h - fitted_h)
                : tiles[k][t].y + fmax(0, (tiles[k][t].h - fitted_h) / 2);
            double left[3], right[3];
            ulm_state_fill(named_status(cce->article_statuses, cce->article_count,
                                        left_labels[tier], "NONE"), bottom->misfire_visible, left);
            ulm_state_fill(named_status(cce->article_statuses, cce->article_count,
                                        right_labels[tier], "NONE"), bottom->misfire_visible, right);
            cairo_save(cr);
            cairo_translate(cr, x0 + column_x[k], y0 + tile_y);
            cairo_scale(cr, fitted_w / bw, fitted_h / bh);
            cairo_translate(cr, -bx, -by);
            ulm_tile(cr, left, right,
                     named_status(cce->bcu_statuses, cce->bcu_count, bcu_groups[tier], "----"));
            cairo_restore(cr);
        }
    }

    /* Label above value, centred as a block in the section height. */
    double label_h = ink_height(cr, label_size, "BCU Life", false);
    double value_h = 0.72 * value_size;
    double block_gap = fmax(4, round(height * 0.035));
    double origin_y = fmax(0, round((height - (label_h + block_gap + value_h)) / 2));
    double label_cy = y0 + origin_y + label_h / 2;
    double value_cy = y0 + origin_y + label_h + block_gap + value_h / 2;
    if (bottom->bcu_timer_active) {
        double ratio = fmin(1, fmax(0, bottom->bcu_timer_remaining_sec / 27.0));
        double rgb[3] = {1 - ratio, 235 * ratio / 255, 80 * ratio / 255};
        centered_text(cr, x0 + timer_cx, label_cy, "Inter", label_size, "BCU Life",
                      hud_text_secondary, 225 / 255.0, false);
        centered_text(cr, x0 + timer_cx, value_cy, "ASTERA", value_size, timer_text, rgb, 1, false);
    } else {
        centered_text(cr, x0 + timer_cx, label_cy, "Inter", label_size, "BCU Life",
                      hud_text_secondary, 110 / 255.0, false);
        centered_text(cr, x0 + timer_cx, value_cy, "ASTERA", value_size, timer_text,
                      hud_text_secondary, 70 / 255.0, true);
    }
}

static void bottom_section(cairo_t *cr, int index, double value_offset, const char *title,
                           const char *const *labels, const char *const *values, size_t rows) {
    double x = (71 + 150 * index) * BOTTOM_SX;
    const double *grey = hud_text_secondary, *white = hud_text_primary;
    text(cr, x, 910 * BOTTOM_SY, 15 * BOTTOM_SY, title, grey[0], grey[1], grey[2], false, false, 0);
    for (size_t i = 0; i < rows; ++i) {
        double y = (938 + 24 * i) * BOTTOM_SY;
        text(cr, x, y, 14 * BOTTOM_SY, labels[i], grey[0], grey[1], grey[2], false, false, 0);
        if (values[i] && *values[i])
            text(cr, x + value_offset * BOTTOM_SX, y, 15 * BOTTOM_SY, values[i], white[0],
                 white[1], white[2], false, true, 0);
    }
}

static void draw_bottom_strip(cairo_t *cr, const HudBottomStrip *bottom,
                              const MainDiagnostics *diag) {
    static const char *const skr_rows[] = {"TGT SPD", "CHASE", "HEAT FIL"};
    static const char *const vel_rows[] = {"HOR", "VER", "SLIP"};
    static const char *const wsds_rows[] = {"WIND SPD", "WIND DIR"};
    static const char *const video_rows[] = {"SRC", "FPS", "RES"};
    const char *skr[3] = {bottom->skr[0], bottom->skr[1], bottom->skr[2]};
    const char *vel[3] = {bottom->tgt_vel[0], bottom->tgt_vel[1], bottom->tgt_vel[2]};
    const char *wsds[2] = {bottom->wsds[0], bottom->wsds[1]};
    const char *video[3] = {bottom->video[0], bottom->video[1], bottom->video[2]};
    draw_ulm_section(cr, bottom, &diag->cce_statuses, 71 * BOTTOM_SX, 910 * BOTTOM_SY,
                     750 * BOTTOM_SX, (1024 - 910 - 14) * BOTTOM_SY);
    bottom_section(cr, 5, 72, "SKR", skr_rows, skr, 3);
    bottom_section(cr, 6, 44, "TGT VEL", vel_rows, vel, 3);
    for (size_t k = 0; k < 2; ++k) {         /* [imu_hud] primary (MOTION), secondary (NAV) */
        const MainDiagImuHud *imu = &diag->imu_hud[k];
        const char *labels[MAIN_DIAG_IMU_HUD_ROWS], *values[MAIN_DIAG_IMU_HUD_ROWS];
        for (size_t i = 0; i < imu->row_count; ++i) {
            labels[i] = imu->labels[i];
            values[i] = imu->values[i];
        }
        bottom_section(cr, 7 + (int)k, k == 0 ? 52 : 44, imu->title, labels, values,
                       imu->row_count);
    }
    bottom_section(cr, 9, 78, "WSDS", wsds_rows, wsds, 2);
    bottom_section(cr, 10, 66, "VIDEO", video_rows, video, 3);
}

static void status_cell(cairo_t *cr, double x, double width, const char *title,
                        const MainLinkHealth *link, const char *line1, const char *line2) {
    char state[48];
    age_text(state, sizeof(state), link);
    text(cr, x + 8, 846, 13, title, .62, .66, .63, false, false, width - 12);
    dot(cr, x + 14, 876, 4.5, link->state);
    text(cr, x + 24, 866, 15, state, .9, .92, .9, true, false, width - 30);
    text(cr, x + 8, 888, 13, line1, .85, .87, .85, false, true, width - 12);
    text(cr, x + 8, 908, 13, line2, .85, .87, .85, false, true, width - 12);
}

static void draw_status_band(cairo_t *cr, const MainDiagnostics *diag) {
    const VmSessionStatus *video = &diag->video;
    char a[96], b[96], c[160];

    /* Video block in the free area left of the reference cells; backed so it
     * stays legible over the light splash or bright video. */
    cairo_set_source_rgba(cr, .02, .05, .07, .6);
    cairo_rectangle(cr, 20, 842, 664, 104);
    cairo_fill(cr);
    text(cr, 30, 846, 13, "VIDEO", .62, .66, .63, false, false, 0);
    dot(cr, 36, 876, 4.5, video_link_state(video));
    snprintf(c, sizeof(c), "%s  %s", video_session_state_name(video->state),
             video->label[0] ? video->label : "-");
    text(cr, 46, 866, 15, c, .9, .92, .9, true, false, 620);
    if (video->width > 0)
        snprintf(a, sizeof(a), "%dx%d  %.1f fps  frames %llu", video->width, video->height,
                 video->measured_fps, (unsigned long long)video->frames);
    else
        snprintf(a, sizeof(a), "no frame  frames %llu", (unsigned long long)video->frames);
    text(cr, 30, 888, 13, a, .85, .87, .85, false, true, 640);
    snprintf(b, sizeof(b), "opens %u  open fail %u  stream fail %u",
             video->open_attempts, video->open_failures, video->stream_failures);
    text(cr, 30, 908, 13, b, .85, .87, .85, false, true, 640);
    text(cr, 30, 926, 12, video->message, .7, .73, .7, false, false, 640);

    /* Cells between the reference separators (x = 692 + i * 129). */
    if (diag->camera_valid)
        snprintf(a, sizeof(a), "P%+.2f T%+.2f", diag->camera_pan_deg, diag->camera_tilt_deg);
    else
        snprintf(a, sizeof(a), "--");
    if (diag->camera_valid && diag->camera_lrf_range_m > 0)
        snprintf(b, sizeof(b), "LRF %.0fm", diag->camera_lrf_range_m);
    else
        snprintf(b, sizeof(b), "rx %llu", (unsigned long long)diag->camera.rx_count);
    status_cell(cr, 692, 129, "CAM TLM", &diag->camera, a, b);

    if (diag->imu_valid && diag->imu_has_attitude)
        snprintf(a, sizeof(a), "H%05.1f P%+.1f", diag->imu_heading_deg, diag->imu_pitch_deg);
    else
        snprintf(a, sizeof(a), "--");
    if (diag->imu_valid && diag->imu_has_position)
        snprintf(b, sizeof(b), "%.4f,%.4f", diag->imu_lat_deg, diag->imu_lon_deg);
    else if (diag->imu_valid)
        snprintf(b, sizeof(b), "NO GPS");
    else
        snprintf(b, sizeof(b), "rx %llu", (unsigned long long)diag->imu.rx_count);
    status_cell(cr, 821, 129, "IMU", &diag->imu, a, b);

    if (diag->drive_valid) {
        snprintf(a, sizeof(a), "PAN %+.2f", diag->drive_pan_deg);
        snprintf(b, sizeof(b), "TLT %+.2f", diag->drive_tilt_deg);
    } else {
        snprintf(a, sizeof(a), "--");
        snprintf(b, sizeof(b), "rx %llu", (unsigned long long)diag->drive.rx_count);
    }
    status_cell(cr, 950, 129, "DRIVE TLM", &diag->drive, a, b);

    snprintf(a, sizeof(a), "IN %zu ACT %zu", diag->panel_input_count, diag->panel_active_count);
    snprintf(b, sizeof(b), "rx %llu", (unsigned long long)diag->panel.rx_count);
    status_cell(cr, 1079, 129, "PANEL", &diag->panel, a, b);

    snprintf(a, sizeof(a), "TRACKS %zu", diag->radar_total);
    snprintf(b, sizeof(b), "err %llu", (unsigned long long)diag->radar.error_count);
    status_cell(cr, 1208, 129, "RADAR", &diag->radar, a, b);

    snprintf(a, sizeof(a), "AIRCRAFT %zu", diag->adsb_total);
    snprintf(b, sizeof(b), "rx %llu", (unsigned long long)diag->adsb.rx_count);
    status_cell(cr, 1337, 185, "ADS-B", &diag->adsb, a, b);
}

static void panel_frame(cairo_t *cr, const char *title) {
    cairo_set_source_rgba(cr, .02, .05, .07, .82);
    cairo_rectangle(cr, 24, 228, 620, 594);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, .47, .51, .53, .9);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, 24.5, 228.5, 619, 593);
    cairo_stroke(cr);
    text(cr, 38, 236, 17, title, .95, .96, .95, true, false, 590);
}

static void link_row(cairo_t *cr, double y, const char *name, const MainLinkHealth *link) {
    char line[160], age[48];
    dot(cr, 44, y + 9, 4.5, link->state);
    age_text(age, sizeof(age), link);
    snprintf(line, sizeof(line), "%-6s %-14s rx %-8llu err %llu", name, age,
             (unsigned long long)link->rx_count, (unsigned long long)link->error_count);
    text(cr, 56, y, 13, line, .88, .9, .88, false, true, 576);
    if (link->detail[0])
        text(cr, 56, y + 17, 12, link->detail, .66, .7, .66, false, false, 576);
}

static void draw_sensor_view(cairo_t *cr, const MainDiagnostics *diag) {
    char line[200];
    const VmSessionStatus *video = &diag->video;
    double y = 268;
    MainLinkHealth video_link = {0};
    panel_frame(cr, "SENSOR DIAGNOSTICS  (read-only)");
    video_link.state = video_link_state(video);
    video_link.age_sec = video->last_frame_age_sec;
    video_link.rx_count = video->frames;
    video_link.error_count = video->open_failures + video->stream_failures;
    snprintf(video_link.detail, sizeof(video_link.detail), "%.95s", video->message);
    link_row(cr, y, "VIDEO", &video_link);
    link_row(cr, y += 34, "CAM", &diag->camera);
    link_row(cr, y += 34, "IMU", &diag->imu);
    link_row(cr, y += 34, "DRIVE", &diag->drive);
    link_row(cr, y += 34, "PANEL", &diag->panel);
    link_row(cr, y += 34, "WCS", &diag->wcs);
    link_row(cr, y += 34, "CCE", &diag->cce);
    link_row(cr, y += 34, "JOY", &diag->joystick);
    link_row(cr, y += 34, "TRKTX", &diag->tracker_publish);
    link_row(cr, y += 34, "RADAR", &diag->radar);
    link_row(cr, y += 34, "ADS-B", &diag->adsb);
    y += 42;

    if (diag->camera_valid)
        snprintf(line, sizeof(line), "CAM  pan %+.3f  tilt %+.3f  LRF %.0f m  FOV D%.2f L%.2f T%.2f",
                 diag->camera_pan_deg, diag->camera_tilt_deg, diag->camera_lrf_range_m,
                 diag->camera_day_fov_deg, diag->camera_low_light_fov_deg,
                 diag->camera_thermal_fov_deg);
    else
        snprintf(line, sizeof(line), "CAM  no fresh telemetry");
    text(cr, 38, y, 13, line, .85, .87, .85, false, true, 596);
    y += 20;
    if (diag->imu_valid && diag->imu_has_attitude)
        snprintf(line, sizeof(line), "IMU  roll %+.2f  pitch %+.2f  heading %.2f",
                 diag->imu_roll_deg, diag->imu_pitch_deg, diag->imu_heading_deg);
    else
        snprintf(line, sizeof(line), "IMU  %s",
                 diag->imu_valid ? "attitude fields missing" : "no fresh telemetry");
    text(cr, 38, y, 13, line, .85, .87, .85, false, true, 596);
    y += 20;
    if (diag->imu_valid && diag->imu_has_position)
        snprintf(line, sizeof(line), "GPS  %.6f, %.6f  alt %.1f m",
                 diag->imu_lat_deg, diag->imu_lon_deg, diag->imu_alt_m);
    else
        snprintf(line, sizeof(line), "GPS  no fix");
    text(cr, 38, y, 13, line, .85, .87, .85, false, true, 596);
    y += 20;
    if (diag->drive_valid)
        snprintf(line, sizeof(line), "DRV  pan %+.3f  tilt %+.3f",
                 diag->drive_pan_deg, diag->drive_tilt_deg);
    else
        snprintf(line, sizeof(line), "DRV  no fresh telemetry");
    text(cr, 38, y, 13, line, .85, .87, .85, false, true, 596);
    y += 20;
    snprintf(line, sizeof(line), "WCS  %s  profile %s  drive tracking %s  %s/%s",
             diag->wcs_tracking_status, diag->wcs_tracking_profile,
             diag->wcs_drive_tracking_active ? "YES" : "NO", diag->engagement_status,
             diag->launch_status);
    text(cr, 38, y, 13, line, .85, .87, .85, false, true, 596);
    y += 20;
    snprintf(line, sizeof(line), "JOY  %zu buttons  pressed: %s", diag->joystick_button_count,
             diag->joystick_pressed[0] ? diag->joystick_pressed : "none");
    text(cr, 38, y, 13, line, .85, .87, .85, false, true, 596);
    y += 26;
    snprintf(line, sizeof(line), "PANEL INPUTS  %zu reported, %zu active",
             diag->panel_input_count, diag->panel_active_count);
    text(cr, 38, y, 13, line, .62, .66, .63, false, false, 596);
    y += 20;
    for (size_t i = 0; i < diag->panel_listed && y < 800; ++i) {
        const MainDiagPanelInput *input = &diag->panel_inputs[i];
        snprintf(line, sizeof(line), "%3d %-20s %d", input->id, input->name, input->value);
        text(cr, 38 + (i % 2) * 300, y, 12, line, .85, .87, .85, false, true, 290);
        if (i % 2 == 1)
            y += 17;
    }
}

static void draw_track_view(cairo_t *cr, const char *title, const MainLinkHealth *link,
                            const MainDiagTrack *tracks, size_t listed, size_t total,
                            bool own_position) {
    char line[200], age[48];
    double y = 268;
    panel_frame(cr, title);
    dot(cr, 44, y + 9, 4.5, link->state);
    age_text(age, sizeof(age), link);
    snprintf(line, sizeof(line), "%s   rx %llu   err %llu", age,
             (unsigned long long)link->rx_count, (unsigned long long)link->error_count);
    text(cr, 56, y, 13, line, .88, .9, .88, false, true, 576);
    y += 20;
    if (link->detail[0]) {
        text(cr, 38, y, 12, link->detail, .66, .7, .66, false, false, 590);
        y += 20;
    }
    y += 6;
    text(cr, 38, y, 13, "ID         NAME            RANGE    BRG    ALT m    AGE",
         .62, .66, .63, false, true, 596);
    y += 22;
    if (listed == 0)
        text(cr, 38, y, 14, link->state == MAIN_LINK_DISABLED ? "Disabled in configuration."
             : "No records.", .8, .82, .8, false, false, 590);
    for (size_t i = 0; i < listed; ++i, y += 22) {
        const MainDiagTrack *t = &tracks[i];
        char range[24] = "--", bearing[16] = "--", altitude[24] = "--";
        if (t->has_range) {
            snprintf(range, sizeof(range), "%.2fkm", t->range_km);
            snprintf(bearing, sizeof(bearing), "%.1f", t->bearing_deg);
        }
        if (t->has_altitude)
            snprintf(altitude, sizeof(altitude), "%.0f", t->altitude_m);
        snprintf(line, sizeof(line), "%-10.10s %-12.12s %9s %6s %8s %5.1fs%s", t->id, t->label,
                 range, bearing, altitude, t->age_sec, t->stale ? " STALE" : "");
        text(cr, 38, y, 13, line, t->stale ? 1 : .88, t->stale ? .72 : .9,
             t->stale ? .15 : .88, false, true, 596);
    }
    snprintf(line, sizeof(line), "Showing %zu of %zu.  %s", listed, total,
             own_position ? "Range/bearing from configured nav_override position."
                          : "Range/bearing unavailable: no configured own position.");
    text(cr, 38, 796, 12, line, .66, .7, .66, false, false, 596);
}

static void draw_detail_view(cairo_t *cr, const MainDiagnostics *diag, HudDiagnosticsView view) {
    switch (view) {
    case HUD_DIAG_VIEW_SENSORS:
        draw_sensor_view(cr, diag);
        break;
    case HUD_DIAG_VIEW_RADAR:
        draw_track_view(cr, "RADAR RECORDS  (independent, read-only)", &diag->radar,
                        diag->radar_tracks, diag->radar_listed, diag->radar_total,
                        diag->own_position_configured);
        break;
    case HUD_DIAG_VIEW_ADSB:
        draw_track_view(cr, "ADS-B AIRCRAFT  (independent, read-only)", &diag->adsb,
                        diag->adsb_tracks, diag->adsb_listed, diag->adsb_total,
                        diag->own_position_configured);
        break;
    default:
        break;
    }
}

static void reference_background(const HudScene *app, cairo_t *cr, int width, int height) {
    const double scale = fmin(width / HUD_LOGICAL_WIDTH, height / HUD_LOGICAL_HEIGHT);
    cairo_set_source_rgb(cr, .024, .071, .098);
    cairo_paint(cr);
    if (scale <= 0) return;
    cairo_save(cr);
    cairo_translate(cr, (width - HUD_LOGICAL_WIDTH * scale) / 2,
                        (height - HUD_LOGICAL_HEIGHT * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_rectangle(cr, 0, 0, HUD_LOGICAL_WIDTH, HUD_LOGICAL_HEIGHT);
    cairo_clip(cr);
    cairo_pattern_t *gray = cairo_pattern_create_linear(0, 0, 661, 0);
    cairo_pattern_add_color_stop_rgb(gray, 0, 1, 1, 1);
    cairo_pattern_add_color_stop_rgb(gray, 1, .75, .755, .755);
    cairo_set_source(cr, gray);
    cairo_rectangle(cr, 0, 0, 661, HUD_LOGICAL_HEIGHT);
    cairo_fill(cr);
    cairo_pattern_destroy(gray);
    cairo_save(cr);
    cairo_rectangle(cr, 0, 40, 661, 870);
    cairo_clip(cr);
    cairo_translate(cr, -16, 40);
    cairo_scale(cr, .84, .84);
    gdk_cairo_set_source_pixbuf(cr, app->background, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_save(cr);
    cairo_rectangle(cr, 780, 420, 624, 120);
    cairo_clip(cr);
    cairo_translate(cr, 780 - 975 * .8, 420 - 465 * .8);
    cairo_scale(cr, .8, .8);
    gdk_cairo_set_source_pixbuf(cr, app->background, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_restore(cr);
}

/* ADS-B PPI scope (adsb_tracker render_ppi_overlay layout) on the artboard:
 * outer circle, range rings, north tick + "N", cross lines, aircraft dots
 * coloured by altitude, squawk labels and the status line, all at the
 * configured opacity.  The target generator marker uses the same geometry. */
static void ppi_grey(cairo_t *cr, double level, double alpha) {
    cairo_set_source_rgba(cr, level / 255.0, level / 255.0, level / 255.0, alpha);
}
static void draw_ppi_layer(const AdsbPpiScene *ppi, const HudTargetGenerator *target,
                           cairo_t *cr, int width, int height) {
    const double scale = fmin(width / HUD_LOGICAL_WIDTH, height / HUD_LOGICAL_HEIGHT);
    const double a = ppi->opacity;
    const double cx = ppi->center_x, cy = ppi->center_y, r = ppi->radius_px;
    if (scale <= 0 || !ppi->enabled || a <= 0) return;
    cairo_save(cr);
    cairo_translate(cr, (width - HUD_LOGICAL_WIDTH * scale) / 2,
                        (height - HUD_LOGICAL_HEIGHT * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_rectangle(cr, 0, 0, HUD_LOGICAL_WIDTH, HUD_LOGICAL_HEIGHT);
    cairo_clip(cr);
    cairo_set_line_width(cr, 1);
    ppi_grey(cr, 80, a);
    cairo_arc(cr, cx, cy, r, 0, 6.283185307);
    cairo_stroke(cr);
    ppi_grey(cr, 50, a);
    for (int ring = 0; ring < ppi->ring_count; ++ring) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, cy, ppi->ring_radius_px[ring], 0, 6.283185307);
    }
    cairo_stroke(cr);
    ppi_grey(cr, 90, a);
    cairo_set_line_width(cr, 2);
    cairo_move_to(cr, cx, cy - r);
    cairo_line_to(cr, cx, cy - r + 12);
    cairo_stroke(cr);
    ppi_grey(cr, 60, a);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, cx - r, cy);
    cairo_line_to(cr, cx + r, cy);
    cairo_move_to(cr, cx, cy - r);
    cairo_line_to(cr, cx, cy + r);
    cairo_stroke(cr);
    cairo_push_group(cr);
    text(cr, cx - 6, cy - r - 22, 14, "N", .47, .47, .47, false, false, 0);
    for (size_t i = 0; i < ppi->blip_count; ++i) {
        const AdsbPpiBlip *blip = &ppi->blips[i];
        cairo_set_source_rgb(cr, blip->color_bgr[2] / 255.0, blip->color_bgr[1] / 255.0,
                             blip->color_bgr[0] / 255.0);
        cairo_arc(cr, blip->x, blip->y, 6, 0, 6.283185307);
        cairo_fill(cr);
        if (ppi->show_labels && blip->squawk[0])
            text(cr, blip->x + 9, blip->y - 9, 14, blip->squawk, .94, .94, .94, true, false, 0);
    }
    if (target && target->valid && target->range_m / 1000.0 <= ppi->radius_km) {
        const double theta = (target->bearing_deg - ppi->rotation_offset_deg) *
                             3.141592653589793 / 180.0;
        const double distance = target->range_m / 1000.0 * ppi->px_per_km;
        const double x = cx + distance * sin(theta);
        const double y = cy - distance * cos(theta);
        char label[128];
        cairo_set_source_rgb(cr, 0.0, 0.95, 1.0);
        cairo_set_line_width(cr, 2.5);
        cairo_move_to(cr, x, y - 10);
        cairo_line_to(cr, x + 10, y);
        cairo_line_to(cr, x, y + 10);
        cairo_line_to(cr, x - 10, y);
        cairo_close_path(cr);
        cairo_stroke(cr);
        const double pan = target->bearing_deg > 180.0 ?
                           target->bearing_deg - 360.0 : target->bearing_deg;
        g_snprintf(label, sizeof(label), "%s  PAN %.1f  TILT %.1f  %.0f m",
                   target->target_id, pan, target->elevation_deg,
                   target->range_m);
        text(cr, x + 14, y - 12, 14, label, 0.0, .95, 1.0, true, false, 0);
    }
    text(cr, 10, HUD_LOGICAL_HEIGHT - 12 - 14, 13, ppi->info, .78, .78, .78, false, true, 0);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, a);
    cairo_restore(cr);
}

/* Live frame, aspect-fitted inside the artboard (letterboxed in black). */
static void video_background(const HudScene *app, cairo_t *cr, int width, int height) {
    const double scale = fmin(width / HUD_LOGICAL_WIDTH, height / HUD_LOGICAL_HEIGHT);
    const int vw = cairo_image_surface_get_width(app->video);
    const int vh = cairo_image_surface_get_height(app->video);
    cairo_set_source_rgb(cr, .024, .071, .098);
    cairo_paint(cr);
    if (scale <= 0 || vw <= 0 || vh <= 0) return;
    cairo_save(cr);
    cairo_translate(cr, (width - HUD_LOGICAL_WIDTH * scale) / 2,
                        (height - HUD_LOGICAL_HEIGHT * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_rectangle(cr, 0, 0, HUD_LOGICAL_WIDTH, HUD_LOGICAL_HEIGHT);
    cairo_clip(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_paint(cr);
    const double fit = fmin(HUD_LOGICAL_WIDTH / vw, HUD_LOGICAL_HEIGHT / vh);
    cairo_translate(cr, (HUD_LOGICAL_WIDTH - vw * fit) / 2, (HUD_LOGICAL_HEIGHT - vh * fit) / 2);
    cairo_scale(cr, fit, fit);
    cairo_set_source_surface(cr, app->video, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
    cairo_restore(cr);
}

void hud_draw_scene(const HudScene *app, cairo_t *cr, int width, int height) {
    if (app->show_mockup) {
        double iw = gdk_pixbuf_get_width(app->mockup), ih = gdk_pixbuf_get_height(app->mockup);
        double scale = fmin(width / iw, height / ih);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_paint(cr);
        cairo_save(cr);
        cairo_translate(cr, (width - iw * scale) / 2, (height - ih * scale) / 2);
        cairo_scale(cr, scale, scale);
        gdk_cairo_set_source_pixbuf(cr, app->mockup, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
    } else {
        if (app->video)
            video_background(app, cr, width, height);
        else
            reference_background(app, cr, width, height);
        /* PAN / ELEVATION tapes follow fresh drive telemetry (main.py
         * draw_pan_graticule / draw_tilt_graticule), with the [tracker]
         * axis inversion applied as main.py does. */
        const MainDiagnostics *diag = app->diagnostics;
        bool live = diag && diag->drive_valid;
        double pan = live ? diag->drive_pan_deg : 0.0;
        double tilt = live ? diag->drive_tilt_deg : 0.0;
        if (live && app->config && app->config->tracker.invert_pan_axis) pan = -pan;
        if (live && app->config && app->config->tracker.invert_tilt_axis) tilt = -tilt;
        /* HEADING follows fresh IMU heading; [nav_override] heading, when
         * enabled, replaces it exactly like main.py _apply_nav_override(). */
        bool heading_override = diag && app->config &&
                                app->config->nav_override.heading_override_enabled;
        bool live_heading = heading_override ||
                            (diag && diag->imu_valid && diag->imu_has_attitude);
        double heading = heading_override ? app->config->nav_override.heading_deg
                       : live_heading ? diag->imu_heading_deg : 0.0;
        hud_draw_layer(cr, width, height, app->grid, app->banner, app->diagnostics,
                       app->diagnostics_view, app->show_status_band, app->video_unavailable,
                       live, pan, tilt, live_heading, heading, app->left_panel,
                       app->bottom);
        if (app->ppi)
            draw_ppi_layer(app->ppi, app->target_generator, cr, width, height);
    }
}

