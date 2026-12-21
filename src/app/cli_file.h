#ifndef EC_CLI_FILE_H
#define EC_CLI_FILE_H

#include <stddef.h>

enum { EC_CLI_IO = 1, EC_CLI_CONFLICT = 3, EC_CLI_INVALID = 4 };

/* UTF-8 paths. Success is 0. The caller frees *data. Its trailing NUL is
 * outside *len. Both reads and writes are limited to 16 MiB. */
int ec_cli_read(const char *path, char **data, size_t *len);

/* NULL before means create only. For an existing empty file pass "", 0.
 * The exclusive sibling serializes CLI writers. An unrelated writer can
 * still race the final comparison and atomic replacement. */
int ec_cli_publish(const char *path, const char *before, size_t before_len,
                   const char *after, size_t after_len);

#endif
