#ifndef MAIN_DISPLAY_GUI_INTERNAL_H
#define MAIN_DISPLAY_GUI_INTERNAL_H
#include "gui.h"
#include "hud.h"
#include "context_menu.h"
#include "window_manager.h"
#include "main.h"
#include "external_track_sender.h"
#include "hud_overlays.h"
#include "tracker_motion_estimator.h"
#include "target_velocity_estimator.h"
#include <gtk/gtk.h>
/* main.py manual_track_selection["mode"]; GUI_TRACK_IDLE = not armed. */
typedef enum { GUI_TRACK_IDLE, GUI_TRACK_SLEW_POINT, GUI_TRACK_REMOTE } GuiTrackMode;
typedef enum { GUI_POINTER_MOVE, GUI_POINTER_LEFT_DOWN, GUI_POINTER_RIGHT_DOWN } GuiPointerEvent;
struct GuiApp {
    const AppConfig *config;
    GtkWidget *window, *drawing, *menu_button, *menu;
    GdkPixbuf *background, *mockup;
    GtkCssProvider *css;
    HudGridMode grid;
    bool show_mockup, fullscreen;
    bool overlay_enabled[9];
    int selected_source;
    unsigned int frames, frame_limit;
    guint timer, close_idle;
    /* Live services (NULL in display-only/preview mode).  All GTK work stays
     * on the main thread; workers are reached only through snapshots. */
    MainServices *services;
    VmSharedFrame *frame;              /* reference held while displayed */
    cairo_surface_t *frame_surface;    /* wraps frame->data, no copy */
    uint64_t frame_generation;
    MainDiagnostics diagnostics;
    bool have_diagnostics;
    HudDiagnosticsView diagnostics_view;
    GtkWidget *sources_menu, *diagnostics_menu;
    uint64_t sources_generation;
    guint video_timer, signal_sources[2];
    char banner[256];
    /* In-frame menu (port of modules/context_menu.py), [gui] menu_style=canvas. */
    bool canvas_menu, canvas_visible;
    int canvas_root;                                   /* CanvasMenuRoot */
    char source_labels[VM_SESSION_MAX_SOURCES][VM_NAME_CAPACITY];
    bool source_local[VM_SESSION_MAX_SOURCES];
    size_t source_count;
    /* ADS-B PPI scope (Overlays > PPI Overlay), refreshed on the UI tick. */
    AdsbPpiScene ppi;
    bool have_ppi;
    int target_socket;
    HudTargetGenerator target_generator;
    gint64 target_received_us;
    /* On-screen target box, eased toward its drive-relative position so the
     * operator sees it glide to the centre as the drive slews onto the target. */
    double target_box_x, target_box_y, target_box_side;
    gint64 target_box_us;
    bool target_box_shown, target_box_moving;
    /* WindowManager overlays and the manual track flow (gui_tracking.c);
     * points are artboard pixels, the WindowManager's display space. */
    HudOverlays *overlays;
    ExternalTrackCommandSender track_sender;
    bool track_sender_ready;
    GuiTrackMode track_mode;
    int track_source;                  /* source index the selection was armed on */
    bool track_selecting, track_has_start, track_has_current;
    int track_start[2], track_current[2];
    char notice[256];                  /* main.py source_notice_text */
    double notice_until;               /* monotonic seconds */
    /* Camera telemetry after TrackerMotionEstimator.update(), i.e. main.py's
     * tracker_snapshot / tracker_snapshot_for_actions. */
    MainCameraTracker tracker;
    TrackerMotionEstimator tracker_estimator;
    bool tracker_estimator_ready;
    const char *active_camera_key;     /* resolve_effective_camera_key() state */
    /* Bottom strip state: TGT VEL estimator output and the BCU Life timer
     * (main.py _should_start_bcu_puncture_timer bookkeeping). */
    TargetVelocityEstimator target_velocity;
    bool target_velocity_ready;
    char tgt_vel[2][24];
    bool have_previous_cce;
    MainCceStatuses previous_cce;
    bool previous_bcu_request;
    double bcu_timer_end;              /* monotonic seconds; 0 = not running */
    /* main.py last_gbutton1_pressed / last_gbutton3_pressed (panel edges). */
    bool last_gbutton1_pressed, last_gbutton3_pressed;
};
typedef struct GuiApp App;
void gui_paint(App *app, cairo_t *cr, int width, int height);
/* Main-thread refresh of diagnostics, menu state and the current frame.
 * Returns true when the display needs redrawing. */
bool gui_refresh_services(App *app, bool diagnostics_tick);
void gui_release_frame(App *app);
/* main.py window.set_graticule_mode() + set_grid_notice(). */
void gui_select_grid(App *app, HudGridMode mode);
/* GBUTTON1 / F1: window.toggle_graticule_mode() with LED 88 pulse. */
void gui_toggle_graticule_mode(App *app);
/* GBUTTON3 / F3: select_next_video_source() with LED 90 pulse. */
void gui_select_next_video_source(App *app);

/* gui_tracking.c: no-ops without services. */
void gui_tracking_init(App *app);
void gui_tracking_dispose(App *app);
void gui_tracking_request_slew_point(App *app);   /* Tracking > Slew to Point */
void gui_tracking_request_remote(App *app);       /* Tracking > Track Remote */
void gui_tracking_request_drop(App *app);         /* Tracking > Drop Active Track */
/* remote_tracker_overlay_available: tracker box on the displayed camera. */
bool gui_tracking_remote_active(const App *app);
/* Esc: true when an armed selection was cancelled. */
bool gui_tracking_cancel(App *app);
/* Window-pixel pointer event; true when the track flow consumed it. */
bool gui_tracking_pointer(App *app, GuiPointerEvent event, double x, double y,
                          int width, int height);
/* Reads camera telemetry and runs the motion estimator; true when the
 * snapshot changed and the display needs redrawing. */
bool gui_tracking_poll(App *app);
/* Tracker overlay, spotlights, then the armed selection overlay. */
void gui_tracking_draw(App *app, cairo_t *cr, int width, int height);
/* draw_hud_panels() left column values (hud_data). */
void gui_tracking_left_panel(App *app, HudLeftPanel *panel);
/* Per diagnostics snapshot: BCU Life timer start rule on fresh CCE status. */
void gui_tracking_cce_update(App *app);
/* draw_hud_panels() bottom strip values (hud_data). */
void gui_tracking_bottom_strip(App *app, HudBottomStrip *bottom);
/* Active notice text, or NULL once it has expired. */
const char *gui_tracking_notice(const App *app);
/* Shows text in the notice banner for [diagnostics] source_notice_sec. */
void gui_tracking_set_notice(App *app, const char *text);
#endif
