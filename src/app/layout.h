#ifndef EC_LAYOUT_H
#define EC_LAYOUT_H

#include <cui/cui.h>
#include <stdio.h>

enum { EC_LAYOUT_SIDE_LEFT, EC_LAYOUT_SIDE_RIGHT };
enum { EC_LAYOUT_TABS_BOTTOM, EC_LAYOUT_TABS_TOP };
enum {
    EC_LAYOUT_TAB_ROWS_MAX = 8,
    EC_LAYOUT_TAB_CHARS_MIN = 5,
    EC_LAYOUT_TAB_CHARS_MAX = 50,
    EC_LAYOUT_LINE_DIGITS_MAX = 20
};

typedef struct ec_layout_prefs {
    int side_panel, document_tabs;
    int tab_min_rows, tab_max_rows;
    int tab_min_chars, tab_max_chars;
    int line_number_min_digits;
    bool active_tab_color, title_full_path, status_file_size;
} ec_layout_prefs;

typedef struct ec_layout_draft {
    ec_layout_prefs value;
    char min_rows[16], max_rows[16], min_chars[16], max_chars[16], line_digits[16];
    char error[128];
} ec_layout_draft;

ec_layout_prefs ec_layout_defaults(void);
void ec_layout_draft_open(ec_layout_draft *draft, const ec_layout_prefs *prefs);
void ec_layout_page(cui_ctx *ui, ec_layout_draft *draft);
/* On failure, leaves prefs unchanged and supplies the error shown on the page. */
bool ec_layout_draft_apply(ec_layout_draft *draft, ec_layout_prefs *prefs);

/* Layout section of session.ini. Initialize prefs from defaults before reading,
 * pass each key in [layout], then call finish_read to validate pairs. */
bool ec_layout_read_key(ec_layout_prefs *prefs, const char *key, const char *value);
void ec_layout_finish_read(ec_layout_prefs *prefs);
bool ec_layout_write_ini(FILE *f, const ec_layout_prefs *prefs);

float ec_layout_tab_width(const ec_layout_prefs *prefs, float text_width, float char_width, float chrome_width);
/* Returns the number of rows and their exclusive ends. The last row owns any
 * overflow. A positive row_limit caps the number of visible rows. */
int ec_layout_tab_rows(const ec_layout_prefs *prefs, const float *widths, int count,
                       float available_width, float gap, int row_limit, int row_ends[EC_LAYOUT_TAB_ROWS_MAX]);

struct ec_app;
bool ec_layout_tabs_native(const ec_layout_prefs *prefs);
void ec_layout_tabs(cui_ctx *ui, struct ec_app *a);

#endif
