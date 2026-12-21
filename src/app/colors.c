#include "app/colors.h"

#include "app/host.h"
#include "app/workspace.h"           /* ec_path_join and EC_PATH_MAX */
#include "core/ec_doc.h"             /* UTF encoding helpers */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EC_COLORS_FILE "colors.ini"
#define EC_COLORS_FILE_LIMIT (128 * 1024)
#define EC_COLORS_HEADER "EditCraft Colors"

static const char *const ec_color_areas[EC_COLOR_AREA_COUNT] = {
    "Text", "Embedded script", "Active line", "Text selection",
    "Line number", "Ruler", "Output window", "Marked line", "Cursor indicator"
};
static const char *const ec_palettes[] = { "Light", "Dark" };

static int ec_color_mode(cui_theme_mode mode) { return mode == CUI_THEME_DARK ? CUI_THEME_DARK : CUI_THEME_LIGHT; }

ec_color_pair ec_colors_resolve(const ec_colors *colors, cui_theme_mode mode, ec_color_area area, ec_color_pair fallback) {
    if (colors && (unsigned)area < EC_COLOR_AREA_COUNT) {
        const ec_color_override *entry = &colors->palette[ec_color_mode(mode)][area];
        if (entry->custom && entry->has_foreground) fallback.foreground = CUI_RGB(entry->foreground);
        if (entry->custom && entry->has_background) fallback.background = CUI_RGB(entry->background);
    }
    return fallback;
}

void ec_colors_apply_theme(cui_ctx *ui, cui_app *window, const ec_colors *colors) {
    if (!ui) return;
    bool has_window = cui_app_ui(window) == ui;
    if (has_window && !colors->follow_system) cui_app_follow_system_theme(window, false);
    cui_set_theme(ui, colors->dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
    if (has_window && colors->follow_system) cui_app_follow_system_theme(window, true);
    cui_request_redraw(ui);
}

/* A bounded, transactional INI reader. Section/key names in both formats are
 * ASCII and case-insensitive. Unrecognized sections and keys can be added
 * without changing the palette. Recognized fields must be well formed. */
static bool ec_colors_error(char *error, size_t cap, const char *fmt, ...) {
    if (error && cap) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(error, cap, fmt, ap);
        va_end(ap);
    }
    return false;
}

static unsigned char ec_color_lower(unsigned char c) { return c >= 'A' && c <= 'Z' ? (unsigned char)(c + ('a' - 'A')) : c; }

static bool ec_color_equal(const char *a, const char *b) {
    while (*a && ec_color_lower((unsigned char)*a) == ec_color_lower((unsigned char)*b)) { a++; b++; }
    return *a == *b;
}

static bool ec_color_blank(char c) { return c == ' ' || c == '\t'; }

static char *ec_color_trim(char *s) {
    while (ec_color_blank(*s)) s++;
    size_t n = strlen(s);
    while (n && ec_color_blank(s[n - 1])) s[--n] = 0;
    return s;
}

static void ec_color_comment(char *s) {
    /* The leading # of an RGB value belongs to the value. */
    for (char *p = *s ? s + 1 : s; *p; p++) {
        if ((*p == ';' || *p == '#') && ec_color_blank(p[-1])) { *p = 0; break; }
    }
}

static int ec_color_area_index(const char *name) {
    for (int i = 0; i < EC_COLOR_AREA_COUNT; i++) if (ec_color_equal(name, ec_color_areas[i])) return i;
    if (ec_color_equal(name, "Edit window")) return EC_COLOR_TEXT;
    if (ec_color_equal(name, "Line numbers")) return EC_COLOR_LINE_NUMBER;
    if (ec_color_equal(name, "Marked lines")) return EC_COLOR_MARKED_LINE;
    return -1;
}

static int ec_color_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)ec_color_lower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static bool ec_color_value(const char *s, bool legacy, uint32_t *rgb, bool *present) {
    uint32_t n = 0;
    if (*s == '#') {
        if (strlen(++s) != 6) return false;
        for (; *s; s++) {
            int digit = ec_color_hex(*s);
            if (digit < 0) return false;
            n = n * 16 + (uint32_t)digit;
        }
    } else {
        if (!legacy || !*s) return false;
        if (strcmp(s, "-1") == 0 || strcmp(s, "4294967295") == 0) {  /* CLR_INVALID */
            *rgb = 0;
            *present = false;
            return true;
        }
        for (; *s; s++) {
            if (*s < '0' || *s > '9') return false;
            uint32_t digit = (uint32_t)(*s - '0');
            if (n > (0xffffffu - digit) / 10u) return false;
            n = n * 10u + digit;
        }
        n = ((n & 0xffu) << 16) | (n & 0xff00u) | (n >> 16); /* COLORREF: 0x00BBGGRR */
    }
    *rgb = n;
    *present = true;
    return true;
}

static bool ec_color_flag(const char *s, bool *out) {
    if ((s[0] != '0' && s[0] != '1') || s[1]) return false;
    *out = s[0] == '1';
    return true;
}

static unsigned ec_colors_u16(const unsigned char *p, bool be) {
    return ((unsigned)p[be ? 0 : 1] << 8) | p[be ? 1 : 0];
}

static char *ec_colors_decode(const unsigned char *bytes, size_t n) {
    /* The format uses ASCII keys. A zero byte next to the initial ASCII
     * character is sufficient to recognize legacy INI files without a BOM. */
    bool bom_le = n >= 2 && bytes[0] == 0xff && bytes[1] == 0xfe;
    bool bom_be = n >= 2 && bytes[0] == 0xfe && bytes[1] == 0xff;
    bool le = bom_le || (n >= 2 && bytes[0] > 0 && bytes[0] < 128 && !bytes[1]);
    bool be = bom_be || (n >= 2 && bytes[1] > 0 && bytes[1] < 128 && !bytes[0]);
    size_t len = 0;
    char *text;
    if (le || be) {
        if (n % 2) return NULL;
        text = malloc(n / 2 * 3 + 1);
        if (!text) return NULL;
        for (size_t i = bom_le || bom_be ? 2u : 0u; i < n; i += 2) {
            uint32_t cp = ec_colors_u16(bytes + i, be);
            if (cp >= 0xd800 && cp <= 0xdbff && i + 3 < n) {
                uint32_t low = ec_colors_u16(bytes + i + 2, be);
                if (low >= 0xdc00 && low <= 0xdfff) {
                    cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                    i += 2;
                }
            }
            if (cp >= 0xd800 && cp <= 0xdfff) { free(text); return NULL; }
            len += (size_t)ec_utf8_encode(text + len, cp);
        }
    } else {
        size_t skip = n >= 3 && bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf ? 3u : 0u;
        len = n - skip;
        if (!ec_utf8_valid((const char *)bytes + skip, len)) return NULL;
        text = malloc(len + 1);
        if (!text) return NULL;
        memcpy(text, bytes + skip, len);
    }
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c < 32 && c != '\t' && c != '\r' && c != '\n') { free(text); return NULL; }
    }
    text[len] = 0;
    return text;
}

enum { EC_INI_UNKNOWN, EC_INI_HEADER, EC_INI_PALETTE, EC_INI_LEGACY };
enum { EC_COLOR_DEFAULT = 1, EC_COLOR_FG = 2, EC_COLOR_BG = 4 };

static bool ec_colors_parse(char *text, ec_colors *colors, int legacy_mode, char *error, size_t cap) {
    ec_colors result = { 0 };
    unsigned seen[2][EC_COLOR_AREA_COUNT] = { { 0 } };
    unsigned settings_seen = 0, line_no = 0;
    int section = EC_INI_UNKNOWN, mode = 0, area = -1;
    bool native = false, legacy = false, known_legacy_value = false;
    while (*text) {
        char *line = text;
        text += strcspn(text, "\r\n");
        if (*text) {
            char ending = *text;
            *text++ = 0;
            if (ending == '\r' && *text == '\n') text++;
        }
        line_no++;
        line = ec_color_trim(line);
        if (!*line || *line == ';' || *line == '#') continue;
        if (*line == '[') {
            section = EC_INI_UNKNOWN;
            char *end = strchr(++line, ']');
            if (!end) return ec_colors_error(error, cap, "Invalid section on line %u.", line_no);
            *end++ = 0;
            end = ec_color_trim(end);
            if (*end && *end != ';' && *end != '#') return ec_colors_error(error, cap, "Invalid section on line %u.", line_no);
            line = ec_color_trim(line);
            if (ec_color_equal(line, EC_COLORS_HEADER)) {
                section = EC_INI_HEADER;
                native = true;
            } else {
                char *name = strchr(line, '\\');
                if (!name) continue;
                *name++ = 0;
                line = ec_color_trim(line);
                area = ec_color_area_index(ec_color_trim(name));
                if (area < 0) continue;
                if (ec_color_equal(line, "Colors")) {
                    section = EC_INI_LEGACY;
                    legacy = true;
                    mode = legacy_mode;
                } else if (ec_color_equal(line, ec_palettes[0]) || ec_color_equal(line, ec_palettes[1])) {
                    section = EC_INI_PALETTE;
                    native = true;
                    mode = ec_color_equal(line, ec_palettes[1]) ? CUI_THEME_DARK : CUI_THEME_LIGHT;
                }
            }
            if (native && legacy) return ec_colors_error(error, cap, "The file mixes EditCraft and EditPlus color sections.");
            continue;
        }
        if (section == EC_INI_UNKNOWN) continue;
        char *value = strchr(line, '=');
        if (!value) return ec_colors_error(error, cap, "Expected a color setting on line %u.", line_no);
        *value++ = 0;
        line = ec_color_trim(line);
        value = ec_color_trim(value);
        ec_color_comment(value);
        value = ec_color_trim(value);
        bool ok = true;
        if (section == EC_INI_HEADER) {
            unsigned field = 0;
            if (ec_color_equal(line, "Version")) { field = 1; ok = strcmp(value, "1") == 0; }
            else if (ec_color_equal(line, "Dark")) { field = 2; ok = ec_color_flag(value, &result.dark); }
            else if (ec_color_equal(line, "FollowSystem")) { field = 4; ok = ec_color_flag(value, &result.follow_system); }
            ok = ok && !(settings_seen & field);
            settings_seen |= field;
        } else {
            unsigned field = 0;
            ec_color_override *entry = &result.palette[mode][area];
            if (ec_color_equal(line, "Default")) {
                bool system = false;
                field = EC_COLOR_DEFAULT;
                ok = ec_color_flag(value, &system);
                entry->custom = !system;
            } else if (ec_color_equal(line, "Foreground")) {
                field = EC_COLOR_FG;
                ok = ec_color_value(value, legacy, &entry->foreground, &entry->has_foreground);
            } else if (ec_color_equal(line, "Background")) {
                field = EC_COLOR_BG;
                ok = ec_color_value(value, legacy, &entry->background, &entry->has_background);
            }
            ok = ok && !(seen[mode][area] & field);
            seen[mode][area] |= field;
            if (legacy && field) known_legacy_value = true;
        }
        if (!ok) return ec_colors_error(error, cap, "Invalid or repeated color setting on line %u.", line_no);
    }
    if (native && !(settings_seen & 1u)) return ec_colors_error(error, cap, "Missing EditCraft Colors version.");
    if (!native && !known_legacy_value) return ec_colors_error(error, cap, "No recognized color settings were found.");
    for (int m = 0; m < 2; m++) for (int i = 0; i < EC_COLOR_AREA_COUNT; i++) {
        ec_color_override *entry = &result.palette[m][i];
        if (!(seen[m][i] & EC_COLOR_DEFAULT)) entry->custom = entry->has_foreground || entry->has_background;
    }
    if (native) *colors = result;
    else for (int i = 0; i < EC_COLOR_AREA_COUNT; i++) {
        if (seen[legacy_mode][i]) colors->palette[legacy_mode][i] = result.palette[legacy_mode][i];
    }
    return true;
}

bool ec_colors_load(ec_colors *colors, const char *path, cui_theme_mode legacy_mode, char *error, size_t cap) {
    if (error && cap) error[0] = 0;
    FILE *file = path && *path ? ec_host_open_read(path) : NULL;
    if (!file) return ec_colors_error(error, cap, "Could not open the color settings file.");
    unsigned char *bytes = malloc(EC_COLORS_FILE_LIMIT + 1);
    if (!bytes) {
        fclose(file);
        return ec_colors_error(error, cap, "Not enough memory to read the color settings.");
    }
    size_t n = fread(bytes, 1, EC_COLORS_FILE_LIMIT + 1, file);
    bool read_ok = !ferror(file);
    if (fclose(file) != 0) read_ok = false;
    char *text = read_ok && n <= EC_COLORS_FILE_LIMIT ? ec_colors_decode(bytes, n) : NULL;
    free(bytes);
    if (!read_ok) return ec_colors_error(error, cap, "Could not read the color settings file.");
    if (n > EC_COLORS_FILE_LIMIT) return ec_colors_error(error, cap, "The color settings file is over 128 KiB.");
    if (!text) return ec_colors_error(error, cap, "Could not decode the file as UTF-8 or UTF-16 text.");
    bool ok = ec_colors_parse(text, colors, ec_color_mode(legacy_mode), error, cap);
    free(text);
    return ok;
}

static bool ec_colors_append(char *data, size_t cap, size_t *len, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(data + *len, cap - *len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *len) return false;
    *len += (size_t)n;
    return true;
}

bool ec_colors_save(const ec_colors *colors, const char *path, char *error, size_t cap) {
    static const char suffix[] = ".editcraft.tmp";
    char data[2048];
    size_t len = 0;
    bool ok = ec_colors_append(data, sizeof data, &len, "[" EC_COLORS_HEADER "]\r\nVersion=1\r\nDark=%d\r\nFollowSystem=%d\r\n",
                               colors->dark, colors->follow_system);
    for (int m = 0; ok && m < 2; m++) for (int i = 0; ok && i < EC_COLOR_AREA_COUNT; i++) {
        const ec_color_override *entry = &colors->palette[m][i];
        ok = ec_colors_append(data, sizeof data, &len, "\r\n[%s\\%s]\r\nDefault=%d\r\n",
                              ec_palettes[m], ec_color_areas[i], !entry->custom);
        if (ok && entry->has_foreground) ok = ec_colors_append(data, sizeof data, &len, "Foreground=#%06X\r\n", (unsigned)(entry->foreground & 0xffffffu));
        if (ok && entry->has_background) ok = ec_colors_append(data, sizeof data, &len, "Background=#%06X\r\n", (unsigned)(entry->background & 0xffffffu));
    }
    if (error && cap) error[0] = 0;
    if (!ok) return ec_colors_error(error, cap, "Could not encode the color settings.");
    if (!path || !*path) return ec_colors_error(error, cap, "Choose a file for the color settings.");
    size_t path_len = strlen(path);
    char *temp = malloc(path_len + sizeof suffix);
    if (temp) {
        memcpy(temp, path, path_len);
        memcpy(temp + path_len, suffix, sizeof suffix);
        ok = ec_host_publish(path, temp, data, len, true);
        free(temp);
    } else ok = false;
    return ok || ec_colors_error(error, cap, "Could not write the color settings file.");
}

bool ec_colors_settings_load(ec_colors *colors, const char *config_dir) {
    char *path = config_dir && *config_dir ? ec_path_join(config_dir, EC_COLORS_FILE) : NULL;
    bool ok = path && (!ec_host_exists(path) || ec_colors_load(colors, path, CUI_THEME_LIGHT, NULL, 0));
    free(path);
    return ok;
}

bool ec_colors_settings_save(const ec_colors *colors, const char *config_dir) {
    char *path = config_dir && *config_dir ? ec_path_join(config_dir, EC_COLORS_FILE) : NULL;
    bool ok = path && ec_host_make_dir(config_dir) && ec_colors_save(colors, path, NULL, 0);
    free(path);
    return ok;
}

void ec_colors_page_open(ec_colors_page *page) { *page = (ec_colors_page){ .palette = -1 }; }

void ec_colors_page_pending(ec_colors_page *page, ec_colors *draft, cui_app *window) {
    ec_colors_action action = page->action;
    page->action = EC_COLORS_IDLE;
    if (action == EC_COLORS_IDLE || !cui_app_ui(window)) return;
    bool exporting = action == EC_COLORS_EXPORT;
    char path[EC_PATH_MAX] = "";
    if (!cui_app_file_dialog(window, &(cui_file_dialog_opts){
        .kind = exporting ? CUI_FILE_SAVE : CUI_FILE_OPEN,
        .title = exporting ? "Export Colors" : "Import Colors",
        .filter_name = "Color settings (*.ini)", .filter = "ini", .default_name = exporting ? "Colors.ini" : NULL
    }, path, sizeof path) || !path[0]) return;
    bool ok = exporting ? ec_colors_save(draft, path, page->message, sizeof page->message)
                        : ec_colors_load(draft, path, (cui_theme_mode)page->palette, page->message, sizeof page->message);
    page->failed = !ok;
    if (ok) snprintf(page->message, sizeof page->message, "%s", exporting ? "Color settings exported." : "Colors imported. Choose OK to apply.");
}

static void ec_colors_preview_defaults(cui_ctx *ui, ec_colors_page *page, cui_theme_mode mode) {
    static const cui_token foregrounds[EC_COLOR_AREA_COUNT] = {
        CUI_TOKEN_FOREGROUND, CUI_TOKEN_INFO, CUI_TOKEN_FOREGROUND, CUI_TOKEN_FOREGROUND,
        CUI_TOKEN_TEXT_MUTED, CUI_TOKEN_BORDER_STRONG, CUI_TOKEN_FOREGROUND, CUI_TOKEN_FOREGROUND,
        CUI_TOKEN_DANGER
    };
    static const cui_token backgrounds[EC_COLOR_AREA_COUNT] = {
        CUI_TOKEN_BACKGROUND, CUI_TOKEN_BACKGROUND, CUI_TOKEN_SURFACE_MUTED, CUI_TOKEN_ACCENT_SUBTLE,
        CUI_TOKEN_SURFACE_MUTED, CUI_TOKEN_SURFACE_MUTED, CUI_TOKEN_SURFACE_RAISED, CUI_TOKEN_BACKGROUND,
        CUI_TOKEN_BACKGROUND
    };
    cui_accent accent = cui_get_accent(ui);
    if (page->preview_cached && page->preview_mode == mode && page->preview_accent == accent) return;
    cui_ctx *sample = cui_create(&(cui_ctx_desc){ .theme = mode, .accent = accent, .no_default_fonts = true });
    for (int i = 0; i < EC_COLOR_AREA_COUNT; i++) {
        page->preview[i].foreground = cui_color_of(sample ? sample : ui, CUI_TOKEN_COLOR(foregrounds[i]));
        page->preview[i].background = cui_color_of(sample ? sample : ui, CUI_TOKEN_COLOR(backgrounds[i]));
    }
    page->preview_mode = mode;
    page->preview_accent = accent;
    page->preview_cached = sample != NULL;
    if (sample) cui_destroy(sample);
}

static uint32_t ec_colors_rgb(cui_color c) { return (uint32_t)c.r << 16 | (uint32_t)c.g << 8 | c.b; }

void ec_colors_page_draw(cui_ctx *ui, ec_colors_page *page, ec_colors *draft) {
    const int scope = 0x434f4c;
    int mode = draft->dark ? CUI_THEME_DARK : CUI_THEME_LIGHT;
    if (page->palette < 0) page->palette = draft->follow_system ? cui_get_theme_mode(ui) : mode;
    cui_push_id_int(ui, scope);
    cui_row(ui, .width = CUI_FILL, .gap = 8) {
        if (cui_select(ui, "Appearance", ec_palettes, 2, &mode, .label = "Appearance", .width = CUI_FILL,
                       .disabled = draft->follow_system)) {
            draft->dark = mode == CUI_THEME_DARK;
            page->palette = mode;
        }
        cui_select(ui, "Palette", ec_palettes, 2, &page->palette, .label = "Palette", .width = CUI_FILL);
    }
    cui_checkbox(ui, "Follow system dark mode", &draft->follow_system);
    mode = page->palette;
    cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_CENTER) {
        cui_label(ui, "Area");
        cui_select(ui, "Area", ec_color_areas, EC_COLOR_AREA_COUNT, &page->area, .width = CUI_FILL);
        ec_color_override *area_colors = &draft->palette[mode][page->area];
        bool system = !area_colors->custom;
        if (cui_checkbox(ui, "Default", &system)) area_colors->custom = !system;
    }

    int area = page->area;
    ec_color_override *entry = &draft->palette[mode][area];
    bool use_default = !entry->custom;
    ec_colors_preview_defaults(ui, page, (cui_theme_mode)mode);
    ec_color_pair pair = ec_colors_resolve(draft, (cui_theme_mode)mode, (ec_color_area)area, page->preview[area]);
    cui_push_id_int(ui, mode * EC_COLOR_AREA_COUNT + area);
    cui_row(ui, .width = CUI_FILL, .gap = 12) {
        cui_column(ui, .gap = 3) {
            cui_label(ui, "Foreground");
            cui_disabled_scope(ui, use_default) {
                if (cui_color_picker(ui, "Foreground", &pair.foreground)) {
                    entry->foreground = ec_colors_rgb(pair.foreground);
                    entry->has_foreground = true;
                }
            }
        }
        cui_column(ui, .gap = 3) {
            cui_label(ui, "Background");
            cui_disabled_scope(ui, use_default || area == EC_COLOR_CURSOR_INDICATOR) {
                if (cui_color_picker(ui, "Background", &pair.background)) {
                    entry->background = ec_colors_rgb(pair.background);
                    entry->has_background = true;
                }
            }
        }
        cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER,
                .pad = 6, .bg = pair.background, .border = 1, .border_color = CUI_COLOR_BORDER, .radius = 6) {
            cui_text(ui, "Aa  0123", .font = CUI_FONT_MONO, .size = 13, .color = pair.foreground, .nowrap = true);
        }
    }
    cui_pop_id(ui);
    cui_row(ui, .width = CUI_FILL, .gap = 6) {
        if (cui_button(ui, "Import", .size = CUI_SIZE_SM)) page->action = EC_COLORS_IMPORT;
        if (cui_button(ui, "Export", .size = CUI_SIZE_SM)) page->action = EC_COLORS_EXPORT;
        if (cui_button(ui, "Reset Default", .size = CUI_SIZE_SM)) {
            memset(draft->palette, 0, sizeof draft->palette);
            page->failed = false;
            snprintf(page->message, sizeof page->message, "Both palettes reset. Choose OK to apply.");
        }
    }
    if (page->action != EC_COLORS_IDLE) cui_request_wakeup(ui, 0);
    if (page->message[0]) cui_text(ui, page->message, .size = 11, .color = page->failed ? CUI_COLOR_DANGER : CUI_COLOR_TEXT_MUTED);
    cui_pop_id(ui);
}
