/* Console companion. The GUI owns the snapshot and never accepts commands. */
#include "app/host.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    char **args = ec_host_args(argc, argv);
    char buf[32768];
    FILE *file;
    size_t n;
    if (args && args[1] && !args[2] && strcmp(args[1], "--version") == 0) {
        puts("EditCraft " EC_VERSION_STRING);
        return 0;
    }
    if (!args || !args[1] || strcmp(args[1], "inspect") != 0 || !args[2] || args[3]) {
        fputs("Usage: editcraft-cli inspect <snapshot.json>\n", stderr);
        return 2;
    }
    file = ec_host_open_read(args[2]);
    if (!file) { fputs("Cannot open the EditCraft inspection snapshot.\n", stderr); return 1; }
    n = fread(buf, 1, sizeof buf, file);
    if (ferror(file) || !n || n == sizeof buf) { fclose(file); fputs("Invalid snapshot size.\n", stderr); return 1; }
    fclose(file);
    if (fwrite(buf, 1, n, stdout) != n || fflush(stdout) == EOF) return 1;
    return 0;
}
