/* Logical change locations shared by split, inline and folded comparisons. */
#ifndef EC_COMPARE_MAP_H
#define EC_COMPARE_MAP_H

#include "diff.h"

/* Submit next to cui_diff_view, sharing its zero-based current change. */
void ec_compare_map(cui_ctx *ui, const ec_diff_data *data, int *current, float height);

/* Given the full "compare map" canvas rectangle, return the window coordinates
 * of the logical midpoint of change index. Keep subpixel precision for input. */
bool ec_compare_map_point(const ec_diff_data *data, int index, cui_rect map, cui_vec2 *point);

#endif
