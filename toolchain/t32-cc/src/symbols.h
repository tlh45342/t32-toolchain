#ifndef T32_CC_SYMBOLS_H
#define T32_CC_SYMBOLS_H

#include "types.h"
#include <stdint.h>

typedef struct symbol_table symbol_table;

/* C has separate ordinary-identifier and tag namespaces. */
typedef enum {
    SYMBOL_OBJECT, SYMBOL_FUNCTION, SYMBOL_TYPEDEF, SYMBOL_ENUM_CONSTANT
} symbol_kind;

typedef enum {
    SYMBOL_OK, SYMBOL_INVALID, SYMBOL_DUPLICATE, SYMBOL_NO_SCOPE,
    SYMBOL_MEMORY
} symbol_status;

typedef struct {
    const char *name;  /* owned by table, valid until its scope is popped */
    symbol_kind kind;
    type_id type;
    int64_t enum_value;
    unsigned depth;
} symbol_info;

typedef struct {
    const char *name;  /* owned by table */
    type_kind kind;
    type_id type;
    unsigned depth;
} tag_info;

symbol_table *symbols_create(void);
void symbols_destroy(symbol_table *table);
symbol_status symbols_enter(symbol_table *table);
symbol_status symbols_leave(symbol_table *table);
unsigned symbols_depth(const symbol_table *table);

/* Redeclaration in the current scope is rejected; outer shadowing is legal. */
symbol_status symbols_bind(symbol_table *table, const char *name,
                           symbol_kind kind, type_id type, int64_t enum_value);
symbol_status symbols_bind_tag(symbol_table *table, const char *name,
                               type_kind kind, type_id type);
const symbol_info *symbols_lookup(const symbol_table *table, const char *name);
const symbol_info *symbols_lookup_current(const symbol_table *table,
                                          const char *name);
const tag_info *symbols_lookup_tag(const symbol_table *table, const char *name);
const tag_info *symbols_lookup_tag_current(const symbol_table *table,
                                           const char *name);
#endif
