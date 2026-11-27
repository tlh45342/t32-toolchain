#include "../src/types.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void layout(type_table *t, type_id id, size_t size, size_t align)
{
    size_t s = 999, a = 999;
    assert(type_layout(t, id, &s, &a) == TYPE_OK);
    assert(s == size && a == align);
}

int main(void)
{
    type_table *t = type_table_create();
    assert(t);
    type_id v = type_builtin(t, TYPE_VOID);
    type_id c = type_builtin(t, TYPE_CHAR);
    type_id i = type_builtin(t, TYPE_INT);
    assert(v && c && i && v != c && c != i);
    assert(type_layout(t, v, NULL, NULL) == TYPE_ERR_INCOMPLETE);
    layout(t, c, 1, 1);
    layout(t, i, 4, 4);

    type_id pi = type_pointer(t, i);
    assert(pi == type_pointer(t, i));
    layout(t, pi, 4, 4);
    type_id a3 = type_array(t, i, 3);
    assert(a3 == type_array(t, i, 3));
    layout(t, a3, 12, 4);
    assert(type_array(t, i, SIZE_MAX) == TYPE_INVALID);
    assert(type_last_error(t) == TYPE_ERR_OVERFLOW);
    type_id pa = type_pointer(t, a3);
    type_id ap = type_array(t, pi, 3);
    assert(pa != ap);
    assert(type_referent(t, pa) == a3);
    assert(type_element(t, ap) == pi);
    assert(type_array_length(t, ap) == 3);
    layout(t, ap, 12, 4);
    type_id open_array = type_array_incomplete(t, c);
    assert(!type_is_complete(t, open_array));
    assert(type_layout(t, open_array, NULL, NULL) == TYPE_ERR_INCOMPLETE);
    assert(type_pointer(t, open_array));
    assert(type_array(t, open_array, 2) == TYPE_INVALID);

    type_id params[] = {i, pi};
    type_id fn = type_function(t, i, params, 2, 0);
    assert(fn == type_function(t, i, params, 2, 0));
    assert(fn != type_function(t, i, params, 2, 1));
    assert(type_layout(t, fn, NULL, NULL) == TYPE_ERR_INCOMPLETE);
    layout(t, type_pointer(t, fn), 4, 4);

    type_id node = type_tag(t, TYPE_STRUCT, "Node");
    assert(node == type_tag(t, TYPE_STRUCT, "Node"));
    assert(!type_is_complete(t, node));
    assert(type_array(t, node, 2) == TYPE_INVALID);
    type_id pnode = type_pointer(t, node);
    const char *fields[] = {"value", "next"};
    type_id field_types[] = {i, pnode};
    assert(type_define_tag(t, node, fields, field_types, 2) == TYPE_OK);
    layout(t, node, 8, 4);
    assert(type_member_count(t, node) == 2);
    const char *name = NULL;
    type_id member = 0;
    size_t offset = 99;
    assert(type_member(t, node, 1, &name, &member, &offset) == TYPE_OK);
    assert(!strcmp(name, "next") && member == pnode && offset == 4);
    assert(type_define_tag(t, node, fields, field_types, 2) ==
           TYPE_ERR_REDEFINITION);

    type_id pair = type_tag(t, TYPE_STRUCT, "Pair");
    const char *pair_names[] = {"a", "b", "c"};
    type_id pair_types[] = {c, i, c};
    assert(type_define_tag(t, pair, pair_names, pair_types, 3) == TYPE_OK);
    layout(t, pair, 12, 4);
    assert(type_member(t, pair, 1, NULL, NULL, &offset) == TYPE_OK);
    assert(offset == 4);

    type_id u = type_tag(t, TYPE_UNION, "Mixed");
    assert(type_define_tag(t, u, pair_names, pair_types, 3) == TYPE_OK);
    layout(t, u, 4, 4);
    assert(type_member(t, u, 2, NULL, NULL, &offset) == TYPE_OK);
    assert(offset == 0);

    type_id bad = type_tag(t, TYPE_STRUCT, "Bad");
    const char *self_names[] = {"self"};
    type_id self_types[] = {bad};
    assert(type_define_tag(t, bad, self_names, self_types, 1) ==
           TYPE_ERR_RECURSIVE);
    assert(!type_is_complete(t, bad));
    const char *dup_names[] = {"x", "x"};
    type_id dup_types[] = {i, i};
    assert(type_define_tag(t, bad, dup_names, dup_types, 2) ==
           TYPE_ERR_REDEFINITION);
    assert(!type_is_complete(t, bad));
    assert(type_tag(t, TYPE_UNION, "Node") == TYPE_INVALID);
    assert(type_last_error(t) == TYPE_ERR_REDEFINITION);

    type_table_destroy(t);
    puts("PASS C-01B canonical type table (layout, identity, incomplete, tags)");
    return 0;
}
