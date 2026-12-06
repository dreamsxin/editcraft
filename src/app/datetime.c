/* ec_datetime: what Edit > Insert > Date, Date Long, Time and Time Long put
 * in the document, and the dialog that changes it (docs/附录 A §5.13, §10.4).
 * A format is text with macros in it, $(d) $(dd) ..., which the core expands
 * (ec_dt_expand). While a command's "Use default system format" is on it takes
 * the format the system shows dates and times in; what the platform gives is
 * in the macros already (ec_host_dt_format). */
#include "app/app.h"
#include "app/host.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *const ec__commands[EC_DT_COMMANDS] = { "Date", "Date Long", "Time", "Time Long" };

/* what a command inserts when neither the user nor the system says */
static const char *const ec__fallback[EC_DT_COMMANDS] = {
    "$(MM)/$(dd)/$(yyyy)", "$(dddd), $(MMMM) $(dd), $(yyyy)", "$(HH):$(mm)", "$(HH):$(mm):$(ss)"
};

/* what each macro gives, in the order ec_dt_macro lists the macros, as the drop-down shows them */
static const char *const ec__meanings[] = {
    "day of the month, without a leading zero", "day of the month",
    "day of the week, short", "day of the week",
    "month, without a leading zero", "month",
    "month, short", "month",
    "year without the century", "year without the century, two digits", "year",
    "era",
    "hour of the half of the day, without a leading zero", "hour of the half of the day",
    "hour, without a leading zero", "hour",
    "minute, without a leading zero", "minute",
    "second, without a leading zero", "second",
    "AM or PM, first character", "AM or PM",
};
typedef char ec__meanings_match[(sizeof ec__meanings / sizeof ec__meanings[0]) == EC_DT_MACRO_COUNT ? 1 : -1];

/* the words of the user's language, read once */
static const ec_dt_names *ec__names(void) {
    static ec_dt_names names;
    static bool read, ok;
    if (!read) {
        ok = ec_host_dt_names(&names);
        read = true;
    }
    return ok ? &names : ec_dt_names_english();
}

/* `format` as it stands now: a static buffer, good until the next call, empty for one that does not fit */
static const char *ec__text(const char *format) {
    static char text[EC_DT_TEXT_MAX];
    time_t now = time(NULL);
    if (ec_dt_expand(text, sizeof text, format, localtime(&now), ec__names()) < 0) return "";
    return text;
}

void ec_app_datetime_format(const ec_app *a, int which, char *out, size_t cap) {
    out[0] = 0;
    if (which < 0 || which >= EC_DT_COMMANDS || cap < 2) return;
    if (a->date_default[which] && ec_host_dt_format(which, out, cap)) return;
    snprintf(out, cap, "%s", a->date_format[which][0] ? a->date_format[which] : ec__fallback[which]);
}

const char *ec_app_datetime(const ec_app *a, int which) {
    char format[EC_DT_FORMAT_MAX * 4];       /* the system's format, in macros, can be longer than one that is typed */
    const char *text;
    if (which < 0 || which >= EC_DT_COMMANDS) return "";
    ec_app_datetime_format(a, which, format, sizeof format);
    text = ec__text(format);
    return *text ? text : ec__text(ec__fallback[which]);
}

const char *ec_datetime_preview(const ec_app *a) {
    const ec_datetime *d = &a->datetime;
    if (d->which < 0 || d->which >= EC_DT_COMMANDS) return "";
    return ec__text(d->format[d->which]);
}

void ec_datetime_macro_label(int index, char *out, size_t cap) {
    out[0] = 0;
    if (index < 0 || index >= EC_DT_MACRO_COUNT || cap < 2) return;
    snprintf(out, cap, "$(%s)    %s", ec_dt_macro(index), ec__meanings[index]);
}

void ec_datetime_open(ec_app *a) {
    ec_datetime *d = &a->datetime;
    int i;
    for (i = 0; i < EC_DT_COMMANDS; i++) {
        snprintf(d->format[i], sizeof d->format[i], "%s", a->date_format[i][0] ? a->date_format[i] : ec__fallback[i]);
        d->use_default[i] = a->date_default[i];
        if (d->use_default[i]) ec_host_dt_format(i, d->format[i], sizeof d->format[i]);   /* the field shows the system's format; when there is none it keeps what was put there */
    }
    d->which = EC_DT_DATE;
    d->error[0] = 0;
    d->generation++;
    d->open = true;
}

void ec_datetime_dialog(cui_ctx *ui, ec_app *a) {
    ec_datetime *d = &a->datetime;
    bool submit = false, was_default;
    int which = d->which >= 0 && d->which < EC_DT_COMMANDS ? d->which : EC_DT_DATE;
    char preview[256];
    snprintf(preview, sizeof preview, "%s", d->which == which ? ec_datetime_preview(a) : "");
    a->dialog_open = true;
    cui_dialog(ui, "Customize Date/Time", &d->open,
               .description = "What the Insert commands put in the document. A macro is $( ) around its name; other characters go in as they are.",
               .width = 600) {
        cui_push_id_int(ui, (int)d->generation);   /* the controls are new each time it opens */
        cui_select(ui, "command", ec__commands, EC_DT_COMMANDS, &d->which, .label = "Commands", .width = CUI_FILL);
        if (d->which < 0) d->which = 0;
        if (d->which >= EC_DT_COMMANDS) d->which = EC_DT_COMMANDS - 1;
        cui_push_id_int(ui, d->which);              /* the format is each command's own */
        {
            int flags;
            cui_row(ui, .gap = 8) {
                flags = cui_input(ui, "format", d->format[d->which], sizeof d->format[d->which],
                                  .label = "Format", .read_only = d->use_default[d->which],
                                  .hint = "A macro is $( ) around its name; other characters go in as they are.",
                                  .error = d->error[0] ? d->error : NULL, .width = CUI_FILL);
                cui_menu(ui, "Insert macro", .width = 120) {
                    for (int m = 0; m < EC_DT_MACRO_COUNT; m++) {
                        const char *name = ec_dt_macro(m);
                        char item[96];
                        size_t n, add;
                        ec_datetime_macro_label(m, item, sizeof item);
                        if (!cui_menu_item(ui, item, .disabled = d->use_default[d->which])) continue;
                        n = strlen(d->format[d->which]);          /* at the end of the format: the interface library does not say where the field's caret is */
                        add = strlen(name) + 3;
                        if (n + add < sizeof d->format[d->which]) snprintf(d->format[d->which] + n, sizeof d->format[d->which] - n, "$(%s)", name);
                    }
                }
            }
            if (flags & CUI_CHANGED) d->error[0] = 0;
            submit = (flags & CUI_SUBMITTED) != 0;
        }
        cui_pop_id(ui);
        was_default = d->use_default[d->which];
        cui_checkbox(ui, "Use default system format", &d->use_default[d->which]);
        if (!was_default && d->use_default[d->which])          /* turned on: the field shows the system's format from now on */
            ec_host_dt_format(d->which, d->format[d->which], sizeof d->format[d->which]);
        cui_input(ui, "preview", preview, sizeof preview, .label = "Preview", .read_only = true, .width = CUI_FILL);
        cui_dialog_footer(ui) {
            if (cui_button(ui, "Cancel")) d->open = false;
            if (cui_button(ui, "OK", .variant = CUI_BUTTON_PRIMARY)) submit = true;
        }
        cui_pop_id(ui);
    }
    if (!d->open || !submit) return;
    for (which = 0; which < EC_DT_COMMANDS; which++) {
        if (d->use_default[which] || d->format[which][0]) continue;
        snprintf(d->error, sizeof d->error, "The format for %s is empty. Enter one, or use the default system format.", ec__commands[which]);
        d->which = which;                                       /* the dialog turns to that command to show it */
        return;
    }
    d->open = false;
    for (which = 0; which < EC_DT_COMMANDS; which++) {
        a->date_default[which] = d->use_default[which];
        if (!d->use_default[which]) snprintf(a->date_format[which], sizeof a->date_format[which], "%s", d->format[which]);
    }
}
