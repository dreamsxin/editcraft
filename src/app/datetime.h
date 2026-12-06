/* ec_datetime: Edit > Insert > Customize Date/Time, and the formats that the
 * commands Date, Date Long, Time and Time Long insert (datetime.c). */
#ifndef EC_APP_DATETIME_H
#define EC_APP_DATETIME_H

#include <cui/cui.h>

#include <stdbool.h>
#include <stddef.h>

/* The four commands, in the order the dialog lists them */
enum { EC_DT_DATE = 0, EC_DT_DATE_LONG, EC_DT_TIME, EC_DT_TIME_LONG, EC_DT_COMMANDS };

/* room for a format, and for what the longest one expands to */
#define EC_DT_FORMAT_MAX 80
#define EC_DT_TEXT_MAX 4096

typedef struct ec_datetime {
    bool open;
    int which;                                       /* the command whose format the dialog shows */
    char format[EC_DT_COMMANDS][EC_DT_FORMAT_MAX];   /* what the Format field holds for each command */
    bool use_default[EC_DT_COMMANDS];                /* Use default system format, for each command */
    unsigned generation;
    char error[96];
} ec_datetime;

/* The text that Date, Date Long, Time or Time Long inserts (EC_DT_DATE
 * ... EC_DT_TIME_LONG): the system's own format while the command's flag in
 * `date_default` is set and the system has one, else its format, in the
 * macros of ec_dt_expand. A static buffer, good until the next call. */
const char *ec_app_datetime(const struct ec_app *a, int which);

/* The format the command expands with, in the macros of ec_dt_expand. */
void ec_app_datetime_format(const struct ec_app *a, int which, char *out, size_t cap);

/* What the dialog's Preview shows for the command it shows. A static buffer. */
const char *ec_datetime_preview(const struct ec_app *a);

/* The text of macro number `index` (0 .. EC_DT_MACRO_COUNT - 1) as the
 * drop-down lists it: the macro, and what it gives. */
void ec_datetime_macro_label(int index, char *out, size_t cap);

void ec_datetime_open(struct ec_app *a);
void ec_datetime_dialog(cui_ctx *ui, struct ec_app *a);

#endif
