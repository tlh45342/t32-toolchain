#include "types.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *name;
    type_id type;
    size_t offset;
} member_def;

typedef struct {
    type_kind kind;
    type_id child;
    type_id *params;
    size_t param_count;
    size_t bound;
    int variadic;
    int complete;
    size_t size, align;
    char *tag;
    member_def *members;
    size_t member_count;
} type_def;

struct type_table {
    type_def *items;
    size_t count, capacity;
    type_status error;
};

static char *duplicate(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static int valid(const type_table *t, type_id id)
{
    return t && id && id <= t->count;
}

static type_id append(type_table *t, type_def d)
{
    if (!t) return TYPE_INVALID;
    if (t->count >= UINT32_MAX) {
        t->error = TYPE_ERR_OVERFLOW;
        return TYPE_INVALID;
    }
    if (t->count == t->capacity) {
        size_t next = t->capacity ? t->capacity * 2 : 16;
        if (next <= t->capacity || next > SIZE_MAX / sizeof(*t->items)) {
            t->error = TYPE_ERR_OVERFLOW;
            return TYPE_INVALID;
        }
        type_def *p = realloc(t->items, next * sizeof(*p));
        if (!p) {
            t->error = TYPE_ERR_MEMORY;
            return TYPE_INVALID;
        }
        t->items = p;
        t->capacity = next;
    }
    t->items[t->count++] = d;
    t->error = TYPE_OK;
    return (type_id)t->count;
}

static type_def *get(type_table *t, type_id id)
{
    return valid(t, id) ? &t->items[id - 1] : NULL;
}

static const type_def *cget(const type_table *t, type_id id)
{
    return valid(t, id) ? &t->items[id - 1] : NULL;
}

static int align_up(size_t value, size_t alignment, size_t *out)
{
    if (!alignment || value > SIZE_MAX - (alignment - 1)) return 0;
    *out = (value + alignment - 1) / alignment * alignment;
    return 1;
}

type_table *type_table_create(void)
{
    type_table *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    for (int i = TYPE_VOID; i <= TYPE_INT; ++i) {
        type_def d = {0};
        d.kind = (type_kind)i;
        d.complete = i != TYPE_VOID;
        d.size = i == TYPE_CHAR ? 1 : i == TYPE_INT ? 4 : 0;
        d.align = i == TYPE_CHAR ? 1 : i == TYPE_INT ? 4 : 0;
        if (!append(t, d)) {
            type_table_destroy(t);
            return NULL;
        }
    }
    return t;
}

void type_table_destroy(type_table *t)
{
    if (!t) return;
    for (size_t i = 0; i < t->count; ++i) {
        type_def *d = &t->items[i];
        free(d->tag);
        free(d->params);
        for (size_t j = 0; j < d->member_count; ++j)
            free(d->members[j].name);
        free(d->members);
    }
    free(t->items);
    free(t);
}

type_id type_builtin(const type_table *t, type_kind kind)
{
    return t && kind >= TYPE_VOID && kind <= TYPE_INT
           ? (type_id)kind + 1 : TYPE_INVALID;
}

type_kind type_kind_of(const type_table *t, type_id id)
{
    const type_def *d = cget(t, id);
    return d ? d->kind : TYPE_VOID;
}

int type_is_complete(const type_table *t, type_id id)
{
    const type_def *d = cget(t, id);
    return d && d->complete;
}

type_status type_layout(const type_table *t, type_id id,
                        size_t *size, size_t *alignment)
{
    const type_def *d = cget(t, id);
    if (!d) return TYPE_ERR_INVALID;
    if (!d->complete) return TYPE_ERR_INCOMPLETE;
    if (size) *size = d->size;
    if (alignment) *alignment = d->align;
    return TYPE_OK;
}

type_id type_pointer(type_table *t, type_id referent)
{
    if (!t) return TYPE_INVALID;
    if (!valid(t, referent)) {
        t->error = TYPE_ERR_INVALID;
        return TYPE_INVALID;
    }
    for (size_t i = 0; i < t->count; ++i)
        if (t->items[i].kind == TYPE_POINTER && t->items[i].child == referent)
            return (type_id)i + 1;
    type_def d = {0};
    d.kind = TYPE_POINTER;
    d.child = referent;
    d.complete = 1;
    d.size = d.align = 4;
    return append(t, d);
}

type_id type_array(type_table *t, type_id element, size_t length)
{
    if (!t) return TYPE_INVALID;
    const type_def *e = cget(t, element);
    if (!e || !e->complete || e->kind == TYPE_FUNCTION ||
        e->kind == TYPE_VOID || !length) {
        t->error = e && !e->complete ? TYPE_ERR_INCOMPLETE : TYPE_ERR_INVALID;
        return TYPE_INVALID;
    }
    if (length > SIZE_MAX / e->size) {
        t->error = TYPE_ERR_OVERFLOW;
        return TYPE_INVALID;
    }
    for (size_t i = 0; i < t->count; ++i) {
        type_def *d = &t->items[i];
        if (d->kind == TYPE_ARRAY && d->complete &&
            d->child == element && d->bound == length)
            return (type_id)i + 1;
    }
    type_def d = {0};
    d.kind = TYPE_ARRAY;
    d.child = element;
    d.bound = length;
    d.complete = 1;
    d.size = e->size * length;
    d.align = e->align;
    return append(t, d);
}

type_id type_array_incomplete(type_table *t, type_id element)
{
    if (!t) return TYPE_INVALID;
    const type_def *e = cget(t, element);
    if (!e || e->kind == TYPE_VOID || e->kind == TYPE_FUNCTION) {
        t->error = TYPE_ERR_INVALID;
        return TYPE_INVALID;
    }
    for (size_t i = 0; i < t->count; ++i) {
        type_def *d = &t->items[i];
        if (d->kind == TYPE_ARRAY && !d->complete && d->child == element)
            return (type_id)i + 1;
    }
    type_def d = {0};
    d.kind = TYPE_ARRAY;
    d.child = element;
    return append(t, d);
}

type_id type_function(type_table *t, type_id result,
                      const type_id *params, size_t count, int variadic)
{
    if (!t) return TYPE_INVALID;
    const type_def *r = cget(t, result);
    if (!r || r->kind == TYPE_ARRAY || r->kind == TYPE_FUNCTION ||
        (count && !params)) {
        t->error = TYPE_ERR_INVALID;
        return TYPE_INVALID;
    }
    for (size_t j = 0; j < count; ++j) {
        const type_def *p = cget(t, params[j]);
        if (!p || p->kind == TYPE_VOID || p->kind == TYPE_FUNCTION ||
            !p->complete) {
            t->error = TYPE_ERR_INVALID;
            return TYPE_INVALID;
        }
    }
    for (size_t i = 0; i < t->count; ++i) {
        type_def *d = &t->items[i];
        if (d->kind == TYPE_FUNCTION && d->child == result &&
            d->param_count == count && d->variadic == !!variadic &&
            (!count || !memcmp(d->params, params, count * sizeof(*params))))
            return (type_id)i + 1;
    }
    if (count > SIZE_MAX / sizeof(*params)) {
        t->error = TYPE_ERR_OVERFLOW;
        return TYPE_INVALID;
    }
    type_def d = {0};
    d.kind = TYPE_FUNCTION;
    d.child = result;
    d.param_count = count;
    d.variadic = !!variadic;
    if (count) {
        d.params = malloc(count * sizeof(*params));
        if (!d.params) {
            t->error = TYPE_ERR_MEMORY;
            return TYPE_INVALID;
        }
        memcpy(d.params, params, count * sizeof(*params));
    }
    type_id id = append(t, d);
    if (!id) free(d.params);
    return id;
}

type_id type_tag(type_table *t, type_kind kind, const char *name)
{
    if (!t) return TYPE_INVALID;
    if ((kind != TYPE_STRUCT && kind != TYPE_UNION && kind != TYPE_ENUM) ||
        !name || !*name) {
        t->error = TYPE_ERR_INVALID;
        return TYPE_INVALID;
    }
    for (size_t i = 0; i < t->count; ++i) {
        type_def *d = &t->items[i];
        if (d->tag && !strcmp(d->tag, name)) {
            if (d->kind == kind) return (type_id)i + 1;
            t->error = TYPE_ERR_REDEFINITION;
            return TYPE_INVALID;
        }
    }
    type_def d = {0};
    d.kind = kind;
    d.tag = duplicate(name);
    if (!d.tag) {
        t->error = TYPE_ERR_MEMORY;
        return TYPE_INVALID;
    }
    type_id id = append(t, d);
    if (!id) free(d.tag);
    return id;
}

type_status type_define_tag(type_table *t, type_id id,
                            const char *const *names,
                            const type_id *members, size_t count)
{
    type_def *d = get(t, id);
    if (!d || (d->kind != TYPE_STRUCT && d->kind != TYPE_UNION) ||
        (count && (!names || !members))) return TYPE_ERR_INVALID;
    if (d->complete) return TYPE_ERR_REDEFINITION;
    if (!count || count > SIZE_MAX / sizeof(member_def))
        return TYPE_ERR_INVALID;
    member_def *m = calloc(count, sizeof(*m));
    if (!m) return TYPE_ERR_MEMORY;
    size_t size = 0, alignment = 1;
    type_status error = TYPE_OK;
    for (size_t i = 0; i < count; ++i) {
        const type_def *e = cget(t, members[i]);
        if (!names[i] || !*names[i] || !e ||
            e->kind == TYPE_VOID || e->kind == TYPE_FUNCTION) {
            error = TYPE_ERR_INVALID;
            break;
        }
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(names[j], names[i])) error = TYPE_ERR_REDEFINITION;
        if (error) break;
        if (!e->complete) {
            error = members[i] == id ? TYPE_ERR_RECURSIVE : TYPE_ERR_INCOMPLETE;
            break;
        }
        m[i].name = duplicate(names[i]);
        if (!m[i].name) { error = TYPE_ERR_MEMORY; break; }
        m[i].type = members[i];
        if (e->align > alignment) alignment = e->align;
        size_t offset = 0;
        if (d->kind == TYPE_STRUCT && !align_up(size, e->align, &offset)) {
            error = TYPE_ERR_OVERFLOW;
            break;
        }
        m[i].offset = offset;
        if (e->size > SIZE_MAX - offset) {
            error = TYPE_ERR_OVERFLOW;
            break;
        }
        size_t end = offset + e->size;
        if (end > size) size = end;
    }
    if (!error && !align_up(size, alignment, &size))
        error = TYPE_ERR_OVERFLOW;
    if (error) {
        for (size_t i = 0; i < count; ++i) free(m[i].name);
        free(m);
        t->error = error;
        return error;
    }
    d->members = m;
    d->member_count = count;
    d->size = size;
    d->align = alignment;
    d->complete = 1;
    t->error = TYPE_OK;
    return TYPE_OK;
}

type_status type_member(const type_table *t, type_id id, size_t index,
                        const char **name, type_id *member_type, size_t *offset)
{
    const type_def *d = cget(t, id);
    if (!d || !d->complete || index >= d->member_count)
        return TYPE_ERR_INVALID;
    if (name) *name = d->members[index].name;
    if (member_type) *member_type = d->members[index].type;
    if (offset) *offset = d->members[index].offset;
    return TYPE_OK;
}

size_t type_member_count(const type_table *t, type_id id)
{
    const type_def *d = cget(t, id);
    return d ? d->member_count : 0;
}

type_id type_referent(const type_table *t, type_id id)
{
    const type_def *d = cget(t, id);
    return d && (d->kind == TYPE_POINTER || d->kind == TYPE_FUNCTION)
           ? d->child : TYPE_INVALID;
}

type_id type_element(const type_table *t, type_id id)
{
    const type_def *d = cget(t, id);
    return d && d->kind == TYPE_ARRAY ? d->child : TYPE_INVALID;
}

size_t type_array_length(const type_table *t, type_id id)
{
    const type_def *d = cget(t, id);
    return d && d->kind == TYPE_ARRAY ? d->bound : 0;
}

type_status type_last_error(const type_table *t)
{
    return t ? t->error : TYPE_ERR_INVALID;
}
