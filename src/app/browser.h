/* ec_browser: View > View in Browser and the Browser toolbar. The document is
 * saved to its file, or a temporary copy of it is written, and the browser the
 * Tools page names for that command shows it: the system's own browser when
 * it names none. A document in the Web server root directory is shown at its
 * address on the server. The browser itself is the host's: the app only says
 * which program and which address (ec_app.open_in_browser). */
#ifndef EC_BROWSER_H
#define EC_BROWSER_H

#include "app/workspace.h"          /* EC_PATH_MAX */

#include <stdbool.h>

struct ec_app;
struct cui_ctx;

#define EC_BROWSER_COPIES 16  /* the temporary copies keep at most this many names: the older ones are written over */

typedef struct ec_browser {
    char *folder;             /* where the temporary copies are written; NULL until the first is asked for */
    unsigned copies;          /* how many were written */
    char *written[EC_BROWSER_COPIES];   /* their paths, to remove them when the program ends */
} ec_browser;

/* Browser 1..4 (`which` 0..3) shows the document shown. Without the option
 * Use temporary file in browser preview the document is saved first, as
 * EditPlus does; a document without a file is always shown from a copy. */
void ec_view_in_browser(struct ec_app *a, int which);
/* The strip with Browser 1..4 and Go to URL (View > Toolbars/Views > Browser Toolbar). */
void ec_browser_toolbar(struct cui_ctx *ui, struct ec_app *a);
void ec_browser_free(struct ec_app *a);
/* The address a document's file is shown at: on the web server when the file
 * is in its root directory, else as a file. malloc'd; NULL when out of memory. */
char *ec_browser_address(const struct ec_app *a, const char *path);
/* "D:\dir\page one.html" as a browser takes it: file:///D:/dir/page%20one.html.
 * Slashes for separators, and %XX for the characters an address gives a
 * meaning to; what is not ASCII stays, for browsers take UTF-8 paths. */
char *ec_browser_file_url(const char *path);

#endif
