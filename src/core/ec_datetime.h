/* ec_datetime: the date and time formats of EditPlus (docs/附录 A §10.4).
 * Pure C99: the interface library is not involved, and the names that go with
 * a date are given by the caller. */
#ifndef EC_DATETIME_H
#define EC_DATETIME_H

#include <stddef.h>
#include <time.h>

/* The words a date and a time are written with, in the language the user
 * reads: the months and the days of the week (Sunday first), in full and
 * short; the designators of the two halves of the day; the era. */
#define EC_DT_NAME_MAX 48
typedef struct ec_dt_names {
    char month[12][EC_DT_NAME_MAX], month_short[12][EC_DT_NAME_MAX];
    char weekday[7][EC_DT_NAME_MAX], weekday_short[7][EC_DT_NAME_MAX];
    char am[EC_DT_NAME_MAX], pm[EC_DT_NAME_MAX], era[EC_DT_NAME_MAX];
} ec_dt_names;

/* the English names, for a system that does not say its own */
const ec_dt_names *ec_dt_names_english(void);

/* how many macros there are */
enum { EC_DT_MACRO_COUNT = 22 };

/* The name inside the parentheses of each macro, in the order the manual
 * lists them: "d", "dd", "ddd", ... ; NULL past the last one. */
const char *ec_dt_macro(int index);

/* `format` as it stands for the moment `tm`. A macro is $( ) around one of
 * the names ec_dt_macro lists, and case makes a difference: the day of the
 * month, the day of the week and the month by their names, the year, the era,
 * the hour of the half of the day (h, hh) or of the day (H, HH), the minute,
 * the second, the designator (t is its first character, tt all of it). Two
 * letters mean a leading zero; y, yy and yyyy are the year without the
 * century, in two digits and in four. Everything else in `format` is copied
 * as it stands, and so is a $( ) that holds anything else. Returns the length
 * of the text, without its terminator, or -1 when it does not fit in `cap`
 * bytes. */
int ec_dt_expand(char *out, size_t cap, const char *format, const struct tm *tm, const ec_dt_names *names);

#endif
