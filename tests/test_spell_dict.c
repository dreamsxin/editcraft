#include "test_util.h"
#include "app/spell_dict.h"
#include "app/host.h"

#include <stdlib.h>

static bool write_list(const char *path, const char *text, size_t len) {
    FILE *file = ec_host_open_write(path);
    if (!file) return false;
    bool ok = fwrite(text, 1, len, file) == len;
    return fclose(file) == 0 && ok;
}

static void expect_failure(const ec_spell_options *options) {
    char error[128] = {0};
    ec_spell_dict *dict = ec_spell_dict_open(options, error, sizeof error);
    CHECK(!dict);
    CHECK(error[0] != 0);
    ec_spell_dict_free(dict);
}

static void check_lists(const ec_spell_options *options) {
    char error[128] = "stale";
    ec_spell_dict *dict = ec_spell_dict_open(options, error, sizeof error);
    CHECK(dict != NULL);
    CHECK_STR(error, "");
    if (!dict) return;
    CHECK(ec_spell_dict_has(dict, "HELLO"));
    CHECK(ec_spell_dict_has(dict, "Color"));
    CHECK(ec_spell_dict_has(dict, "colour"));
    CHECK(ec_spell_dict_has(dict, "can't"));
    CHECK(ec_spell_dict_has(dict, "world"));
    CHECK(!ec_spell_dict_has(dict, "helo"));
    CHECK(!ec_spell_dict_has(dict, ""));
    CHECK(!ec_spell_dict_has(dict, NULL));
    CHECK(!ec_spell_dict_has(dict, "\xff"));

    char out[8][128] = {{0}};
    CHECK(ec_spell_dict_suggest(dict, "HELO", out) == 3);
    CHECK_STR(out[0], "hello");
    CHECK_STR(out[1], "help");
    CHECK_STR(out[2], "shell");
    CHECK(ec_spell_dict_suggest(dict, "cafe", out) == 2);
    CHECK_STR(out[0], "caf\xc3\xa9");
    CHECK_STR(out[1], "cat");
    CHECK(ec_spell_dict_suggest(dict, "hello", out) == 3);
    CHECK_STR(out[0], "help");
    CHECK_STR(out[1], "shell");
    CHECK_STR(out[2], "yellow");
    CHECK(ec_spell_dict_suggest(dict, "zzzzzzzz", out) == 0);
    CHECK(ec_spell_dict_suggest(dict, "", out) == 0);
    static const char *const best[] = {"cat", "coat", "cut", "dot", "hot", "lot", "not", "pot"};
    CHECK(ec_spell_dict_suggest(dict, "cot", out) == 8);
    for (int i = 0; i < 8; i++) CHECK_STR(out[i], best[i]);
    ec_spell_dict_free(dict);
}

static void check_limits(ec_spell_options *options) {
    const char *path = options->language[0];
    options->language[1][0] = 0;
    static const char *const invalid[] = {"", " \r\n\t", "good\nbad\xff", "two words"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; i++) {
        CHECK(write_list(path, invalid[i], strlen(invalid[i])));
        expect_failure(options);
    }
    static const char binary[] = "good\0bad";
    CHECK(write_list(path, binary, sizeof binary - 1));
    expect_failure(options);

    char long_word[129];
    for (size_t i = 0; i < sizeof long_word - 1; i++) long_word[i] = (char)('a' + ec_test_range(26));
    long_word[sizeof long_word - 1] = 0;
    CHECK(write_list(path, long_word, strlen(long_word)));
    expect_failure(options);
    CHECK(write_list(path, long_word, strlen(long_word) - 1));
    ec_spell_dict *dict = ec_spell_dict_open(options, NULL, 0);
    CHECK(dict != NULL);
    if (!dict) return;
    char out[8][128] = {{0}};
    CHECK(!ec_spell_dict_has(dict, long_word));
    CHECK(ec_spell_dict_suggest(dict, long_word, out) == 0);
    long_word[sizeof long_word - 2] = 0;
    CHECK(ec_spell_dict_has(dict, long_word));
    CHECK(ec_spell_dict_suggest(dict, long_word + 1, out) == 1);
    CHECK_STR(out[0], long_word);
    CHECK(ec_spell_dict_suggest(dict, long_word + 2, out) == 1);
    CHECK(ec_spell_dict_suggest(dict, long_word + 3, out) == 0);
    ec_spell_dict_free(dict);
}

static void test_custom(void) {
    ec_spell_options options = {0};
    expect_failure(&options);
    strcpy(options.language[0], "relative.txt");
    expect_failure(&options);
    memset(options.language[0], 'x', sizeof options.language[0]);
    expect_failure(&options);

    char *dir = ec_host_private_temp_dir();
    CHECK(dir != NULL);
    if (!dir) return;
    char path[2][512];
    int a = snprintf(path[0], sizeof path[0], "%s/first.txt", dir);
    int b = snprintf(path[1], sizeof path[1], "%s/\xe8\xaf\x8d\xe8\xa1\xa8.txt", dir);
    bool fits = a > 0 && (size_t)a < sizeof path[0] && b > 0 && (size_t)b < sizeof path[1];
    CHECK(fits);
    if (fits) {
        static const char first[] = "\xef\xbb\xbf  Hello \t\r\n\r\ncolor\r\ncan't\ncat\ncut\nhot\nnot\nrot\ntot\nzoo\nyellow";
        static const char second[] = "# second list\nHELLO\nhelp\rshell\ncolour\ncoat\ndot\nlot\npot\nsot\ncaf\xc3\xa9\nworld";
        strcpy(options.language[0], path[0]);
        strcpy(options.language[1], path[1]);
        CHECK(write_list(path[0], first, sizeof first - 1));
        expect_failure(&options);  /* missing second file must not silently drop a language */
        CHECK(write_list(path[1], second, sizeof second - 1));
        check_lists(&options);
        strcpy(options.language[0], path[1]);
        strcpy(options.language[1], path[0]);
        check_lists(&options);  /* independent of input order */
        check_limits(&options);
        CHECK(ec_host_remove(path[0]));
        CHECK(ec_host_remove(path[1]));
    }
    CHECK(ec_host_remove_dir(dir));
    free(dir);
}

static void test_system(void) {
    ec_spell_options options = {0};
    options.system = true;  /* default en-US */
    char error[256] = {0};
    ec_spell_dict *dict = ec_spell_dict_open(&options, error, sizeof error);
    if (!dict) {
        CHECK(error[0] != 0);
        fprintf(stderr, "SKIP system spell checker: %s\n", error);
        return;
    }
    CHECK(ec_spell_dict_has(dict, "hello"));
    CHECK(ec_spell_dict_has(dict, "world"));
    CHECK(!ec_spell_dict_has(dict, "speling"));
    char out[8][128] = {{0}};
    int count = ec_spell_dict_suggest(dict, "speling", out);
    CHECK(count >= 0 && count <= 8);
    for (int i = 0; i < count && i < 8; i++) {
        CHECK(out[i][0] && memchr(out[i], 0, sizeof out[i]));
        for (int j = 0; j < i; j++) CHECK(strncmp(out[i], out[j], sizeof out[i]) != 0);
    }
    ec_spell_dict_free(dict);
}

int main(void) {
    ec_test_start();
    test_custom();
    test_system();
    return TEST_RESULT("spell_dict");
}
