/* Standalone document tests with EC_UNDO_MAX_BYTES=262144. */
#include "test_util.h"
#include "core/ec_doc.h"

#include <stdlib.h>
#include <string.h>

enum { CHUNK = 128 * 1024 };
static char blocks[4 * CHUNK];

static void check_prefix(const ec_doc *d, size_t bytes) {
    char *text = ec_doc_slice(d, 0, d->len);
    CHECK(text && d->len == bytes && !memcmp(text, blocks, bytes));
    free(text);
}

int main(void) {
    ec_doc d;
    char path[1024];
    const char *dir = getenv("TEMP");
    ec_test_start();
    snprintf(path, sizeof path, "%s/ec_test_history_limit.tmp", dir ? dir : ".");
    for (size_t i = 0; i < sizeof blocks; i++) blocks[i] = (char)('a' + ec_test_range(26));
    ec_doc_init(&d);
    CHECK(ec_doc_insert(&d, 0, blocks, CHUNK));
    CHECK(ec_doc_save(&d, path, NULL, 0));
    CHECK(ec_doc_insert(&d, d.len, blocks + CHUNK, CHUNK));
    ec_doc_break_undo(&d);
    CHECK(ec_doc_insert(&d, d.len, blocks + 2 * CHUNK, CHUNK));
    /* Only the record before the save was evicted. The point is now zero. */
    CHECK(ec_doc_can_to_saved(&d) && ec_doc_to_saved(&d, NULL) == EC_SAVED_UNDONE);
    CHECK(!d.modified && !ec_doc_can_undo(&d) && ec_doc_can_redo(&d));
    check_prefix(&d, CHUNK);
    CHECK(ec_doc_redo(&d, NULL) && ec_doc_redo(&d, NULL));
    CHECK(ec_doc_insert(&d, d.len, blocks + 3 * CHUNK, CHUNK));
    /* The first record after the save was evicted too. No partial undo. */
    uint64_t seq = d.edit_seq;
    CHECK(!ec_doc_can_to_saved(&d) && ec_doc_to_saved(&d, NULL) == EC_SAVED_GONE);
    CHECK(d.modified && d.edit_seq == seq && ec_doc_can_undo(&d) && !ec_doc_can_redo(&d));
    check_prefix(&d, sizeof blocks);
    CHECK(ec_doc_undo(&d, NULL) && ec_doc_undo(&d, NULL) && !ec_doc_can_undo(&d));
    CHECK(ec_doc_to_saved(&d, NULL) == EC_SAVED_GONE && d.modified && ec_doc_can_redo(&d));
    check_prefix(&d, 2 * CHUNK);

    /* A load starts at zero. Growing the most recent merged edit can also
     * evict the only record that leads back to the file. */
    CHECK(ec_doc_load(&d, path, NULL, 0));
    CHECK(ec_doc_insert(&d, d.len, blocks + CHUNK, CHUNK));
    ec_doc_break_undo(&d);
    CHECK(ec_doc_insert(&d, d.len, blocks + 2 * CHUNK, CHUNK));
    CHECK(ec_doc_can_to_saved(&d));
    CHECK(ec_doc_insert(&d, d.len, blocks + 3 * CHUNK, CHUNK));
    CHECK(!ec_doc_can_to_saved(&d) && ec_doc_to_saved(&d, NULL) == EC_SAVED_GONE && d.modified);
    check_prefix(&d, sizeof blocks);
    CHECK(ec_doc_undo(&d, NULL) && !ec_doc_can_undo(&d));
    check_prefix(&d, 2 * CHUNK);
    ec_doc_free(&d);
    remove(path);
    return TEST_RESULT("ec_history_limit");
}
