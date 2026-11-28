/* ec_host for macOS, Linux and the BSDs. The system has no single code page
 * to fall back on: files that are not UTF-8 or UTF-16 are refused, as the
 * program has no converter for them here. The command line is UTF-8 already
 * wherever the locale says so. */
#include "app/host.h"
#include "core/ec_doc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void ec_host_init(void) {
    ec_io_set_system_codec(NULL, NULL);
}

char *ec_host_config_dir(const char *program) {
    const char *base = getenv("XDG_CONFIG_HOME");
    const char *home;
    char path[1024];
    if (program) {                           /* a `config` directory next to the program: the portable way */
        size_t n = strlen(program);
        struct stat st;
        while (n && program[n - 1] != '/') n--;
        if (n && n + 7 <= sizeof path) {
            memcpy(path, program, n);
            memcpy(path + n, "config", 7);
            if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) return strdup(path);
        }
    }
    if (base && *base) snprintf(path, sizeof path, "%s/editcraft", base);
    else {
        home = getenv("HOME");
        if (!home || !*home) return NULL;
        snprintf(path, sizeof path, "%s/.config/editcraft", home);
    }
    mkdir(path, 0700);                       /* it may be there already */
    return strdup(path);
}

char *ec_host_exe_dir(void) {
    char path[1024], *slash;
    ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    if (n <= 0) return strdup(".");
    path[n] = '\0';
    slash = strrchr(path, '/');
    if (slash) *slash = '\0';
    return strdup(path);
}

char **ec_host_args(int argc, char **argv) {
    (void)argc;
    return argv;
}

void ec_host_font(cui_ctx *ui) {
    static const char *const fonts[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
        "/usr/share/fonts/truetype/droid/DroidSansFallback.ttf",
    };
    for (size_t i = 0; i < sizeof fonts / sizeof fonts[0]; i++) {
        FILE *f = fopen(fonts[i], "rb");
        cui_font font;
        if (!f) continue;
        fclose(f);
        font = cui_font_load_file(ui, fonts[i]);
        if (font < 0) continue;
        cui_font_add_fallback(ui, CUI_FONT_MONO, font);
        cui_font_add_fallback(ui, CUI_FONT_BODY, font);
        cui_font_add_fallback(ui, CUI_FONT_MEDIUM, font);
        return;
    }
}
