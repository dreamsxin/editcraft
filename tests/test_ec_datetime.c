/* ec_datetime: the macros of the date and time formats (docs/附录 A §10.4),
 * expanded for moments that are fixed here, with names made here as well as
 * the English ones. */
#include "core/ec_datetime.h"
#include "test_util.h"

#include <string.h>
#include <time.h>

/* a moment: the year as written, the month from 1, the day of the week from Sunday (0) */
static struct tm ec_moment(int year, int month, int day, int wday, int hour, int minute, int second) {
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_wday = wday;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_sec = second;
    return tm;
}

/* what `format` gives for `tm` with the English names */
static const char *expand(const char *format, const struct tm *tm) {
    static char out[512];
    int n = ec_dt_expand(out, sizeof out, format, tm, ec_dt_names_english());
    CHECK(n >= 0);
    return n >= 0 ? out : "";
}

static void test_macros(void) {
    struct tm tm = ec_moment(2026, 12, 6, 0, 15, 4, 5);            /* a Sunday afternoon */
    int i;
    /* the manual's list, as it stands */
    static const char *const manual[] = {
        "d", "dd", "ddd", "dddd", "M", "MM", "MMM", "MMMM", "y", "yy", "yyyy", "gg",
        "h", "hh", "H", "HH", "m", "mm", "s", "ss", "t", "tt"
    };
    for (i = 0; i < (int)(sizeof manual / sizeof manual[0]); i++) {
        const char *name = ec_dt_macro(i);
        CHECK(name != NULL && strcmp(name, manual[i]) == 0);
    }
    CHECK(ec_dt_macro(i) == NULL);
    CHECK(ec_dt_macro(-1) == NULL);

    CHECK_STR(expand("$(yyyy)-$(MM)-$(dd)", &tm), "2026-12-06");
    CHECK_STR(expand("$(M)/$(d)/$(yy) $(y)", &tm), "12/6/26 26");
    CHECK_STR(expand("$(dddd), $(MMMM) $(d), $(yyyy)", &tm), "Sunday, December 6, 2026");
    CHECK_STR(expand("$(ddd) $(MMM)", &tm), "Sun Dec");
    CHECK_STR(expand("$(HH):$(mm):$(ss)", &tm), "15:04:05");
    CHECK_STR(expand("$(H):$(m):$(s)", &tm), "15:4:5");
    CHECK_STR(expand("$(h):$(mm) $(tt) $(t)", &tm), "3:04 PM P");
    CHECK_STR(expand("$(hh)$(t)$(gg)", &tm), "03PA.D.");
    CHECK_STR(expand("", &tm), "");
    CHECK_STR(expand("no macro here; 100% $ $(x) $(D) $() $(d", &tm), "no macro here; 100% $ $(x) $(D) $() $(d");
    CHECK_STR(expand("$$(d) $(dddddddddd)", &tm), "$6 $(dddddddddd)");
    CHECK_STR(expand("caf\xc3\xa9 $(d)", &tm), "caf\xc3\xa9 6");   /* the text between the macros is copied byte for byte */
}

/* the first hour after midnight and after noon are the twelfth of their half of the day */
static void test_halves(void) {
    struct tm tm = ec_moment(2026, 1, 1, 4, 0, 30, 0);
    CHECK_STR(expand("$(H) $(h) $(hh) $(t) $(tt)", &tm), "0 12 12 A AM");
    tm.tm_hour = 12;
    CHECK_STR(expand("$(H) $(h) $(tt)", &tm), "12 12 PM");
    tm.tm_hour = 13;
    CHECK_STR(expand("$(H) $(hh) $(tt)", &tm), "13 01 PM");
    tm.tm_hour = 23;
    CHECK_STR(expand("$(H) $(h) $(tt)", &tm), "23 11 PM");
}

/* the years are padded to what their macro asks; the last day of February is the 28th or the 29th, whatever `tm` says */
static void test_years(void) {
    struct tm tm = ec_moment(5, 2, 28, 1, 0, 0, 0);
    CHECK_STR(expand("$(yyyy) $(yy) $(y)", &tm), "0005 05 5");
    tm.tm_year = 999 - 1900;
    CHECK_STR(expand("$(yyyy) $(yy) $(y)", &tm), "0999 99 99");
    tm.tm_year = 2024 - 1900;
    tm.tm_mday = 29;
    CHECK_STR(expand("$(M)/$(d)/$(yyyy)", &tm), "2/29/2024");
}

/* the names come from the structure given, the days from Sunday and the months from January; the first
 * character of a designator that takes several bytes is all of its bytes */
static void test_names(void) {
    ec_dt_names names;
    struct tm tm = ec_moment(2026, 1, 1, 0, 9, 0, 0);
    const ec_dt_names *english = ec_dt_names_english();
    memset(&names, 0, sizeof names);
    strcpy(names.month[0], "januari");
    strcpy(names.month[11], "desember");
    strcpy(names.month_short[0], "jan");
    strcpy(names.weekday[0], "zondag");
    strcpy(names.weekday[6], "zaterdag");
    strcpy(names.weekday_short[0], "zo");
    strcpy(names.am, "\xe4\xb8\x8a\xe5\x8d\x88");                  /* two characters of three bytes each */
    strcpy(names.pm, "PM");
    strcpy(names.era, "n.C.");
    {
        char out[128];
        CHECK(ec_dt_expand(out, sizeof out, "$(MMMM) $(MMM) $(dddd) $(ddd) $(gg) $(tt) $(t)", &tm, &names) >= 0);
        CHECK_STR(out, "januari jan zondag zo n.C. \xe4\xb8\x8a\xe5\x8d\x88 \xe4\xb8\x8a");
        tm.tm_wday = 6;
        tm.tm_mon = 11;
        tm.tm_hour = 13;
        CHECK(ec_dt_expand(out, sizeof out, "$(MMMM) $(dddd) $(tt) $(t)", &tm, &names) >= 0);
        CHECK_STR(out, "desember zaterdag PM P");
        tm.tm_wday = 9;                                             /* a day of the week that is not one: Sunday, not past the array */
        tm.tm_mon = 12;
        CHECK(ec_dt_expand(out, sizeof out, "$(MMMM) $(dddd)", &tm, &names) >= 0);
        CHECK_STR(out, "januari zondag");
    }
    CHECK(strcmp(english->month[0], "January") == 0 && strcmp(english->weekday[6], "Saturday") == 0);
    CHECK(strcmp(english->am, "AM") == 0 && strcmp(english->pm, "PM") == 0 && english->era[0] != 0);
}

/* the text fits or it does not: the length comes back when it does, and -1 when it would not, with the terminator */
static void test_room(void) {
    struct tm tm = ec_moment(2026, 12, 6, 0, 15, 4, 5);
    const ec_dt_names *names = ec_dt_names_english();
    char out[64];
    size_t need = strlen(expand("$(M)/$(d)/$(yyyy)", &tm)) + 1;
    memset(out, 'x', sizeof out);
    CHECK(ec_dt_expand(out, need, "$(M)/$(d)/$(yyyy)", &tm, names) == (int)need - 1);
    CHECK(out[need - 1] == 0 && out[need] == 'x');
    memset(out, 'x', sizeof out);
    CHECK(ec_dt_expand(out, need - 1, "$(M)/$(d)/$(yyyy)", &tm, names) == -1);
    CHECK(memchr(out, 0, need - 1) != NULL);                      /* what was written before the year ends with a terminator, inside the room */
    CHECK(ec_dt_expand(out, 0, "", &tm, names) == -1);
    CHECK(ec_dt_expand(out, 1, "", &tm, names) == 0);              /* room for the terminator alone: an empty format fits */
    CHECK(ec_dt_expand(out, 1, "$(d)", &tm, names) == -1);
    memset(out, 'x', sizeof out);
    CHECK(ec_dt_expand(out, sizeof out, "$(MMMM)", &tm, names) == (int)strlen("December"));
    memset(out, 'x', sizeof out);
    CHECK(ec_dt_expand(out, strlen("December"), "$(MMMM)", &tm, names) == -1);   /* a name that would not fit whole is not written at all */
    CHECK(out[0] == 0);
}

/* the four formats the program falls back on when the system does not give its own */
static void test_defaults(void) {
    static const char *const formats[] = { "$(MM)/$(dd)/$(yyyy)", "$(dddd), $(MMMM) $(dd), $(yyyy)", "$(HH):$(mm)", "$(HH):$(mm):$(ss)" };
    struct tm tm = ec_moment(2026, 1, 2, 5, 3, 4, 5);
    CHECK_STR(expand(formats[0], &tm), "01/02/2026");
    CHECK_STR(expand(formats[1], &tm), "Friday, January 02, 2026");
    CHECK_STR(expand(formats[2], &tm), "03:04");
    CHECK_STR(expand(formats[3], &tm), "03:04:05");
}

int main(void) {
    ec_test_start();
    test_macros();
    test_halves();
    test_years();
    test_names();
    test_room();
    test_defaults();
    return TEST_RESULT("ec_datetime");
}
