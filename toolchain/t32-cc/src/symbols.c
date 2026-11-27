#include "symbols.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    symbol_info info;
} ordinary_entry;

typedef struct {
    tag_info info;
} tag_entry;

struct symbol_table {
    ordinary_entry *ordinary;
    size_t ordinary_count, ordinary_cap;
    tag_entry *tags;
    size_t tag_count, tag_cap;
    size_t *ordinary_marks, *tag_marks;
    size_t scopes, scope_cap;
};

static char *copy_name(const char *name)
{
    size_t len = strlen(name) + 1;
    char *p = malloc(len);
    if (p) memcpy(p, name, len);
    return p;
}

static int reserve(void **buffer, size_t *capacity, size_t count,
                   size_t element_size)
{
    if (count <= *capacity) return 1;
    size_t n = *capacity ? *capacity : 8;
    while (n < count) {
        if (n > SIZE_MAX / 2) return 0;
        n *= 2;
    }
    if (n > SIZE_MAX / element_size) return 0;
    void *p = realloc(*buffer, n * element_size);
    if (!p) return 0;
    *buffer = p;
    *capacity = n;
    return 1;
}

symbol_table *symbols_create(void)
{
    symbol_table *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    if (symbols_enter(t) != SYMBOL_OK) {
        symbols_destroy(t);
        return NULL;
    }
    return t;
}

void symbols_destroy(symbol_table *t)
{
    if (!t) return;
    for (size_t i = 0; i < t->ordinary_count; ++i)
        free((void *)t->ordinary[i].info.name);
    for (size_t i = 0; i < t->tag_count; ++i)
        free((void *)t->tags[i].info.name);
    free(t->ordinary);
    free(t->tags);
    free(t->ordinary_marks);
    free(t->tag_marks);
    free(t);
}

symbol_status symbols_enter(symbol_table *t)
{
    if (!t || t->scopes >= UINT_MAX) return SYMBOL_INVALID;
    if (t->scopes == t->scope_cap) {
        size_t n = t->scope_cap ? t->scope_cap * 2 : 8;
        if (n <= t->scope_cap || n > SIZE_MAX / sizeof(size_t))
            return SYMBOL_MEMORY;
        /* Allocate both arrays before modifying table state. */
        size_t *a = malloc(n * sizeof(*a));
        size_t *b = malloc(n * sizeof(*b));
        if (!a || !b) {
            free(a);
            free(b);
            return SYMBOL_MEMORY;
        }
        if (t->scopes) {
            memcpy(a, t->ordinary_marks, t->scopes * sizeof(*a));
            memcpy(b, t->tag_marks, t->scopes * sizeof(*b));
        }
        free(t->ordinary_marks);
        free(t->tag_marks);
        t->ordinary_marks = a;
        t->tag_marks = b;
        t->scope_cap = n;
    }
    t->ordinary_marks[t->scopes] = t->ordinary_count;
    t->tag_marks[t->scopes] = t->tag_count;
    ++t->scopes;
    return SYMBOL_OK;
}

symbol_status symbols_leave(symbol_table *t)
{
    if (!t || t->scopes <= 1) return SYMBOL_NO_SCOPE;
    size_t i = --t->scopes;
    for (size_t j = t->ordinary_marks[i]; j < t->ordinary_count; ++j)
        free((void *)t->ordinary[j].info.name);
    for (size_t j = t->tag_marks[i]; j < t->tag_count; ++j)
        free((void *)t->tags[j].info.name);
    t->ordinary_count = t->ordinary_marks[i];
    t->tag_count = t->tag_marks[i];
    return SYMBOL_OK;
}

unsigned symbols_depth(const symbol_table *t)
{
    return t && t->scopes ? (unsigned)(t->scopes - 1) : 0;
}

const symbol_info *symbols_lookup(const symbol_table *t, const char *name)
{
    if (!t || !name) return NULL;
    for (size_t i = t->ordinary_count; i; --i)
        if (!strcmp(t->ordinary[i - 1].info.name, name))
            return &t->ordinary[i - 1].info;
    return NULL;
}

const symbol_info *symbols_lookup_current(const symbol_table *t,
                                          const char *name)
{
    if (!t || !name || !t->scopes) return NULL;
    for (size_t i = t->ordinary_count; i > t->ordinary_marks[t->scopes - 1]; --i)
        if (!strcmp(t->ordinary[i - 1].info.name, name))
            return &t->ordinary[i - 1].info;
    return NULL;
}

const tag_info *symbols_lookup_tag(const symbol_table *t, const char *name)
{
    if (!t || !name) return NULL;
    for (size_t i = t->tag_count; i; --i)
        if (!strcmp(t->tags[i - 1].info.name, name))
            return &t->tags[i - 1].info;
    return NULL;
}

const tag_info *symbols_lookup_tag_current(const symbol_table *t,
                                           const char *name)
{
    if (!t || !name || !t->scopes) return NULL;
    for (size_t i = t->tag_count; i > t->tag_marks[t->scopes - 1]; --i)
        if (!strcmp(t->tags[i - 1].info.name, name))
            return &t->tags[i - 1].info;
    return NULL;
}

symbol_status symbols_bind(symbol_table *t, const char *name,
                           symbol_kind kind, type_id type, int64_t enum_value)
{
    if (!t || !t->scopes || !name || !*name || !type ||
        kind < SYMBOL_OBJECT || kind > SYMBOL_ENUM_CONSTANT)
        return SYMBOL_INVALID;
    if (symbols_lookup_current(t, name)) return SYMBOL_DUPLICATE;
    if (!reserve((void **)&t->ordinary, &t->ordinary_cap,
                 t->ordinary_count + 1, sizeof(*t->ordinary)))
        return SYMBOL_MEMORY;
    char *owned = copy_name(name);
    if (!owned) return SYMBOL_MEMORY;
    symbol_info s = {owned, kind, type, enum_value, symbols_depth(t)};
    t->ordinary[t->ordinary_count++].info = s;
    return SYMBOL_OK;
}

symbol_status symbols_bind_tag(symbol_table *t, const char *name,
                               type_kind kind, type_id type)
{
    if (!t || !t->scopes || !name || !*name || !type ||
        (kind != TYPE_STRUCT && kind != TYPE_UNION && kind != TYPE_ENUM))
        return SYMBOL_INVALID;
    if (symbols_lookup_tag_current(t, name)) return SYMBOL_DUPLICATE;
    if (!reserve((void **)&t->tags, &t->tag_cap,
                 t->tag_count + 1, sizeof(*t->tags)))
        return SYMBOL_MEMORY;
    char *owned = copy_name(name);
    if (!owned) return SYMBOL_MEMORY;
    tag_info s = {owned, kind, type, symbols_depth(t)};
    t->tags[t->tag_count++].info = s;
    return SYMBOL_OK;
}
