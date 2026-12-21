#ifndef EC_SPELL_H
#define EC_SPELL_H

#include "app/spell_dict.h"
#include <cui/cui.h>
#include <stdbool.h>

struct ec_app;

typedef struct ec_spell {
    bool open;
    unsigned generation;
    struct ec_spell_session *session;
} ec_spell;

/* Tools > Spell Check. Apply dialog actions and advance the scan at frame
 * start, before laying out the editor. The dialog requests further frames. */
bool ec_spell_open(struct ec_app *a);
void ec_spell_pending(struct ec_app *a);
void ec_spell_dialog(cui_ctx *ui, struct ec_app *a);
void ec_spell_free(struct ec_app *a);

#endif
