#include "../src/symbols.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    type_table *types = type_table_create();
    symbol_table *s = symbols_create();
    assert(types && s);
    type_id i = type_builtin(types, TYPE_INT);
    type_id c = type_builtin(types, TYPE_CHAR);
    type_id tag = type_tag(types, TYPE_STRUCT, "S");
    assert(symbols_depth(s) == 0);
    assert(symbols_bind(s, "T", SYMBOL_TYPEDEF, i, 0) == SYMBOL_OK);
    assert(symbols_bind(s, "T", SYMBOL_OBJECT, i, 0) == SYMBOL_DUPLICATE);
    assert(symbols_bind_tag(s, "T", TYPE_STRUCT, tag) == SYMBOL_OK);
    assert(symbols_lookup(s, "T")->kind == SYMBOL_TYPEDEF);
    assert(symbols_lookup_tag(s, "T")->type == tag);
    assert(symbols_bind(s, "A", SYMBOL_ENUM_CONSTANT, i, 42) == SYMBOL_OK);
    assert(symbols_lookup(s, "A")->enum_value == 42);
    assert(symbols_bind(s, "f", SYMBOL_FUNCTION, i, 0) == SYMBOL_OK);
    assert(symbols_bind(s, "", SYMBOL_OBJECT, i, 0) == SYMBOL_INVALID);
    assert(symbols_bind_tag(s, "bad", TYPE_POINTER, tag) == SYMBOL_INVALID);
    assert(symbols_leave(s) == SYMBOL_NO_SCOPE);
    assert(symbols_enter(s) == SYMBOL_OK);
    assert(symbols_depth(s) == 1);
    assert(!symbols_lookup_current(s, "T"));
    assert(symbols_lookup(s, "T")->type == i);
    assert(symbols_bind(s, "T", SYMBOL_OBJECT, c, 0) == SYMBOL_OK);
    assert(symbols_lookup(s, "T")->kind == SYMBOL_OBJECT);
    assert(symbols_lookup(s, "T")->type == c);
    assert(symbols_lookup_tag(s, "T")->type == tag);
    assert(symbols_bind_tag(s, "T", TYPE_UNION, tag) == SYMBOL_OK);
    assert(symbols_lookup_tag(s, "T")->kind == TYPE_UNION);
    assert(symbols_bind_tag(s, "T", TYPE_STRUCT, tag) == SYMBOL_DUPLICATE);
    assert(symbols_enter(s) == SYMBOL_OK);
    assert(symbols_bind(s, "A", SYMBOL_OBJECT, c, 0) == SYMBOL_OK);
    assert(symbols_lookup(s, "A")->kind == SYMBOL_OBJECT);
    assert(symbols_leave(s) == SYMBOL_OK);
    assert(symbols_lookup(s, "A")->kind == SYMBOL_ENUM_CONSTANT);
    assert(symbols_leave(s) == SYMBOL_OK);
    assert(symbols_lookup(s, "T")->kind == SYMBOL_TYPEDEF);
    assert(symbols_lookup_tag(s, "T")->kind == TYPE_STRUCT);
    assert(!symbols_lookup_current(s, "missing"));
    assert(!symbols_lookup_tag(s, "missing"));
    /* Exercise repeated scope growth and unwind. */
    for (int n = 0; n < 100; ++n) {
        assert(symbols_enter(s) == SYMBOL_OK);
        assert(symbols_bind(s, "x", SYMBOL_OBJECT, i, 0) == SYMBOL_OK);
    }
    for (int n = 0; n < 100; ++n) {
        assert(symbols_lookup(s, "x")->depth == (unsigned)(100 - n));
        assert(symbols_leave(s) == SYMBOL_OK);
    }
    assert(!symbols_lookup(s, "x"));
    symbols_destroy(s);
    type_table_destroy(types);
    puts("PASS C-01C namespaces, typedef shadowing, tags, lexical scope");
    return 0;
}
