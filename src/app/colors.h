/* Colors preferences. Each palette overrides individual editor regions while
 * CUI supplies the base light or dark theme and platform appearance events. */
#ifndef EC_COLORS_H
#define EC_COLORS_H

#include <cui/cui_app.h>

#include <stddef.h>
#include <stdint.h>

typedef enum ec_color_area {
    EC_COLOR_TEXT,
    EC_COLOR_EMBEDDED_SCRIPT,
    EC_COLOR_ACTIVE_LINE,
    EC_COLOR_TEXT_SELECTION,
    EC_COLOR_LINE_NUMBER,
    EC_COLOR_RULER,
    EC_COLOR_OUTPUT_WINDOW,
    EC_COLOR_MARKED_LINE,
    EC_COLOR_CURSOR_INDICATOR,   /* View > Cursor Indicator: the foreground is the indicator's colour */
    EC_COLOR_AREA_COUNT
} ec_color_area;

typedef struct ec_color_override {
    uint32_t foreground, background;   /* 0xRRGGBB */
    bool custom;
    bool has_foreground, has_background;
} ec_color_override;

typedef struct ec_colors {
    ec_color_override palette[2][EC_COLOR_AREA_COUNT];  /* indexed by cui_theme_mode */
    bool dark;                         /* manual mode and the startup fallback */
    bool follow_system;
} ec_colors;                           /* zero initialization keeps CUI's light defaults */

typedef struct ec_color_pair {
    cui_color foreground, background;
} ec_color_pair;

/* Return the active palette's enabled overrides, using the caller's CUI
 * tokens for missing/default channels. Pass CUI_TRANSPARENT for an optional
 * layer that should be drawn only when its channel is overridden. */
ec_color_pair ec_colors_resolve(const ec_colors *colors, cui_theme_mode mode, ec_color_area area, ec_color_pair fallback);

/* Set the native window's follow flag and the CUI base theme after committing
 * a change to dark/follow_system. NULL uses CUI's current app if it owns ui.
 * At startup put dark/follow_system into cui_app_desc before creating it. */
void ec_colors_apply_theme(cui_ctx *ui, cui_app *window, const ec_colors *colors);

/* Read a versioned EditCraft file or import known EditPlus areas into the
 * selected palette using Windows COLORREF values. Other areas and appearance
 * settings are kept on legacy import. On failure, colors is left untouched. */
bool ec_colors_load(ec_colors *colors, const char *path, cui_theme_mode legacy_mode, char *error, size_t cap);
bool ec_colors_save(const ec_colors *colors, const char *path, char *error, size_t cap);

/* Session sidecar in the same directory as session.ini. */
bool ec_colors_settings_load(ec_colors *colors, const char *config_dir);
bool ec_colors_settings_save(const ec_colors *colors, const char *config_dir);

typedef enum ec_colors_action {
    EC_COLORS_IDLE,
    EC_COLORS_IMPORT,
    EC_COLORS_EXPORT
} ec_colors_action;

typedef struct ec_colors_page {
    int area, palette;
    ec_colors_action action;
    bool failed;
    char message[128];
    bool preview_cached;
    cui_theme_mode preview_mode;
    cui_accent preview_accent;
    ec_color_pair preview[EC_COLOR_AREA_COUNT];
} ec_colors_page;

/* The host owns draft lifetime. Open resets only the page controls. Draw
 * changes the draft and queues native dialogs; service those at frame start
 * while Preferences is still open. NULL window uses CUI's current app. */
void ec_colors_page_open(ec_colors_page *page);
void ec_colors_page_draw(cui_ctx *ui, ec_colors_page *page, ec_colors *draft);
void ec_colors_page_pending(ec_colors_page *page, ec_colors *draft, cui_app *window);

#endif
