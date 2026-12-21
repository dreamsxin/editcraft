/* The console companion edits disk files, not a running editor's buffers. */
#include "app/host.h"
#include "app/cli_file.h"
#include "core/ec_doc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define CLI_LIMIT ((size_t)16 << 20)
#define MATCH_LIMIT 1000

static const char usage[] =
    "Usage: editcraft-cli --version | --help\n"
    "       editcraft-cli inspect <snapshot.json>\n"
    "       editcraft-cli read FILE [--start N] [--end N]\n"
    "       editcraft-cli find FILE --text STRING\n"
    "       editcraft-cli create FILE (--text STRING | --stdin) [--dry-run]\n"
    "       editcraft-cli edit FILE --start N --end N (--text STRING | --stdin) [OPTIONS]\n"
    "       editcraft-cli replace FILE --old STRING (--new STRING | --stdin) [--all] [OPTIONS]\n"
    "OPTIONS: --if-revision TOKEN  --dry-run\n"
    "UTF-8 byte ranges [start,end), excluding the BOM. Equal offsets insert; empty text deletes.\n"
    "File commands return JSON. Exit: 0 success, 1 I/O, 2 usage, 3 conflict, 4 invalid data.\n";

static int inspect(const char *path) {
    char buf[32768];
    FILE *file = ec_host_open_read(path);
    if (!file) { fputs("Cannot open the EditCraft inspection snapshot.\n", stderr); return 1; }
    size_t n = fread(buf, 1, sizeof buf, file);
    if (ferror(file) || !n || n == sizeof buf) { fclose(file); fputs("Invalid snapshot size.\n", stderr); return 1; }
    fclose(file);
    return fwrite(buf, 1, n, stdout) == n && fflush(stdout) == 0 ? 0 : 1;
}

static void json_string(const char *s, size_t n) {
    size_t start = 0;
    putchar('"');
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 32 && c != '"' && c != '\\') continue;
        fwrite(s + start, 1, i - start, stdout);
        if (c < 32) printf("\\u%04x", (unsigned)c);
        else { putchar('\\'); putchar(c); }
        start = i + 1;
    }
    fwrite(s + start, 1, n - start, stdout);
    putchar('"');
}

static int fail(int code, const char *message) {
    printf("{\"version\":1,\"ok\":false,\"code\":%d,\"error\":", code);
    json_string(message, strlen(message));
    puts("}");
    return code;
}

/* An opaque change detector, not an authentication token. Publication also
 * compares the original bytes, including the BOM, after staging the edit. */
static void revision(const char *s, size_t n, char token[32]) {
    uint64_t value = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < n; i++) value = (value ^ (unsigned char)s[i]) * UINT64_C(1099511628211);
    snprintf(token, 32, "%zu-%016llx", n, (unsigned long long)value);
}

typedef enum { READ_FILE, FIND_TEXT, CREATE_FILE, EDIT_RANGE, REPLACE_TEXT } operation;
typedef struct {
    operation op;
    const char *path, *text, *old, *expected;
    bool from_stdin, all, preview;
    size_t start, end;
} request;

static bool offset(const char *s, size_t *out) {
    size_t n = 0;
    if (!*s || *out != SIZE_MAX) return false;
    while (*s) {
        if (*s < '0' || *s > '9' || n > CLI_LIMIT) return false;
        n = n * 10 + (size_t)(*s++ - '0');
    }
    *out = n;
    return true;
}

static bool parse(char **args, request *r) {
    if (!args[1] || !args[2] || !*args[2]) return false;
    if (!strcmp(args[1], "read")) r->op = READ_FILE;
    else if (!strcmp(args[1], "find")) r->op = FIND_TEXT;
    else if (!strcmp(args[1], "create")) r->op = CREATE_FILE;
    else if (!strcmp(args[1], "edit")) r->op = EDIT_RANGE;
    else if (!strcmp(args[1], "replace")) r->op = REPLACE_TEXT;
    else return false;
    r->path = args[2];
    r->start = r->end = SIZE_MAX;
    bool range = r->op == EDIT_RANGE || r->op == READ_FILE;
    bool write = r->op == CREATE_FILE || r->op == EDIT_RANGE || r->op == REPLACE_TEXT;
    for (int i = 3; args[i]; i++) {
        const char *key = args[i];
        if (write && !strcmp(key, "--dry-run") && !r->preview) r->preview = true;
        else if (write && !strcmp(key, "--stdin") && !r->from_stdin) r->from_stdin = true;
        else if (r->op == REPLACE_TEXT && !strcmp(key, "--all") && !r->all) r->all = true;
        else {
            const char *val = args[++i];
            if (!val) return false;
            if (range && !strcmp(key, "--start")) { if (!offset(val, &r->start)) return false; }
            else if (range && !strcmp(key, "--end")) { if (!offset(val, &r->end)) return false; }
            else if (r->op == REPLACE_TEXT && !strcmp(key, "--old") && !r->old && *val) r->old = val;
            else if (write && r->op != CREATE_FILE && !strcmp(key, "--if-revision") && !r->expected && *val) r->expected = val;
            else if (r->op != READ_FILE && !strcmp(key, r->op == REPLACE_TEXT ? "--new" : "--text") && !r->text) r->text = val;
            else return false;
        }
    }
    if (r->op == READ_FILE) return true;
    if (r->op == FIND_TEXT) return r->text && *r->text;
    if (r->op == EDIT_RANGE && (r->start == SIZE_MAX || r->end == SIZE_MAX)) return false;
    if (r->op == REPLACE_TEXT && !r->old) return false;
    return (r->text != NULL) != r->from_stdin;
}

static bool valid(const char *s, size_t len) {
    return len <= CLI_LIMIT && !memchr(s, 0, len) && ec_utf8_valid(s, len);
}

static bool boundary(const char *s, size_t pos) {
    return !pos || (((unsigned char)s[pos] & 0xc0) != 0x80 && !(s[pos] == '\n' && s[pos - 1] == '\r'));
}

static void find_text(const char *text, const char *needle) {
    const char *at = text, *from = text, *hit;
    size_t count = 0, len = strlen(needle), line = 1, col = 1;
    fputs(",\"matches\":[", stdout);
    while ((hit = strstr(from, needle)) != NULL) {
        for (; at < hit; at++) {
            if (*at == '\r' || (*at == '\n' && (at == text || at[-1] != '\r'))) { line++; col = 1; }
            else if (*at != '\n' && ((unsigned char)*at & 0xc0) != 0x80) col++;
        }
        size_t start = (size_t)(hit - text);
        if (count < MATCH_LIMIT)
            printf("%s{\"start\":%zu,\"end\":%zu,\"line\":%zu,\"column\":%zu}", count ? "," : "", start, start + len, line, col);
        count++;
        from = hit + len;
    }
    printf("],\"count\":%zu,\"truncated\":%s", count, count > MATCH_LIMIT ? "true" : "false");
}

static int execute(request *r, const char *raw, size_t size) {
    size_t bom = size >= 3 && !memcmp(raw, "\xef\xbb\xbf", 3) ? 3 : 0;
    const char *text = raw + bom;
    size_t len = size - bom, n = r->text ? strlen(r->text) : 0;
    char token[32];
    if (!valid(text, len) || (r->text && !valid(r->text, n)) || (r->old && !valid(r->old, strlen(r->old))))
        return fail(EC_CLI_INVALID, "Expected UTF-8 without NUL bytes, at most 16 MiB.");
    revision(raw, size, token);
    if (r->expected && strcmp(token, r->expected)) return fail(EC_CLI_CONFLICT, "Revision changed. Read the file again.");
    size_t start = r->start == SIZE_MAX ? 0 : r->start, end = r->end == SIZE_MAX ? len : r->end;
    if (start > end || end > len || !boundary(text, start) || !boundary(text, end))
        return fail(EC_CLI_INVALID, "Invalid range or split UTF-8 character or CRLF.");
    if (r->op == READ_FILE || r->op == FIND_TEXT) {
        printf("{\"version\":1,\"ok\":true,\"revision\":\"%s\",\"bytes\":%zu,\"bom\":%s", token, len, bom ? "true" : "false");
        if (r->op == FIND_TEXT) find_text(text, r->text);
        else {
            printf(",\"start\":%zu,\"end\":%zu,\"text\":", start, end);
            json_string(text + start, end - start);
        }
        puts("}");
        return 0;
    }
    size_t count = 1, removed = end - start;
    if (r->op == REPLACE_TEXT) {
        removed = strlen(r->old);
        count = 0;
        for (const char *p = text; (p = strstr(p, r->old)) != NULL; p += removed) {
            start = (size_t)(p - text);
            if (!boundary(text, start) || !boundary(text, start + removed)) return fail(EC_CLI_INVALID, "Match splits CRLF.");
            if (++count > 1 && !r->all) return fail(EC_CLI_CONFLICT, "More than one match. Use --all or a specific range.");
        }
        if (!count) return fail(EC_CLI_CONFLICT, "No matching text.");
    }
    size_t keep = size - count * removed;
    if (n > (CLI_LIMIT - keep) / count) return fail(EC_CLI_INVALID, "Result exceeds 16 MiB.");
    size_t total = keep + count * n;
    char *result = malloc(total + 1);
    if (!result) return fail(EC_CLI_IO, "Out of memory.");
    memcpy(result, raw, bom);
    char *out = result + bom;
    const char *p = text;
    for (size_t i = 0; i < count; i++) {
        const char *hit = r->old ? strstr(p, r->old) : text + start;
        size_t prefix = (size_t)(hit - p);
        memcpy(out, p, prefix);
        memcpy(out + prefix, r->text, n);
        out += prefix + n;
        p = hit + removed;
    }
    memcpy(out, p, (size_t)(text + len - p) + 1);
    bool create = r->op == CREATE_FILE;
    bool changed = create || total != size || memcmp(result, raw, size) != 0;
    bool write = !r->preview && changed;
    int code = write ? ec_cli_publish(r->path, create ? NULL : raw, size, result, total) : 0;
    if (!code) {
        char next[32];
        revision(result, total, next);
        size_t result_bom = total >= 3 && !memcmp(result, "\xef\xbb\xbf", 3) ? 3 : 0;
        printf("{\"version\":1,\"ok\":true,\"revision\":\"%s\",\"bytes\":%zu,\"count\":%zu,\"written\":%s,\"changed\":%s",
               r->preview ? token : next, total - result_bom, count, write ? "true" : "false", changed ? "true" : "false");
        if (r->preview) {
            printf(",\"result_revision\":\"%s\",\"text\":", next);
            json_string(result + result_bom, total - result_bom);
        }
        puts("}");
    }
    free(result);
    if (code == EC_CLI_CONFLICT) return fail(code, "File changed or destination exists.");
    return code ? fail(code, "Cannot publish file. Check permissions, links and locks.") : 0;
}

static int file_command(char **args) {
    request r = {0};
    char *data = NULL, *input = NULL;
    size_t size = 0;
    if (!parse(args, &r)) return fail(2, "Invalid arguments. See editcraft-cli --help.");
    if (r.op == CREATE_FILE) {
        if (ec_host_exists(r.path)) return fail(EC_CLI_CONFLICT, "Destination already exists.");
    } else {
        int code = ec_cli_read(r.path, &data, &size);
        if (code) return fail(code, "Cannot read a regular file of at most 16 MiB.");
    }
    if (r.from_stdin) {
        input = malloc(CLI_LIMIT + 1);
        if (!input) { free(data); return fail(EC_CLI_IO, "Out of memory."); }
        size_t n = fread(input, 1, CLI_LIMIT + 1, stdin);
        if (ferror(stdin) || !valid(input, n)) {
            free(data); free(input);
            return fail(EC_CLI_INVALID, "Cannot read UTF-8 text from stdin.");
        }
        input[n] = 0;
        r.text = input;
    }
    int result = execute(&r, data ? data : "", size);
    free(input);
    free(data);
    return result;
}

int main(int argc, char **argv) {
    char **args = ec_host_args(argc, argv);
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    if (!args) return fail(EC_CLI_IO, "Cannot read arguments.");
    if (args[1]) {
        if (!args[2] && !strcmp(args[1], "--version")) { puts("EditCraft " EC_VERSION_STRING); return 0; }
        if (!args[2] && !strcmp(args[1], "--help")) { fputs(usage, stdout); return 0; }
        if (!strcmp(args[1], "inspect") && args[2] && !args[3]) return inspect(args[2]);
    }
    int code = file_command(args);
    return fflush(stdout) || ferror(stdout) ? EC_CLI_IO : code;
}
