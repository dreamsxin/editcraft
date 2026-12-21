/* Compare once in the same coordinate system as cui_diff_view. Keep a
 * separate index of the original lines, including ones with no viewer row. */
#include "app/diff.h"
#include "core/ec_doc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { DIFF_BYTES = 1024 * 1024, DIFF_LINES = 10000, DIFF_LINE = 1024, DIFF_SEARCHES = 65536 };
static const char no_memory[] = "Not enough memory to compare the texts.";
static const char empty_match[] = "The ignore pattern must not match empty text.";

bool ec_diff_filtered(const ec_diff_rules *rules) {
    return rules && (rules->ignore_space || rules->ignore_case || rules->ignore_blank || rules->pattern[0]);
}

void ec_diff_free(ec_diff_data *data) {
    if (!data) return;
    for (int side = 0; side < 2; side++) {
        free(data->text[side]);
        free(data->map[side]);
        free(data->source[side]);
    }
    free(data->hunks);
    *data = (ec_diff_data){0};
}

void ec_diff_range(const ec_diff_data *data, int side, int start, int count, size_t *begin, size_t *end) {
    if (begin) *begin = 0;
    if (end) *end = 0;
    if (!data || side < 0 || side > 1 || start < 0 || count < 0) return;
    int n = data->lines[side], rows = n - data->ignored[side];
    if (start > rows || count > rows - start || !n) return;
    const ec_diff_line *map = data->map[side];
    const int *source = data->source[side];
    size_t pos = start == rows ? map[n - 1].end : map[source[start]].begin;
    if (begin) *begin = pos;
    if (end) *end = count ? map[source[start + count - 1]].end : pos;
}

typedef struct diff_filter {
    const ec_diff_rules *rules;
    int flags, searches;
    clock_t started;
    bool byte_repeat;
} diff_filter;

static const char *check_pattern(diff_filter *filter) {
    const char *p = filter->rules->pattern;
    if (!*p) return NULL;
    if (!memchr(p, 0, sizeof filter->rules->pattern) || !ec_utf8_valid(p, strlen(p)) || strpbrk(p, "\r\n"))
        return "Use a single-line UTF-8 ignore pattern of at most 255 bytes.";
    /* CUI uses recursion for repeated groups. Its greedy byte sets advance by
     * bytes but backtrack by characters. Keep those repeats on ASCII input. */
    bool byte_set = false;
    const char *first_set = strchr(p, '['), *last_set = strrchr(p, ']');
    for (const char *s = p; *s; s++) {
        if (*s == ')' && s[1] && strchr("*+{", s[1])) return "Repeated groups are not supported in ignore patterns.";
        if (*s == '[' && s[1] == '^') byte_set = true;
        if (*s == '\\' && s[1] && strchr("DWS", s[1])) byte_set = true;
        if (*s == '\\' && s[1] == 'x' && s[2] && strchr("89abcdefABCDEF", s[2])) byte_set = true;
        if ((unsigned char)*s >= 128 && first_set && last_set && first_set < s && s < last_set) byte_set = true;
    }
    filter->byte_repeat = byte_set && strpbrk(p, "*+{") != NULL;
    filter->flags = filter->rules->ignore_case ? CUI_REGEX_ICASE : 0;
    filter->started = clock();
    /* Probe the empty input and both sides of a word boundary. Also reject
     * zero-width matches at runtime, where alternatives may depend on context. */
    static const char *const probe[] = {"", "a", "a"};
    for (int i = 0; i < 3; i++) {
        cui_regex_match m;
        const char *error = NULL;
        int status = cui_regex_search(p, filter->flags, probe[i], (int)strlen(probe[i]), i == 2 ? 1 : 0, &m, &error);
        if (status < 0) return error ? error : "Invalid ignore pattern.";
        if (status && m.start == m.end) return empty_match;
    }
    return NULL;
}

/* Search the original line with a moving offset, so ^ and word boundaries
 * retain their meaning after each match. CUI limits a single search; cap
 * the number and total time of searches across BOTH sides as well. */
static const char *remove_matches(diff_filter *filter, const char *line, int len, char *dst, int *written) {
    if (filter->byte_repeat) {
        for (int i = 0; i < len; i++) if ((unsigned char)line[i] >= 128)
            return "Use ASCII character classes or . for repeats on UTF-8 text.";
    }
    int from = 0, used = 0;
    do {
        clock_t now = clock();
        if (++filter->searches > DIFF_SEARCHES || now == (clock_t)-1 || filter->started == (clock_t)-1 ||
            now < filter->started || (double)now - (double)filter->started > CLOCKS_PER_SEC / 2.0)
            return "Ignore pattern exceeded the comparison budget. Simplify the pattern.";
        cui_regex_match m;
        const char *error = NULL;
        int status = cui_regex_search(filter->rules->pattern, filter->flags, line, len, from, &m, &error);
        if (status < 0) return error ? error : "Ignore pattern search failed.";
        if (!status) break;
        if (m.end <= m.start) return empty_match;
        if (m.end < len && ((unsigned char)line[m.end] & 0xc0) == 0x80)
            return "The ignore pattern splits a UTF-8 character.";
        memcpy(dst + used, line + from, (size_t)(m.start - from));
        used += m.start - from;
        from = m.end;
    } while (from < len);
    memcpy(dst + used, line + from, (size_t)(len - from));
    *written = used + len - from;
    return NULL;
}

static const char *normalize(ec_diff_data *data, int side, const char *input, diff_filter *filter) {
    const ec_diff_rules *rules = filter->rules;
    size_t len = 0;
    while (len <= DIFF_BYTES && input[len]) len++;
    if (len > DIFF_BYTES) return "The text exceeds 1 MiB.";
    if (!ec_utf8_valid(input, len)) return "Expected UTF-8 text.";
    size_t limit = len < DIFF_LINES ? len : DIFF_LINES;
    char *text = data->text[side] = malloc(len + 1);
    if (limit) {
        data->map[side] = malloc(limit * sizeof *data->map[side]);
        data->source[side] = malloc(limit * sizeof *data->source[side]);
        if (!data->map[side] || !data->source[side]) return no_memory;
    }
    if (!text) return no_memory;
    size_t used = 0, pos = 0;
    int rows = 0;
    while (pos < len) {
        if (data->lines[side] == DIFF_LINES) return "The text exceeds 10,000 lines.";
        size_t start = pos;
        while (pos < len && input[pos] != '\r' && input[pos] != '\n') pos++;
        int length = (int)(pos - start);
        if (length > DIFF_LINE) return "A line exceeds the viewer's 1,024-byte limit.";
        int term = 0;
        if (pos < len) {
            term = 1;
            if (input[pos] == '\r') {
                if (input[pos + 1] == '\n') term = 2;
                else data->bare_cr = true;
            }
            pos += (size_t)term;
        }
        int index = data->lines[side]++;
        ec_diff_line *original = &data->map[side][index];
        *original = (ec_diff_line){start, pos, -1};
        char stripped[DIFF_LINE];
        const char *line = input + start;
        if (rules->pattern[0]) {
            const char *error = remove_matches(filter, line, length, stripped, &length);
            if (error) return error;
            line = stripped;
        }
        size_t before = used;
        bool blank = true;
        for (int i = 0; i < length; i++) {
            char c = line[i];
            if (c == ' ' || c == '\t') {
                if (rules->ignore_space) continue;
            } else blank = false;
            if (rules->ignore_case && c >= 'A' && c <= 'Z') c = (char)(c + ('a' - 'A'));
            text[used++] = c;
        }
        /* CUI has no row for a zero-byte unterminated suffix. Keep the
         * original range in the map even when filtering erased that suffix. */
        if ((rules->ignore_blank && blank) || (before == used && !term)) {
            used = before;
            data->ignored[side]++;
            continue;
        }
        if (term == 2) text[used++] = '\r';
        if (term) text[used++] = '\n';
        original->row = rows;
        data->source[side][rows++] = index;
    }
    text[used] = 0;
    return NULL;
}

bool ec_diff_build(ec_diff_data *out, const char *left, const char *right,
                   const ec_diff_rules *rules, char *error, size_t cap) {
    return ec_diff_build_aligned(out, left, right, rules, NULL, error, cap);
}

static const char *map_alignment(ec_diff_data *out, const ec_diff_alignment *alignment) {
    if (!alignment) return NULL;
    if (alignment->count < 0 || alignment->count > EC_DIFF_ANCHORS) return "Invalid alignment count.";
    int a = -1, b = -1;
    for (int i = 0; i < alignment->count; i++) {
        cui_diff_anchor pair = alignment->pairs[i];
        if (pair.old_line <= a || pair.new_line <= b || pair.old_line >= out->lines[0] || pair.new_line >= out->lines[1])
            return "Alignment lines must be in range and strictly increasing on both sides.";
        a = pair.old_line;
        b = pair.new_line;
        cui_diff_anchor row = {out->map[0][a].row, out->map[1][b].row};
        if (row.old_line < 0 || row.new_line < 0) return "A rule hides an aligned line. Remove the pair or change the rules.";
        out->viewer.pairs[out->viewer.count++] = row;
    }
    return NULL;
}

bool ec_diff_build_aligned(ec_diff_data *out, const char *left, const char *right, const ec_diff_rules *rules,
                           const ec_diff_alignment *alignment, char *error, size_t cap) {
    static const ec_diff_rules exact = {0};
    diff_filter filter = {0};
    filter.rules = rules ? rules : &exact;
    if (error && cap) *error = 0;
    if (out) *out = (ec_diff_data){0};
    const char *failure = !out || !left || !right ? "Two text inputs are required." : check_pattern(&filter);
    if (!failure) failure = normalize(out, 0, left, &filter);
    if (!failure) failure = normalize(out, 1, right, &filter);
    if (!failure) failure = map_alignment(out, alignment);
    if (!failure) {
        /* Unequal anchors can separate adjacent insertion and deletion blocks. */
        int a = out->lines[0] - out->ignored[0], b = out->lines[1] - out->ignored[1];
        int limit = out->viewer.count ? a + b : (a > b ? a : b);
        if (limit) out->hunks = malloc((size_t)limit * sizeof *out->hunks);
        if (limit && !out->hunks) failure = no_memory;
        else {
            unsigned flags = filter.rules->ignore_eol ? CUI_DIFF_IGNORE_EOL : 0;
            out->count = cui_diff_compute_anchored(out->text[0], strlen(out->text[0]), out->text[1], strlen(out->text[1]),
                                                   flags, out->viewer.pairs, out->viewer.count, out->hunks, limit, &out->stats);
            if (out->count < 0) failure = no_memory;
            else if (out->count > limit || a != out->stats.old_lines || b != out->stats.new_lines)
                failure = "Comparison does not match the viewer's line index.";
        }
    }
    if (!failure) return true;
    ec_diff_free(out);
    if (error && cap) snprintf(error, cap, "%s", failure);
    return false;
}
