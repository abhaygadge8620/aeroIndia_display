
#include "legacy/context_menu.h"
#include "config_loader.h"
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

static const char *const root_order[CONTEXT_MENU_ROOT_COUNT] = {
    "tracing",
    "grid_select",
    "overlays",
    "video_source",
    "quit"
};

void context_menu_manager_destroy(context_menu_manager *manager);

static char *copy_string(const char *text)
{
    size_t length;
    char *copy;

    if (text == NULL)
        text = "";
    length = strlen(text);
    if (length == SIZE_MAX)
        return NULL;
    copy = (char *)malloc(length + 1);
    if (copy != NULL)
        memcpy(copy, text, length + 1);
    return copy;
}

static bool string_equals(const char *left, const char *right)
{
    return left != NULL && right != NULL && strcmp(left, right) == 0;
}

static FT_ULong next_codepoint(const unsigned char **cursor)
{
    FT_ULong value = *(*cursor)++;
    unsigned int continuation_count;
    unsigned int index;
    if (value < 0x80)
        return value;
    if (value >= 0xC2 && value <= 0xDF)
    {
        continuation_count = 1;
        value &= 0x1F;
    }
    else if (value >= 0xE0 && value <= 0xEF)
    {
        continuation_count = 2;
        value &= 0x0F;
    }
    else if (value >= 0xF0 && value <= 0xF4)
    {
        continuation_count = 3;
        value &= 0x07;
    }
    else
        return 0xFFFD;
    for (index = 0; index < continuation_count; ++index)
    {
        unsigned char next = **cursor;
        if (next == '\0' || (next & 0xC0) != 0x80)
            return 0xFFFD;
        value = (value << 6) | (next & 0x3F);
        ++*cursor;
    }
    return value;
}

static void free_hitboxes(MenuHitBox *hitboxes, size_t count)
{
    size_t index;
    for (index = 0; index < count; ++index)
    {
        free(hitboxes[index].kind);
        free(hitboxes[index].value);
    }
    free(hitboxes);
}

static bool append_hitbox(
    MenuHitBox **hitboxes,
    size_t *count,
    const char *kind,
    const char *value,
    ContextMenuRect rect)
{
    MenuHitBox *grown;
    MenuHitBox *item;

    if (*count == SIZE_MAX / sizeof(**hitboxes))
        return false;
    grown = (MenuHitBox *)realloc(*hitboxes, (*count + 1) * sizeof(**hitboxes));
    if (grown == NULL)
        return false;
    *hitboxes = grown;
    item = &grown[*count];
    item->kind = copy_string(kind);
    item->value = copy_string(value);
    if (item->kind == NULL || item->value == NULL)
    {
        free(item->kind);
        free(item->value);
        return false;
    }
    item->rect[0] = rect.x1;
    item->rect[1] = rect.y1;
    item->rect[2] = rect.x2;
    item->rect[3] = rect.y2;
    ++*count;
    return true;
}

static void clear_hitboxes(context_menu_manager *manager)
{
    free_hitboxes(manager->root_hitboxes, manager->root_hitbox_count);
    free_hitboxes(manager->submenu_hitboxes, manager->submenu_hitbox_count);
    manager->root_hitboxes = NULL;
    manager->submenu_hitboxes = NULL;
    manager->root_hitbox_count = 0;
    manager->submenu_hitbox_count = 0;
}

static bool copy_path(
    char *destination,
    size_t capacity,
    const char *source,
    const char *suffix)
{
    size_t source_length = strlen(source);
    size_t suffix_length = strlen(suffix);
    if (source_length > capacity ||
        suffix_length >= capacity - source_length)
        return false;
    memcpy(destination, source, source_length);
    memcpy(destination + source_length, suffix, suffix_length + 1);
    return true;
}

static void initialize_font_paths(context_menu_manager *manager)
{
    const char *font_directory = getenv("CONTEXT_MENU_FONT_DIR");
    char font_root[CONTEXT_MENU_PATH_CAPACITY];
    char resolved[CONTEXT_MENU_PATH_CAPACITY];
    if (font_directory != NULL && font_directory[0] != '\0')
    {
        if (!copy_path(font_root, sizeof(font_root), font_directory, ""))
            font_root[0] = '\0';
    }
    else
    {
        const AppConfig *config = app_config_current();
        const char *base = config != NULL ? config->gui.font_directory : "assets/fonts";
        if (!copy_path(font_root, sizeof(font_root), base, "/Inter/static"))
            font_root[0] = '\0';
    }
    if (app_resource_path(font_root, resolved, sizeof(resolved)))
        (void)copy_path(font_root, sizeof(font_root), resolved, "");
    if (!copy_path(manager->font_path, sizeof(manager->font_path),
                   font_root, "/Inter_18pt-Medium.ttf"))
        manager->font_path[0] = '\0';
    if (!copy_path(manager->fallback_font_path,
                   sizeof(manager->fallback_font_path),
                   font_root, "/Inter_18pt-Regular.ttf"))
        manager->fallback_font_path[0] = '\0';
}

context_menu_manager *context_menu_manager_init(void)
{
    context_menu_manager *manager =
        (context_menu_manager *)calloc(1, sizeof(*manager));
    if (manager == NULL)
        return NULL;

    manager->anchor[0] = 40;
    manager->anchor[1] = 40;
    manager->active_root = "tracing";
    manager->selected_video_index = -1;
    manager->selected_grid_mode = copy_string("");
    manager->active_tracking_source = copy_string("none");
    manager->panel_fill_bgr[0] = 14;
    manager->panel_fill_bgr[1] = 12;
    manager->panel_fill_bgr[2] = 10;
    manager->panel_border_bgr[0] = 44;
    manager->panel_border_bgr[1] = 47;
    manager->panel_border_bgr[2] = 42;
    manager->text_bgr[0] = 230;
    manager->text_bgr[1] = 232;
    manager->text_bgr[2] = 230;
    manager->text_secondary_bgr[0] = 170;
    manager->text_secondary_bgr[1] = 174;
    manager->text_secondary_bgr[2] = 168;
    manager->active_fill_bgr[0] = 34;
    manager->active_fill_bgr[1] = 38;
    manager->active_fill_bgr[2] = 40;
    initialize_font_paths(manager);
    if (manager->selected_grid_mode == NULL ||
        manager->active_tracking_source == NULL)
    {
        context_menu_manager_destroy(manager);
        return NULL;
    }
    if (FT_Init_FreeType(&manager->ft_library) == 0)
        manager->freetype_available = true;
    return manager;
}

void context_menu_manager_destroy(context_menu_manager *manager)
{
    size_t index;
    if (manager == NULL)
        return;
    clear_hitboxes(manager);
    free(manager->selected_grid_mode);
    free(manager->active_tracking_source);
    for (index = 0; index < manager->spotlight_enabled_article_count; ++index)
        free(manager->spotlight_enabled_articles[index]);
    free(manager->spotlight_enabled_articles);
    if (manager->ft_face != NULL)
        FT_Done_Face(manager->ft_face);
    if (manager->freetype_available)
        FT_Done_FreeType(manager->ft_library);
    free(manager);
}

static const char *root_label(const char *root_value)
{
    if (string_equals(root_value, "tracing"))
        return "Tracking";
    if (string_equals(root_value, "grid_select"))
        return "Grid Select";
    if (string_equals(root_value, "overlays"))
        return "Overlays";
    if (string_equals(root_value, "video_source"))
        return "Video Source";
    return "Quit";
}

static bool load_font(context_menu_manager *manager, int font_size)
{
    const char *paths[2];
    size_t index;

    if (manager->ft_face != NULL &&
        manager->loaded_font_size == font_size &&
        FT_Set_Pixel_Sizes(manager->ft_face, 0,
                           (FT_UInt)(font_size < 8 ? 8 : font_size)) == 0)
        return true;
    if (!manager->freetype_available)
        return false;
    if (manager->ft_face != NULL)
    {
        FT_Done_Face(manager->ft_face);
        manager->ft_face = NULL;
    }
    paths[0] = manager->font_path;
    paths[1] = manager->fallback_font_path;
    for (index = 0; index < 2; ++index)
    {
        if (paths[index][0] == '\0')
            continue;
        if (FT_New_Face(manager->ft_library, paths[index], 0,
                        &manager->ft_face) == 0)
        {
            if (FT_Set_Pixel_Sizes(manager->ft_face, 0,
                                   (FT_UInt)(font_size < 8 ? 8 : font_size)) == 0)
            {
                manager->loaded_font_size = font_size;
                return true;
            }
            FT_Done_Face(manager->ft_face);
            manager->ft_face = NULL;
        }
    }
    return false;
}

static void measure_text(
    context_menu_manager *manager,
    const char *text,
    int font_size,
    int *width,
    int *height)
{
    double font_scale;
    CvFont font;
    CvSize size;
    int baseline;
    int min_x = 0;
    int max_x = 0;
    int min_y = 0;
    int max_y = 0;
    int pen_x = 0;
    bool has_ink = false;
    const unsigned char *cursor = (const unsigned char *)(text == NULL ? "" : text);
    FT_UInt previous = 0;

    if (load_font(manager, font_size))
    {
        while (*cursor != '\0')
        {
            FT_ULong character = next_codepoint(&cursor);
            FT_UInt glyph_index;
            FT_GlyphSlot glyph;
            int glyph_left;
            int glyph_right;
            int glyph_top;
            int glyph_bottom;

            glyph_index = FT_Get_Char_Index(manager->ft_face, character);
            if (previous != 0 && glyph_index != 0 &&
                FT_HAS_KERNING(manager->ft_face))
            {
                FT_Vector kerning;
                if (FT_Get_Kerning(manager->ft_face, previous, glyph_index,
                                   FT_KERNING_DEFAULT, &kerning) == 0)
                    pen_x += (int)(kerning.x >> 6);
            }
            if (FT_Load_Glyph(manager->ft_face, glyph_index, FT_LOAD_DEFAULT) != 0)
                continue;
            glyph = manager->ft_face->glyph;
            glyph_left = pen_x + (int)(glyph->metrics.horiBearingX >> 6);
            glyph_right = glyph_left + (int)(glyph->metrics.width >> 6);
            glyph_top = (int)(glyph->metrics.horiBearingY >> 6);
            glyph_bottom = glyph_top - (int)(glyph->metrics.height >> 6);
            if (glyph->metrics.width > 0 && glyph->metrics.height > 0)
            {
                if (!has_ink)
                {
                    min_x = glyph_left;
                    max_x = glyph_right;
                    min_y = glyph_bottom;
                    max_y = glyph_top;
                    has_ink = true;
                }
                else
                {
                    if (glyph_left < min_x)
                        min_x = glyph_left;
                    if (glyph_right > max_x)
                        max_x = glyph_right;
                    if (glyph_bottom < min_y)
                        min_y = glyph_bottom;
                    if (glyph_top > max_y)
                        max_y = glyph_top;
                }
            }
            pen_x += (int)(glyph->advance.x >> 6);
            previous = glyph_index;
        }
        *width = has_ink ? max_x - min_x : 0;
        *height = has_ink ? max_y - min_y : 0;
        return;
    }

    font_scale = (double)font_size / 28.0;
    if (font_scale < 0.38)
        font_scale = 0.38;
    cvInitFont(&font, CV_FONT_HERSHEY_SIMPLEX, font_scale, font_scale,
               0.0, 1, CV_AA);
    cvGetTextSize(text == NULL ? "" : text, &font, &size, &baseline);
    *width = size.width;
    *height = size.height;
}

static void blend_pixel(
    IplImage *frame,
    int x,
    int y,
    const unsigned char color[3],
    unsigned char alpha)
{
    unsigned char *pixel;
    int channel;
    if (x < 0 || y < 0 || x >= frame->width || y >= frame->height)
        return;
    pixel = (unsigned char *)frame->imageData +
            (size_t)y * (size_t)frame->widthStep + (size_t)x * 3;
    for (channel = 0; channel < 3; ++channel)
    {
        unsigned int source = (unsigned int)color[channel] * alpha;
        unsigned int destination =
            (unsigned int)pixel[channel] * (255U - alpha);
        pixel[channel] =
            (unsigned char)((source + destination + 127U) / 255U);
    }
}

static bool draw_freetype_text(
    context_menu_manager *manager,
    IplImage *frame,
    const char *text,
    int x,
    int baseline_y,
    int font_size,
    const unsigned char color[3])
{
    FT_Stroker stroker = NULL;
    int pen_x = x;
    FT_UInt previous = 0;
    const unsigned char *cursor = (const unsigned char *)(text == NULL ? "" : text);
    int outline_width = manager->text_outline_enabled
                            ? (int)((font_size + 9) / 18)
                            : 0;

    if (frame == NULL || frame->depth != IPL_DEPTH_8U || frame->nChannels != 3 ||
        !load_font(manager, font_size))
        return false;
    if (outline_width > 0 &&
        FT_Stroker_New(manager->ft_library, &stroker) == 0)
        FT_Stroker_Set(stroker, (FT_Fixed)outline_width * 64,
                       FT_STROKER_LINECAP_ROUND, FT_STROKER_LINEJOIN_ROUND, 0);

    while (*cursor != '\0')
    {
        FT_ULong character = next_codepoint(&cursor);
        FT_UInt glyph_index;
        FT_GlyphSlot slot;
        FT_Vector kerning = {0, 0};

        glyph_index = FT_Get_Char_Index(manager->ft_face, character);
        if (previous != 0 && glyph_index != 0 &&
            FT_HAS_KERNING(manager->ft_face) &&
            FT_Get_Kerning(manager->ft_face, previous, glyph_index,
                           FT_KERNING_DEFAULT, &kerning) == 0)
            pen_x += (int)(kerning.x >> 6);
        if (FT_Load_Glyph(manager->ft_face, glyph_index, FT_LOAD_DEFAULT) != 0)
            continue;

        if (stroker != NULL)
        {
            FT_Glyph outline = NULL;
            if (FT_Get_Glyph(manager->ft_face->glyph, &outline) == 0 &&
                FT_Glyph_StrokeBorder(&outline, stroker, 0, 1) == 0 &&
                FT_Glyph_To_Bitmap(&outline, FT_RENDER_MODE_NORMAL, NULL, 1) == 0)
            {
                FT_BitmapGlyph bitmap_glyph = (FT_BitmapGlyph)outline;
                FT_Bitmap *bitmap = &bitmap_glyph->bitmap;
                int row;
                for (row = 0; row < (int)bitmap->rows; ++row)
                {
                    int column;
                    int bitmap_y = baseline_y - bitmap_glyph->top + row;
                    const unsigned char *pixels =
                        bitmap->pitch >= 0
                            ? bitmap->buffer + (size_t)row * (size_t)bitmap->pitch
                            : bitmap->buffer + (size_t)(bitmap->rows - 1 - row) *
                                                  (size_t)(-bitmap->pitch);
                    for (column = 0; column < (int)bitmap->width; ++column)
                    {
                        unsigned char outline_color[3] = {18, 18, 18};
                        blend_pixel(frame, pen_x + bitmap_glyph->left + column,
                                    bitmap_y, outline_color, pixels[column]);
                    }
                }
            }
            if (outline != NULL)
                FT_Done_Glyph(outline);
        }

        slot = manager->ft_face->glyph;
        if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) == 0)
        {
            FT_Bitmap *bitmap = &slot->bitmap;
            int row;
            for (row = 0; row < (int)bitmap->rows; ++row)
            {
                int column;
                int bitmap_y = baseline_y - slot->bitmap_top + row;
                const unsigned char *pixels =
                    bitmap->pitch >= 0
                        ? bitmap->buffer + (size_t)row * (size_t)bitmap->pitch
                        : bitmap->buffer + (size_t)(bitmap->rows - 1 - row) *
                                              (size_t)(-bitmap->pitch);
                for (column = 0; column < (int)bitmap->width; ++column)
                {
                    unsigned char alpha =
                        bitmap->pixel_mode == FT_PIXEL_MODE_MONO
                            ? ((pixels[column >> 3] &
                                (unsigned char)(0x80 >> (column & 7)))
                                   ? 255
                                   : 0)
                            : pixels[column];
                    blend_pixel(frame, pen_x + slot->bitmap_left + column,
                                bitmap_y, color, alpha);
                }
            }
        }
        pen_x += (int)(slot->advance.x >> 6);
        previous = glyph_index;
    }
    if (stroker != NULL)
        FT_Stroker_Done(stroker);
    return true;
}

static void draw_text(
    context_menu_manager *manager,
    IplImage *frame,
    const char *text,
    int x,
    int baseline_y,
    int font_size,
    const unsigned char color[3])
{
    CvFont font;
    double font_scale = (double)font_size / 28.0;
    if (draw_freetype_text(manager, frame, text, x, baseline_y,
                           font_size, color))
        return;
    if (font_scale < 0.38)
        font_scale = 0.38;
    cvInitFont(&font, CV_FONT_HERSHEY_SIMPLEX,
               font_scale, font_scale,
               0.0, manager->text_outline_enabled ? 2 : 1, CV_AA);
    if (manager->text_outline_enabled)
        cvPutText(frame, text, cvPoint(x, baseline_y), &font,
                  cvScalar(18, 18, 18, 0));
    cvInitFont(&font, CV_FONT_HERSHEY_SIMPLEX,
               font_scale, font_scale,
               0.0, 1, CV_AA);
    cvPutText(frame, text, cvPoint(x, baseline_y), &font,
              cvScalar(color[0], color[1], color[2], 0));
}

static void draw_text_in_rect(
    context_menu_manager *manager,
    IplImage *frame,
    const char *text,
    ContextMenuRect rect,
    int font_size,
    const unsigned char color[3],
    int pad_x,
    bool center)
{
    int text_width;
    int text_height;
    int text_x;
    int baseline_y;
    measure_text(manager, text, font_size, &text_width, &text_height);
    text_x = center
                 ? (int)lround((double)rect.x1 +
                               ((double)(rect.x2 - rect.x1) - text_width) / 2.0)
                 : rect.x1 + pad_x;
    baseline_y = (int)lround((double)rect.y1 +
                             ((double)(rect.y2 - rect.y1) + text_height) / 2.0);
    draw_text(manager, frame, text, text_x, baseline_y, font_size, color);
}

bool context_menu_show_menu(
    context_menu_manager *manager,
    const ContextMenuSnapshot *snapshot,
    int anchor_x,
    int anchor_y)
{
    char *selected_grid_mode;
    char *active_tracking_source;
    char **spotlight_articles = NULL;
    size_t spotlight_article_count = 0;
    size_t index;
    if (manager == NULL || snapshot == NULL)
        return false;

    selected_grid_mode = copy_string(
        snapshot->selected_grid_mode == NULL ? "None" : snapshot->selected_grid_mode);
    if (selected_grid_mode == NULL)
        return false;
    {
        const char *source = snapshot->active_tracking_source;
        size_t start = 0;
        size_t end;
        size_t character;
        if (source == NULL || source[0] == '\0')
            source = "none";
        while (isspace((unsigned char)source[start]))
            ++start;
        end = strlen(source);
        while (end > start && isspace((unsigned char)source[end - 1]))
            --end;
        active_tracking_source = (char *)malloc(end - start + 1);
        if (active_tracking_source == NULL)
        {
            free(selected_grid_mode);
            return false;
        }
        for (character = start; character < end; ++character)
            active_tracking_source[character - start] =
                (char)tolower((unsigned char)source[character]);
        active_tracking_source[end - start] = '\0';
    }
    if (snapshot->spotlight_enabled_article_count != 0 &&
        snapshot->spotlight_enabled_articles == NULL)
    {
        free(selected_grid_mode);
        free(active_tracking_source);
        return false;
    }
    for (index = 0; index < snapshot->spotlight_enabled_article_count; ++index)
    {
        const char *label = snapshot->spotlight_enabled_articles[index];
        char *upper;
        size_t character;
        size_t existing;
        char **grown;
        if (label == NULL)
            label = "None";
        upper = copy_string(label);
        if (upper == NULL)
            goto allocation_failure;
        for (character = 0; upper[character] != '\0'; ++character)
            upper[character] = (char)toupper((unsigned char)upper[character]);
        for (existing = 0; existing < spotlight_article_count; ++existing)
            if (string_equals(spotlight_articles[existing], upper))
                break;
        if (existing < spotlight_article_count)
        {
            free(upper);
            continue;
        }
        if (spotlight_article_count == SIZE_MAX / sizeof(*spotlight_articles))
        {
            free(upper);
            goto allocation_failure;
        }
        grown = (char **)realloc(
            spotlight_articles,
            (spotlight_article_count + 1) * sizeof(*spotlight_articles));
        if (grown == NULL)
        {
            free(upper);
            goto allocation_failure;
        }
        spotlight_articles = grown;
        spotlight_articles[spotlight_article_count++] = upper;
    }

    manager->visible = true;
    manager->selected_video_index = snapshot->selected_video_index;
    free(manager->selected_grid_mode);
    manager->selected_grid_mode = selected_grid_mode;
    manager->artificial_horizon_enabled = snapshot->artificial_horizon_enabled;
    manager->star_field_enabled = snapshot->star_field_enabled;
    manager->adsb_overlay_enabled = snapshot->adsb_overlay_enabled;
    manager->adsb_cue_overlay_enabled = snapshot->adsb_cue_overlay_enabled;
    manager->radar_cue_overlay_enabled = snapshot->radar_cue_overlay_enabled;
    for (index = 0; index < manager->spotlight_enabled_article_count; ++index)
        free(manager->spotlight_enabled_articles[index]);
    free(manager->spotlight_enabled_articles);
    manager->spotlight_enabled_articles = spotlight_articles;
    manager->spotlight_enabled_article_count = spotlight_article_count;
    free(manager->active_tracking_source);
    manager->active_tracking_source = active_tracking_source;
    manager->anchor[0] = anchor_x < 0 ? 0 : anchor_x;
    manager->anchor[1] = anchor_y < 0 ? 0 : anchor_y;
    manager->active_root = "tracing";
    return true;

allocation_failure:
    for (index = 0; index < spotlight_article_count; ++index)
        free(spotlight_articles[index]);
    free(spotlight_articles);
    free(selected_grid_mode);
    free(active_tracking_source);
    return false;
}

void context_menu_hide(context_menu_manager *manager)
{
    if (manager == NULL)
        return;
    manager->visible = false;
    clear_hitboxes(manager);
}

ContextMenuRect context_menu_menu_button_rect(
    context_menu_manager *manager,
    int frame_w,
    int frame_h)
{
    const int size = 44;
    const int margin = 10;
    int x2;
    int y2;
    ContextMenuRect rect;
    if (manager == NULL)
    {
        rect.x1 = margin;
        rect.y1 = margin;
        rect.x2 = margin + size;
        rect.y2 = margin + size;
        return rect;
    }
    if (frame_w > 0 && frame_h > 0)
    {
        manager->last_frame_size[0] = frame_w;
        manager->last_frame_size[1] = frame_h;
    }
    else
    {
        frame_w = manager->last_frame_size[0];
        frame_h = manager->last_frame_size[1];
    }
    if (frame_w <= 0 || frame_h <= 0)
    {
        rect.x1 = margin;
        rect.y1 = margin;
        rect.x2 = margin + size;
        rect.y2 = margin + size;
        return rect;
    }
    x2 = frame_w - margin;
    y2 = frame_h - margin;
    if (x2 < margin + size)
        x2 = margin + size;
    if (y2 < margin + size)
        y2 = margin + size;
    rect.x1 = x2 - size;
    rect.y1 = y2 - size;
    rect.x2 = x2;
    rect.y2 = y2;
    return rect;
}

void context_menu_menu_anchor_for_frame(
    context_menu_manager *manager,
    int frame_w,
    int frame_h,
    int *anchor_x,
    int *anchor_y)
{
    ContextMenuRect button =
        context_menu_menu_button_rect(manager, frame_w, frame_h);
    if (anchor_x != NULL)
        *anchor_x = button.x2 - 180;
    if (anchor_y != NULL)
        *anchor_y = button.y1 - 36 * CONTEXT_MENU_ROOT_COUNT;
}

bool context_menu_toggle_menu(
    context_menu_manager *manager,
    const ContextMenuSnapshot *snapshot,
    int anchor_x,
    int anchor_y)
{
    if (manager == NULL)
        return false;
    if (manager->visible)
    {
        context_menu_hide(manager);
        return true;
    }
    return context_menu_show_menu(manager, snapshot, anchor_x, anchor_y);
}

static bool point_in_rect(int x, int y, const int rect[4])
{
    return rect[0] <= x && x <= rect[2] &&
           rect[1] <= y && y <= rect[3];
}

static int parse_integer(const char *text)
{
    char *end;
    long value;
    if (text == NULL)
        return 0;
    value = strtol(text, &end, 10);
    return end == text || value < INT_MIN || value > INT_MAX ? 0 : (int)value;
}

bool context_menu_handle_mouse(
    context_menu_manager *manager,
    int event,
    int x,
    int y,
    const ContextMenuSnapshot *snapshot,
    const ContextMenuCallbacks *callbacks)
{
    ContextMenuRect button;
    int button_bounds[4];
    size_t index;
    if (manager == NULL)
        return false;
    button = context_menu_menu_button_rect(manager, 0, 0);
    button_bounds[0] = button.x1;
    button_bounds[1] = button.y1;
    button_bounds[2] = button.x2;
    button_bounds[3] = button.y2;
    if (event == CONTEXT_MENU_EVENT_LBUTTONUP &&
        point_in_rect(x, y, button_bounds))
    {
        if (snapshot == NULL)
            return false;
        return context_menu_toggle_menu(
            manager, snapshot, button.x2 - 180,
            button.y1 - 36 * CONTEXT_MENU_ROOT_COUNT);
    }
    if (!manager->visible || event != CONTEXT_MENU_EVENT_LBUTTONUP)
        return false;
    for (index = 0; index < manager->root_hitbox_count; ++index)
    {
        MenuHitBox *hitbox = &manager->root_hitboxes[index];
        if (point_in_rect(x, y, hitbox->rect))
        {
            size_t root_index;
            manager->active_root = "quit";
            for (root_index = 0; root_index < CONTEXT_MENU_ROOT_COUNT; ++root_index)
                if (string_equals(hitbox->value, root_order[root_index]))
                {
                    manager->active_root = root_order[root_index];
                    break;
                }
            return true;
        }
    }
    for (index = 0; index < manager->submenu_hitbox_count; ++index)
    {
        MenuHitBox *hitbox = &manager->submenu_hitboxes[index];
        if (!point_in_rect(x, y, hitbox->rect))
            continue;
        if (string_equals(hitbox->kind, "video_item"))
        {
            int selected = parse_integer(hitbox->value);
            context_menu_hide(manager);
            if (callbacks == NULL || callbacks->select_video == NULL)
                return false;
            callbacks->select_video(selected, callbacks->user_data);
            return true;
        }
        else if (string_equals(hitbox->kind, "grid_item"))
        {
            char *mode = copy_string(hitbox->value);
            context_menu_hide(manager);
            if (mode == NULL || callbacks == NULL || callbacks->select_grid == NULL)
            {
                free(mode);
                return false;
            }
            callbacks->select_grid(mode, callbacks->user_data);
            free(mode);
            return true;
        }
        else if (string_equals(hitbox->kind, "overlay_toggle"))
        {
            char *value = copy_string(hitbox->value);
            context_menu_hide(manager);
            if (value == NULL)
                return false;
            if (string_equals(value, "artificial_horizon"))
            {
                if (callbacks == NULL || callbacks->toggle_artificial_horizon == NULL)
                {
                    free(value);
                    return false;
                }
                callbacks->toggle_artificial_horizon(callbacks->user_data);
            }
            else if (string_equals(value, "star_field"))
            {
                if (callbacks == NULL || callbacks->toggle_star_field == NULL)
                {
                    free(value);
                    return false;
                }
                callbacks->toggle_star_field(callbacks->user_data);
            }
            else if (string_equals(value, "adsb"))
            {
                if (callbacks == NULL || callbacks->toggle_adsb_overlay == NULL)
                {
                    free(value);
                    return false;
                }
                callbacks->toggle_adsb_overlay(callbacks->user_data);
            }
            else if (string_equals(value, "adsb_cues"))
            {
                if (callbacks == NULL || callbacks->toggle_adsb_cue_overlay == NULL)
                {
                    free(value);
                    return false;
                }
                callbacks->toggle_adsb_cue_overlay(callbacks->user_data);
            }
            else if (string_equals(value, "radar_cues"))
            {
                if (callbacks == NULL || callbacks->toggle_radar_cue_overlay == NULL)
                {
                    free(value);
                    return false;
                }
                callbacks->toggle_radar_cue_overlay(callbacks->user_data);
            }
            else
            {
                if (callbacks == NULL || callbacks->toggle_spotlight_article == NULL)
                {
                    free(value);
                    return false;
                }
                callbacks->toggle_spotlight_article(value, callbacks->user_data);
            }
            free(value);
            return true;
        }
        else if (string_equals(hitbox->kind, "trace_slew_point_start") ||
                 string_equals(hitbox->kind, "trace_remote_start"))
        {
            int anchor_x = manager->anchor[0];
            int anchor_y = manager->anchor[1];
            bool slew = string_equals(hitbox->kind, "trace_slew_point_start");
            context_menu_hide(manager);
            if (slew)
            {
                if (callbacks == NULL || callbacks->trace_slew_point_start == NULL)
                    return false;
                callbacks->trace_slew_point_start(
                    anchor_x, anchor_y, callbacks->user_data);
            }
            else
            {
                if (callbacks == NULL || callbacks->trace_remote_start == NULL)
                    return false;
                callbacks->trace_remote_start(
                    anchor_x, anchor_y, callbacks->user_data);
            }
            return true;
        }
        else if (string_equals(hitbox->kind, "trace_drop"))
        {
            context_menu_hide(manager);
            if (callbacks == NULL || callbacks->trace_drop == NULL)
                return false;
            callbacks->trace_drop(callbacks->user_data);
            return true;
        }
        else if (string_equals(hitbox->kind, "quit_cancel"))
        {
            context_menu_hide(manager);
            return true;
        }
        else if (string_equals(hitbox->kind, "quit_confirm"))
        {
            context_menu_hide(manager);
            if (callbacks == NULL || callbacks->confirm_quit == NULL)
                return false;
            callbacks->confirm_quit(callbacks->user_data);
            return true;
        }
        return true;
    }
    context_menu_hide(manager);
    return true;
}

static ContextMenuRect clamp_anchor(
    context_menu_manager *manager,
    int frame_w,
    int frame_h)
{
    const int root_w = 180;
    const int root_h = 36 * CONTEXT_MENU_ROOT_COUNT;
    int max_x = frame_w - root_w - 10;
    int max_y = frame_h - root_h - 10;
    ContextMenuRect result;
    if (max_x < 10)
        max_x = 10;
    if (max_y < 10)
        max_y = 10;
    if (manager->anchor[0] < 10)
        manager->anchor[0] = 10;
    else if (manager->anchor[0] > max_x)
        manager->anchor[0] = max_x;
    if (manager->anchor[1] < 10)
        manager->anchor[1] = 10;
    else if (manager->anchor[1] > max_y)
        manager->anchor[1] = max_y;
    result.x1 = manager->anchor[0];
    result.y1 = manager->anchor[1];
    result.x2 = manager->anchor[0] + root_w;
    result.y2 = manager->anchor[1] + root_h;
    return result;
}

static bool add_submenu_item(
    context_menu_manager *manager,
    const char *kind,
    const char *value,
    int submenu_x,
    int submenu_w,
    int *current_y,
    int row_h)
{
    ContextMenuRect rect = {
        submenu_x + 6,
        *current_y,
        submenu_x + submenu_w - 6,
        *current_y + row_h
    };
    if (!append_hitbox(&manager->submenu_hitboxes,
                       &manager->submenu_hitbox_count, kind, value, rect))
        return false;
    *current_y += row_h;
    return true;
}

static bool build_layout(
    context_menu_manager *manager,
    int anchor_x,
    int anchor_y,
    int frame_w,
    int frame_h,
    const ContextMenuVideoSource *video_sources,
    size_t video_source_count,
    const char *const *grid_modes,
    size_t grid_mode_count,
    ContextMenuRect *root_rect,
    ContextMenuRect *submenu_rect)
{
    const int root_w = 180;
    const int root_row_h = 36;
    const int title_h = 30;
    const int header_h = 24;
    const int row_h = 32;
    int submenu_w = frame_w / 3;
    int submenu_h;
    int submenu_x;
    int submenu_y;
    int root_right;
    int button_x1;
    int button_y1;
    int current_y;
    size_t index;
    size_t configured_count = 0;
    size_t local_count = 0;
    size_t submenu_rows = 0;
    ContextMenuRect button;

    if (submenu_w < 260)
        submenu_w = 260;
    if (submenu_w > 520)
        submenu_w = 520;
    if (string_equals(manager->active_root, "video_source"))
    {
        for (index = 0; index < video_source_count; ++index)
        {
            if (string_equals(video_sources[index].origin, "configured"))
                ++configured_count;
            else if (string_equals(video_sources[index].origin, "local"))
                ++local_count;
        }
        submenu_rows = configured_count + local_count;
        submenu_h = title_h + (int)submenu_rows * row_h;
        if (configured_count != 0 && local_count != 0)
            submenu_h += header_h * 2;
        else if (configured_count != 0 || local_count != 0)
            submenu_h += header_h;
    }
    else if (string_equals(manager->active_root, "grid_select"))
        submenu_h = title_h + (int)grid_mode_count * row_h;
    else if (string_equals(manager->active_root, "overlays"))
        submenu_h = title_h + row_h * 9;
    else if (string_equals(manager->active_root, "tracing"))
        submenu_h = title_h + row_h * 3;
    else
        submenu_h = title_h + row_h * 2;

    root_rect->x1 = anchor_x;
    root_rect->y1 = anchor_y;
    root_rect->x2 = frame_w - 10 < anchor_x + root_w
                        ? frame_w - 10
                        : anchor_x + root_w;
    root_rect->y2 = frame_h - 10 < anchor_y + root_row_h * CONTEXT_MENU_ROOT_COUNT
                        ? frame_h - 10
                        : anchor_y + root_row_h * CONTEXT_MENU_ROOT_COUNT;
    root_right = frame_w - 10 < anchor_x + root_w
                     ? frame_w - 10
                     : anchor_x + root_w;
    button = context_menu_menu_button_rect(manager, frame_w, frame_h);
    button_x1 = button.x1;
    button_y1 = button.y1;
    (void)button_x1;
    if (root_right + 8 + submenu_w <= frame_w - 10)
        submenu_x = root_right + 8;
    else
    {
        submenu_x = anchor_x - submenu_w - 8;
        if (submenu_x < 10)
            submenu_x = 10;
    }
    submenu_y = button_y1 - submenu_h;
    if (submenu_y < 10)
        submenu_y = 10;
    if (submenu_y > frame_h - submenu_h - 10)
        submenu_y = frame_h - submenu_h - 10;
    submenu_rect->x1 = submenu_x;
    submenu_rect->y1 = submenu_y;
    submenu_rect->x2 = submenu_x + submenu_w;
    submenu_rect->y2 = submenu_y + submenu_h;

    clear_hitboxes(manager);
    for (index = 0; index < CONTEXT_MENU_ROOT_COUNT; ++index)
    {
        ContextMenuRect rect = {
            anchor_x,
            anchor_y + (int)index * root_row_h,
            root_rect->x2,
            anchor_y + ((int)index + 1) * root_row_h
        };
        if (!append_hitbox(&manager->root_hitboxes,
                           &manager->root_hitbox_count, "root",
                           root_order[index], rect))
            goto allocation_failure;
    }

    current_y = submenu_y + title_h;
    if (string_equals(manager->active_root, "video_source"))
    {
        const char *const origins[] = {"configured", "local"};
        size_t origin_index;
        for (origin_index = 0; origin_index < 2; ++origin_index)
        {
            const char *origin = origins[origin_index];
            size_t section_count = 0;
            for (index = 0; index < video_source_count; ++index)
                if (string_equals(video_sources[index].origin, origin))
                    ++section_count;
            if (section_count == 0)
                continue;
            current_y += header_h;
            for (index = 0; index < video_source_count; ++index)
                if (string_equals(video_sources[index].origin, origin))
                {
                    char index_text[32];
                    (void)snprintf(index_text, sizeof(index_text), "%zu", index);
                    if (!add_submenu_item(manager, "video_item", index_text,
                                          submenu_x, submenu_w, &current_y, row_h))
                        goto allocation_failure;
                }
        }
    }
    else if (string_equals(manager->active_root, "grid_select"))
    {
        for (index = 0; index < grid_mode_count; ++index)
            if (!add_submenu_item(manager, "grid_item",
                                  grid_modes[index] == NULL ? "" : grid_modes[index],
                                  submenu_x, submenu_w, &current_y, row_h))
                goto allocation_failure;
    }
    else if (string_equals(manager->active_root, "overlays"))
    {
        const char *const items[] = {
            "artificial_horizon", "star_field", "adsb", "adsb_cues",
            "radar_cues", "M1", "M2", "M3", "M4"
        };
        for (index = 0; index < sizeof(items) / sizeof(items[0]); ++index)
            if (!add_submenu_item(manager, "overlay_toggle", items[index],
                                  submenu_x, submenu_w, &current_y, row_h))
                goto allocation_failure;
    }
    else if (string_equals(manager->active_root, "tracing"))
    {
        const char *const kinds[] = {
            "trace_slew_point_start", "trace_remote_start", "trace_drop"
        };
        const char *const values[] = {"slew_point", "remote", "drop"};
        for (index = 0; index < 3; ++index)
            if (!add_submenu_item(manager, kinds[index], values[index],
                                  submenu_x, submenu_w, &current_y, row_h))
                goto allocation_failure;
    }
    else
    {
        if (!add_submenu_item(manager, "quit_cancel", "cancel", submenu_x,
                              submenu_w, &current_y, row_h) ||
            !add_submenu_item(manager, "quit_confirm", "quit", submenu_x,
                              submenu_w, &current_y, row_h))
            goto allocation_failure;
    }
    return true;

allocation_failure:
    clear_hitboxes(manager);
    return false;
}

static bool article_is_enabled(
    const context_menu_manager *manager,
    const char *article)
{
    size_t index;
    for (index = 0; index < manager->spotlight_enabled_article_count; ++index)
        if (string_equals(manager->spotlight_enabled_articles[index], article))
            return true;
    return false;
}

bool context_menu_draw(
    context_menu_manager *manager,
    IplImage *frame,
    const ContextMenuVideoSource *video_sources,
    size_t video_source_count,
    const char *const *grid_modes,
    size_t grid_mode_count,
    bool show_button)
{
    ContextMenuRect button;
    ContextMenuRect root_rect;
    ContextMenuRect submenu_rect;
    ContextMenuRect clamped;
    size_t index;
    if (manager == NULL || frame == NULL || frame->depth != IPL_DEPTH_8U ||
        frame->nChannels != 3 || frame->width <= 0 || frame->height <= 0 ||
        (video_source_count != 0 && video_sources == NULL) ||
        (grid_mode_count != 0 && grid_modes == NULL))
        return false;
    manager->last_frame_size[0] = frame->width;
    manager->last_frame_size[1] = frame->height;
    if (show_button)
    {
        button = context_menu_menu_button_rect(
            manager, frame->width, frame->height);
        cvRectangle(frame, cvPoint(button.x1, button.y1),
                    cvPoint(button.x2, button.y2),
                    cvScalar(manager->panel_fill_bgr[0],
                             manager->panel_fill_bgr[1],
                             manager->panel_fill_bgr[2], 0), CV_FILLED, 8, 0);
        cvRectangle(frame, cvPoint(button.x1, button.y1),
                    cvPoint(button.x2, button.y2),
                    cvScalar(manager->panel_border_bgr[0],
                             manager->panel_border_bgr[1],
                             manager->panel_border_bgr[2], 0), 1, 8, 0);
        draw_text_in_rect(manager, frame, "MENU", button, 13,
                          manager->text_bgr, 8, true);
    }
    if (!manager->visible)
        return true;

    clamped = clamp_anchor(manager, frame->width, frame->height);
    if (!build_layout(manager, clamped.x1, clamped.y1,
                      frame->width, frame->height,
                      video_sources, video_source_count,
                      grid_modes, grid_mode_count,
                      &root_rect, &submenu_rect))
        return false;

    cvRectangle(frame, cvPoint(root_rect.x1, root_rect.y1),
                cvPoint(root_rect.x2, root_rect.y2),
                cvScalar(manager->panel_fill_bgr[0],
                         manager->panel_fill_bgr[1],
                         manager->panel_fill_bgr[2], 0), CV_FILLED, 8, 0);
    cvRectangle(frame, cvPoint(submenu_rect.x1, submenu_rect.y1),
                cvPoint(submenu_rect.x2, submenu_rect.y2),
                cvScalar(manager->panel_fill_bgr[0],
                         manager->panel_fill_bgr[1],
                         manager->panel_fill_bgr[2], 0), CV_FILLED, 8, 0);
    cvRectangle(frame, cvPoint(root_rect.x1, root_rect.y1),
                cvPoint(root_rect.x2, root_rect.y2),
                cvScalar(manager->panel_border_bgr[0],
                         manager->panel_border_bgr[1],
                         manager->panel_border_bgr[2], 0), 1, 8, 0);
    cvRectangle(frame, cvPoint(submenu_rect.x1, submenu_rect.y1),
                cvPoint(submenu_rect.x2, submenu_rect.y2),
                cvScalar(manager->panel_border_bgr[0],
                         manager->panel_border_bgr[1],
                         manager->panel_border_bgr[2], 0), 1, 8, 0);

    for (index = 0; index < manager->root_hitbox_count; ++index)
    {
        MenuHitBox *hitbox = &manager->root_hitboxes[index];
        ContextMenuRect rect = {
            hitbox->rect[0], hitbox->rect[1],
            hitbox->rect[2], hitbox->rect[3]
        };
        if (string_equals(hitbox->value, manager->active_root))
            cvRectangle(frame, cvPoint(rect.x1, rect.y1),
                        cvPoint(rect.x2, rect.y2),
                        cvScalar(manager->active_fill_bgr[0],
                                 manager->active_fill_bgr[1],
                                 manager->active_fill_bgr[2], 0),
                        CV_FILLED, 8, 0);
        draw_text_in_rect(manager, frame, root_label(hitbox->value), rect,
                          14, manager->text_bgr, 10, false);
    }

    {
        const char *title = "Confirm Quit";
        ContextMenuRect title_rect = {
            submenu_rect.x1, submenu_rect.y1,
            submenu_rect.x2, submenu_rect.y1 + 30
        };
        if (string_equals(manager->active_root, "video_source"))
            title = "Video Source";
        else if (string_equals(manager->active_root, "grid_select"))
            title = "Grid Select";
        else if (string_equals(manager->active_root, "overlays"))
            title = "Overlays";
        else if (string_equals(manager->active_root, "tracing"))
            title = "Tracking";
        draw_text_in_rect(manager, frame, title, title_rect, 15,
                          manager->text_secondary_bgr, 10, false);
    }

    for (index = 0; index < manager->submenu_hitbox_count; ++index)
    {
        MenuHitBox *hitbox = &manager->submenu_hitboxes[index];
        ContextMenuRect rect = {
            hitbox->rect[0], hitbox->rect[1],
            hitbox->rect[2], hitbox->rect[3]
        };
        const char *label = hitbox->value;
        char dynamic_label[256];
        bool selected = false;
        if (string_equals(hitbox->kind, "video_item"))
            selected = parse_integer(hitbox->value) == manager->selected_video_index;
        else if (string_equals(hitbox->kind, "grid_item"))
            selected = string_equals(hitbox->value, manager->selected_grid_mode);
        else if (string_equals(hitbox->kind, "overlay_toggle"))
        {
            if (string_equals(hitbox->value, "artificial_horizon"))
                selected = manager->artificial_horizon_enabled;
            else if (string_equals(hitbox->value, "star_field"))
                selected = manager->star_field_enabled;
            else if (string_equals(hitbox->value, "adsb"))
                selected = manager->adsb_overlay_enabled;
            else if (string_equals(hitbox->value, "adsb_cues"))
                selected = manager->adsb_cue_overlay_enabled;
            else if (string_equals(hitbox->value, "radar_cues"))
                selected = manager->radar_cue_overlay_enabled;
            else
                selected = article_is_enabled(manager, hitbox->value);
        }
        else if (string_equals(hitbox->kind, "trace_slew_point_start"))
            selected = string_equals(manager->active_tracking_source, "slew_point");
        else if (string_equals(hitbox->kind, "trace_remote_start"))
            selected = string_equals(manager->active_tracking_source, "remote");
        if (selected)
            cvRectangle(frame, cvPoint(rect.x1, rect.y1),
                        cvPoint(rect.x2, rect.y2),
                        cvScalar(manager->active_fill_bgr[0],
                                 manager->active_fill_bgr[1],
                                 manager->active_fill_bgr[2], 0),
                        CV_FILLED, 8, 0);

        if (string_equals(hitbox->kind, "video_item"))
        {
            int source_index = parse_integer(hitbox->value);
            if (source_index >= 0 && (size_t)source_index < video_source_count)
                label = video_sources[source_index].label == NULL
                            ? ""
                            : video_sources[source_index].label;
        }
        else if (string_equals(hitbox->kind, "overlay_toggle"))
        {
            const char *state = "OFF";
            const char *name = NULL;
            if (string_equals(hitbox->value, "artificial_horizon"))
            {
                name = "Artificial Horizon";
                if (manager->artificial_horizon_enabled)
                    state = "ON";
            }
            else if (string_equals(hitbox->value, "star_field"))
            {
                name = "Star Field";
                if (manager->star_field_enabled)
                    state = "ON";
            }
            else if (string_equals(hitbox->value, "adsb"))
            {
                name = "PPI Overlay";
                if (manager->adsb_overlay_enabled)
                    state = "ON";
            }
            else if (string_equals(hitbox->value, "adsb_cues"))
            {
                name = "ADSB Boxes";
                if (manager->adsb_cue_overlay_enabled)
                    state = "ON";
            }
            else if (string_equals(hitbox->value, "radar_cues"))
            {
                name = "Radar Boxes";
                if (manager->radar_cue_overlay_enabled)
                    state = "ON";
            }
            if (name != NULL)
                (void)snprintf(dynamic_label, sizeof(dynamic_label),
                               "%s: %s", name, state);
            else
                (void)snprintf(dynamic_label, sizeof(dynamic_label),
                               "Article %s: %s", hitbox->value,
                               article_is_enabled(manager, hitbox->value)
                                   ? "ON"
                                   : "OFF");
            label = dynamic_label;
        }
        else if (string_equals(hitbox->kind, "trace_slew_point_start"))
            label = "Slew to Point";
        else if (string_equals(hitbox->kind, "trace_remote_start"))
            label = "Track Remote";
        else if (string_equals(hitbox->kind, "trace_drop"))
            label = "Drop Active Track";
        else if (string_equals(hitbox->kind, "quit_confirm"))
            label = "Quit Application";
        else if (string_equals(hitbox->kind, "quit_cancel"))
            label = "Cancel";
        draw_text_in_rect(manager, frame, label, rect, 13,
                          manager->text_bgr, 8, false);
    }
    return true;
}

bool context_menu_is_visible(const context_menu_manager *manager)
{
    return manager != NULL && manager->visible;
}

const MenuHitBox *context_menu_root_hitboxes(
    const context_menu_manager *manager,
    size_t *count)
{
    if (count != NULL)
        *count = manager == NULL ? 0 : manager->root_hitbox_count;
    return manager == NULL ? NULL : manager->root_hitboxes;
}

const MenuHitBox *context_menu_submenu_hitboxes(
    const context_menu_manager *manager,
    size_t *count)
{
    if (count != NULL)
        *count = manager == NULL ? 0 : manager->submenu_hitbox_count;
    return manager == NULL ? NULL : manager->submenu_hitboxes;
}

void context_menu_set_text_outline(
    context_menu_manager *manager,
    bool text_outline_enabled)
{
    if (manager != NULL)
        manager->text_outline_enabled = text_outline_enabled;
}
