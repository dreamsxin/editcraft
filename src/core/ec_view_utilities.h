#ifndef EC_VIEW_UTILITIES_H
#define EC_VIEW_UTILITIES_H

#include "core/ec_view.h"

/* Internal to ec_view_transform. NULL on malformed input or allocation failure. */
char *ec_text_utility(const ec_view *v, ec_view_text_op op, const char *in, size_t len, size_t *out_len);

#endif
