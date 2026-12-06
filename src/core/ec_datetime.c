#include "ec_datetime.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static const char *const ec__macros[] = {
    "d", "dd", "ddd", "dddd", "M", "MM", "MMM", "MMMM", "y", "yy", "yyyy", "gg",
    "h", "hh", "H", "HH", "m", "mm", "s", "ss", "t", "tt"
};
typedef char ec__macro_count_check[(sizeof ec__macros / sizeof ec__macros[0]) == EC_DT_MACRO_COUNT ? 1 : -1];

const char *ec_dt_macro(int index) {
    return index >= 0 && index < (int)(sizeof ec__macros / sizeof ec__macros[0]) ? ec__macros[index] : NULL;
}

static const ec_dt_names ec__english = {
    { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" },
    { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" },
    { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" },
    { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" },
    "AM", "PM", "A.D."
};

const ec_dt_names *ec_dt_names_english(void) { return &ec__english; }

/* the code of each macro: its number among them, plus one */
enum {
    EC__DAY = 1, EC__DAY2, EC__WEEKDAY_SHORT, EC__WEEKDAY,
    EC__MONTH, EC__MONTH2, EC__MONTH_SHORT, EC__MONTH_NAME,
    EC__YEAR, EC__YEAR2, EC__YEAR4, EC__ERA,
    EC__HOUR12, EC__HOUR12_2, EC__HOUR, EC__HOUR2, EC__MINUTE, EC__MINUTE2, EC__SECOND, EC__SECOND2,
    EC__DESIGNATOR_1, EC__DESIGNATOR
};

static int ec__code(const char *name) {
    for (int i = 0; i < (int)(sizeof ec__macros / sizeof ec__macros[0]); i++)
        if (strcmp(ec__macros[i], name) == 0) return i + 1;
    return 0;
}

/* where the text goes, and whether it has run out of room */
typedef struct { char *out; size_t cap, len; bool full; } ec__sink;

static void ec__put(ec__sink *s, const char *text, size_t n) {
    if (s->full) return;
    if (n > s->cap - s->len - 1) {                   /* no room for all of it: nothing of it is written */
        s->full = true;
        return;
    }
    memcpy(s->out + s->len, text, n);
    s->len += n;
}

/* a number in `width` digits at least, with leading zeros */
static void ec__number(ec__sink *s, int value, int width) {
    char digits[16];
    int n = snprintf(digits, sizeof digits, "%0*d", width, value);
    if (n > 0) ec__put(s, digits, (size_t)n);
}

/* the first character of the text, which may take more than one byte */
static void ec__first(ec__sink *s, const char *text) {
    unsigned char lead = (unsigned char)text[0];
    size_t n = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1, len = strlen(text);
    ec__put(s, text, n < len ? n : len);
}

int ec_dt_expand(char *out, size_t cap, const char *format, const struct tm *tm, const ec_dt_names *names) {
    ec__sink s;
    const char *p = format;
    int year = tm->tm_year + 1900, hour12 = tm->tm_hour % 12;
    int wday = tm->tm_wday, mon = tm->tm_mon;
    const char *designator = tm->tm_hour < 12 ? names->am : names->pm;
    if (!cap) return -1;
    s.out = out;
    s.cap = cap;
    s.len = 0;
    s.full = false;
    if (!hour12) hour12 = 12;
    if (wday < 0 || wday > 6) wday = 0;
    if (mon < 0 || mon > 11) mon = 0;
    while (*p) {
        int code = 0;
        const char *text = NULL, *close = p + 2;
        char name[9];
        if (p[0] == '$' && p[1] == '(') {
            while (*close && *close != ')' && close - p < 10) close++;
            if (*close == ')' && close - (p + 2) <= 8) {
                size_t n = (size_t)(close - (p + 2));
                memcpy(name, p + 2, n);
                name[n] = 0;
                code = ec__code(name);
            }
        }
        if (code) {
            switch (code) {
            case EC__DAY: case EC__DAY2: ec__number(&s, tm->tm_mday, code == EC__DAY2 ? 2 : 0); break;
            case EC__MONTH: case EC__MONTH2: ec__number(&s, mon + 1, code == EC__MONTH2 ? 2 : 0); break;
            case EC__YEAR: ec__number(&s, year % 100, 0); break;
            case EC__YEAR2: ec__number(&s, year % 100, 2); break;
            case EC__YEAR4: ec__number(&s, year, 4); break;
            case EC__HOUR12: case EC__HOUR12_2: ec__number(&s, hour12, code == EC__HOUR12_2 ? 2 : 0); break;
            case EC__HOUR: case EC__HOUR2: ec__number(&s, tm->tm_hour, code == EC__HOUR2 ? 2 : 0); break;
            case EC__MINUTE: case EC__MINUTE2: ec__number(&s, tm->tm_min, code == EC__MINUTE2 ? 2 : 0); break;
            case EC__SECOND: case EC__SECOND2: ec__number(&s, tm->tm_sec, code == EC__SECOND2 ? 2 : 0); break;
            case EC__WEEKDAY: text = names->weekday[wday]; break;
            case EC__WEEKDAY_SHORT: text = names->weekday_short[wday]; break;
            case EC__MONTH_NAME: text = names->month[mon]; break;
            case EC__MONTH_SHORT: text = names->month_short[mon]; break;
            case EC__ERA: text = names->era; break;
            case EC__DESIGNATOR: text = designator; break;
            case EC__DESIGNATOR_1: ec__first(&s, designator); break;
            }
            if (text) ec__put(&s, text, strlen(text));
            p = close + 1;
        } else if (p[0] == '$' && p[1] == '(' && *close == ')') {   /* $( ) with something else inside: as it stands */
            ec__put(&s, p, (size_t)(close + 1 - p));
            p = close + 1;
        } else {
            ec__put(&s, p, 1);                                       /* a character of the text, one byte of it at a time */
            p++;
        }
        if (s.full) break;
    }
    out[s.len] = 0;
    return s.full ? -1 : (int)s.len;
}
