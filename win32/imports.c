#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "imports.h"

static const ImportDef *table[2048];
static unsigned table_n;

void imports_register(const ImportDef *defs, unsigned count) {
    for (unsigned i = 0; i < count; i++) {
        if (table_n >= sizeof table / sizeof table[0]) abort();
        table[table_n++] = &defs[i];
    }
}

const ImportDef *import_find(const char *dll, const char *name) {
    for (unsigned i = 0; i < table_n; i++)
        if (!strcasecmp(table[i]->dll, dll) && !strcmp(table[i]->name, name)) return table[i];
    return NULL;
}