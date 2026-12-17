#ifndef MAIN_DISPLAY_CONTEXT_MENU_H
#define MAIN_DISPLAY_CONTEXT_MENU_H

#include <ctype.h>

#include <limits.h>

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <opencv2/core/core_c.h>

#include <opencv2/imgproc/imgproc_c.h>

#include <ft2build.h>

#include FT_FREETYPE_H

#include FT_GLYPH_H

#include FT_STROKER_H

#define CONTEXT_MENU_EVENT_LBUTTONUP 4

#define CONTEXT_MENU_ROOT_COUNT 5

#define CONTEXT_MENU_PATH_CAPACITY 1024

typedef struct
{
    char *kind;
    char *value;
    int rect[4];
} MenuHitBox;

typedef struct
{
    const char *label;
    const char *origin;
} ContextMenuVideoSource;

typedef struct
{
    int x1;
    int y1;
    int x2;
    int y2;
} ContextMenuRect;

typedef struct
{
    int selected_video_index;
    const char *selected_grid_mode;
    bool artificial_horizon_enabled;
    bool star_field_enabled;
    bool adsb_overlay_enabled;
    bool adsb_cue_overlay_enabled;
    bool radar_cue_overlay_enabled;
    const char *const *spotlight_enabled_articles;
    size_t spotlight_enabled_article_count;
    const char *active_tracking_source;
} ContextMenuSnapshot;

typedef struct
{
    void (*select_video)(int index, void *user_data);
    void (*select_grid)(const char *mode, void *user_data);
    void (*toggle_artificial_horizon)(void *user_data);
    void (*toggle_star_field)(void *user_data);
    void (*toggle_adsb_overlay)(void *user_data);
    void (*toggle_adsb_cue_overlay)(void *user_data);
    void (*toggle_radar_cue_overlay)(void *user_data);
    void (*toggle_spotlight_article)(const char *article, void *user_data);
    void (*trace_slew_point_start)(int x, int y, void *user_data);
    void (*trace_remote_start)(int x, int y, void *user_data);
    void (*trace_drop)(void *user_data);
    void (*confirm_quit)(void *user_data);
    void *user_data;
} ContextMenuCallbacks;

typedef struct context_menu_manager
{
    bool visible;
    bool text_outline_enabled;
    int anchor[2];
    int last_frame_size[2];
    const char *active_root;
    int selected_video_index;
    char *selected_grid_mode;
    bool artificial_horizon_enabled;
    bool star_field_enabled;
    bool adsb_overlay_enabled;
    bool adsb_cue_overlay_enabled;
    bool radar_cue_overlay_enabled;
    char **spotlight_enabled_articles;
    size_t spotlight_enabled_article_count;
    char *active_tracking_source;
    MenuHitBox *root_hitboxes;
    size_t root_hitbox_count;
    MenuHitBox *submenu_hitboxes;
    size_t submenu_hitbox_count;
    unsigned char panel_fill_bgr[3];
    unsigned char panel_border_bgr[3];
    unsigned char text_bgr[3];
    unsigned char text_secondary_bgr[3];
    unsigned char active_fill_bgr[3];
    FT_Library ft_library;
    FT_Face ft_face;
    int loaded_font_size;
    bool freetype_available;
    char font_path[CONTEXT_MENU_PATH_CAPACITY];
    char fallback_font_path[CONTEXT_MENU_PATH_CAPACITY];
} context_menu_manager;

#ifdef __cplusplus
extern "C"
#endif
context_menu_manager *context_menu_manager_init(void);

#ifdef __cplusplus
extern "C"
#endif
void context_menu_manager_destroy(context_menu_manager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool context_menu_show_menu(
    context_menu_manager *manager,
    const ContextMenuSnapshot *snapshot,
    int anchor_x,
    int anchor_y);

#ifdef __cplusplus
extern "C"
#endif
void context_menu_hide(context_menu_manager *manager);

#ifdef __cplusplus
extern "C"
#endif
ContextMenuRect context_menu_menu_button_rect(
    context_menu_manager *manager,
    int frame_w,
    int frame_h);

#ifdef __cplusplus
extern "C"
#endif
void context_menu_menu_anchor_for_frame(
    context_menu_manager *manager,
    int frame_w,
    int frame_h,
    int *anchor_x,
    int *anchor_y);

#ifdef __cplusplus
extern "C"
#endif
bool context_menu_toggle_menu(
    context_menu_manager *manager,
    const ContextMenuSnapshot *snapshot,
    int anchor_x,
    int anchor_y);

#ifdef __cplusplus
extern "C"
#endif
bool context_menu_handle_mouse(
    context_menu_manager *manager,
    int event,
    int x,
    int y,
    const ContextMenuSnapshot *snapshot,
    const ContextMenuCallbacks *callbacks);

#ifdef __cplusplus
extern "C"
#endif
bool context_menu_draw(
    context_menu_manager *manager,
    IplImage *frame,
    const ContextMenuVideoSource *video_sources,
    size_t video_source_count,
    const char *const *grid_modes,
    size_t grid_mode_count,
    bool show_button);

#ifdef __cplusplus
extern "C"
#endif
bool context_menu_is_visible(const context_menu_manager *manager);

#ifdef __cplusplus
extern "C"
#endif
const MenuHitBox *context_menu_root_hitboxes(
    const context_menu_manager *manager,
    size_t *count);

#ifdef __cplusplus
extern "C"
#endif
const MenuHitBox *context_menu_submenu_hitboxes(
    const context_menu_manager *manager,
    size_t *count);

#ifdef __cplusplus
extern "C"
#endif
void context_menu_set_text_outline(
    context_menu_manager *manager,
    bool text_outline_enabled);

#endif
