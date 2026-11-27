#include "preprocess.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * T32 host preprocessor, PP-02 / PP-04.
 *
 * This deliberately supports a documented subset of ISO C preprocessing.
 * Unsupported directives and expressions are errors, not silent omissions.
 * No target-specific code is present here.
 */
#define PP_MAX_DEPTH 16
#define PP_MAX_MACROS 1024
#define PP_MAX_BYTES (8u * 1024u * 1024u)
#define PP_MAX_CONDITIONALS 64

typedef struct {
    char *name;
    char *value;
    char **params;
    size_t param_count;
    int function_like;
} macro_t;

typedef struct {
    int parent_active;
    int active;
    int branch_taken;
    int saw_else;
} conditional_t;

typedef struct {
    macro_t macros[PP_MAX_MACROS];
    size_t macro_count;
    const t32_pp_options_t *options;
    char *out;
    size_t used;
    size_t capacity;
    t32_pp_location_t *locations;
    size_t location_count;
    size_t location_capacity;
    const char *current_path;
    size_t current_line;
    int collect_locations;
} context_t;

static char *copy_n(const char *s, size_t n)
{
    char *p = malloc(n + 1);

    if (p) {
        memcpy(p, s, n);
        p[n] = '\0';
    }
    return p;
}

static int ident_start(int ch)
{
    return isalpha((unsigned char)ch) || ch == '_';
}

static int ident_char(int ch)
{
    return isalnum((unsigned char)ch) || ch == '_';
}

static const char *skip_space(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r')
        ++p;
    return p;
}

static int append(context_t *c, const char *s, size_t n)
{
    size_t cap;
    char *p;

    if (n > PP_MAX_BYTES - c->used)
        return 0;
    if (c->used + n + 1 > c->capacity) {
        cap = c->capacity ? c->capacity : 1024;
        while (cap < c->used + n + 1)
            cap *= 2;
        if (cap > PP_MAX_BYTES + 1)
            cap = PP_MAX_BYTES + 1;
        p = realloc(c->out, cap);
        if (!p)
            return 0;
        c->out = p;
        c->capacity = cap;
    }
    if (c->collect_locations) {
        size_t i;
        for (i = 0; i < n; ++i) {
            if (c->used + i == 0 || c->out[c->used + i - 1] == '\n') {
                t32_pp_location_t *p;
                size_t cap;
                if (c->location_count == c->location_capacity) {
                    cap = c->location_capacity ? c->location_capacity * 2 : 128;
                    p = realloc(c->locations, cap * sizeof(*p));
                    if (!p)
                        return 0;
                    c->locations = p;
                    c->location_capacity = cap;
                }
                c->locations[c->location_count].path =
                    copy_n(c->current_path ? c->current_path : "",
                           strlen(c->current_path ? c->current_path : ""));
                if (!c->locations[c->location_count].path)
                    return 0;
                c->locations[c->location_count].line = c->current_line;
                ++c->location_count;
            }
            c->out[c->used + i] = s[i];
        }
    } else {
        memcpy(c->out + c->used, s, n);
    }
    c->used += n;
    c->out[c->used] = '\0';
    return 1;
}

static int macro_index(context_t *c, const char *s, size_t n)
{
    size_t i;

    for (i = 0; i < c->macro_count; ++i) {
        if (strlen(c->macros[i].name) == n &&
            strncmp(c->macros[i].name, s, n) == 0)
            return (int)i;
    }
    return -1;
}

static void free_macro(macro_t *m)
{
    size_t i;
    free(m->name);
    free(m->value);
    for (i = 0; i < m->param_count; ++i)
        free(m->params[i]);
    free(m->params);
    memset(m, 0, sizeof(*m));
}

static void undef_macro(context_t *c, const char *s, size_t n)
{
    int index = macro_index(c, s, n);

    if (index < 0)
        return;
    free_macro(&c->macros[index]);
    if ((size_t)index != c->macro_count - 1)
        c->macros[index] = c->macros[c->macro_count - 1];
    --c->macro_count;
}

static int define_macro(context_t *c, const char *name, size_t n,
                        const char *value, size_t value_length)
{
    int index = macro_index(c, name, n);
    char *replacement = copy_n(value, value_length);

    if (!replacement)
        return 0;
    if (index >= 0) {
        free(c->macros[index].value);
        c->macros[index].value = replacement;
        for (size_t k = 0; k < c->macros[index].param_count; ++k)
            free(c->macros[index].params[k]);
        free(c->macros[index].params);
        c->macros[index].params = NULL;
        c->macros[index].param_count = 0;
        c->macros[index].function_like = 0;
        return 1;
    }
    if (c->macro_count >= PP_MAX_MACROS) {
        free(replacement);
        return 0;
    }
    c->macros[c->macro_count].name = copy_n(name, n);
    if (!c->macros[c->macro_count].name) {
        free(replacement);
        return 0;
    }
    c->macros[c->macro_count].value = replacement;
    ++c->macro_count;
    return 1;
}


/* Parse the formal parameter list immediately following a macro name. */
static int define_function(context_t *c, const char *name, size_t name_length,
                           const char *p, const char *end)
{
    char *params[32] = {0};
    size_t count = 0, i;
    int index, ok = 0;
    const char *value;
    macro_t *m;

    ++p; /* '(' */
    while (p < end) {
        const char *start;
        while (p < end && isspace((unsigned char)*p))
            ++p;
        if (*p == ')') {
            ++p;
            break;
        }
        start = p;
        if (p == end || !ident_start(*p) || count == 32)
            goto done;
        while (p < end && ident_char(*p))
            ++p;
        params[count] = copy_n(start, (size_t)(p - start));
        if (!params[count])
            goto done;
        for (i = 0; i < count; ++i)
            if (strcmp(params[i], params[count]) == 0)
                goto done;
        ++count;
        while (p < end && isspace((unsigned char)*p))
            ++p;
        if (*p == ')') {
            ++p;
            break;
        }
        if (*p != ',')
            goto done;
        ++p;
        if (p == end)
            goto done;
    }
    if (p > end || p[-1] != ')')
        goto done;
    while (p < end && isspace((unsigned char)*p))
        ++p;
    value = p;
    if (!define_macro(c, name, name_length, value, (size_t)(end - value)))
        goto done;
    index = macro_index(c, name, name_length);
    m = &c->macros[index];
    m->params = calloc(count ? count : 1, sizeof(char *));
    if (!m->params)
        goto done;
    for (i = 0; i < count; ++i) {
        m->params[i] = params[i];
        params[i] = NULL;
    }
    m->param_count = count;
    m->function_like = 1;
    ok = 1;
done:
    for (i = 0; i < count; ++i)
        free(params[i]);
    return ok;
}

static int formal_index(const macro_t *m, const char *s, size_t n)
{
    size_t i;
    for (i = 0; i < m->param_count; ++i)
        if (strlen(m->params[i]) == n &&
            strncmp(m->params[i], s, n) == 0)
            return (int)i;
    return -1;
}

/* A scratch output buffer allows recursive expansion without leaking
 * intermediate macro text into the final preprocessed translation unit.
 */
static int expand(context_t *c, const char *s, size_t n,
                  int depth, unsigned char *active);

static char *expand_to_string(context_t *c, const char *s, size_t n,
                              int depth, unsigned char *active)
{
    char *saved = c->out, *result;
    size_t used = c->used, capacity = c->capacity;
    int ok;
    c->out = NULL;
    c->used = c->capacity = 0;
    ok = expand(c, s, n, depth, active);
    result = c->out;
    if (ok && !result)
        result = copy_n("", 0);
    if (!ok) {
        free(result);
        result = NULL;
    }
    c->out = saved;
    c->used = used;
    c->capacity = capacity;
    return result;
}

/* Read arguments with nested parentheses, quoted literals and commas. */
static int read_arguments(const char *s, size_t n, size_t open,
                          char **args, size_t *count, size_t *after)
{
    size_t i = open + 1, start = i, argc = 0;
    int nesting = 0;
    char quote = 0;
    if (i < n && s[i] == ')') {
        *count = 0;
        *after = i + 1;
        return 1;
    }
    for (; i < n; ++i) {
        char ch = s[i];
        if (quote) {
            if (ch == '\\' && i + 1 < n) {
                ++i;
                continue;
            }
            if (ch == quote)
                quote = 0;
            continue;
        }
        if (ch == '"' || ch == '\'') {
            quote = ch;
            continue;
        }
        if (ch == '(') {
            ++nesting;
            continue;
        }
        if (ch == ')' && nesting > 0) {
            --nesting;
            continue;
        }
        if ((ch == ',' && nesting == 0) || (ch == ')' && nesting == 0)) {
            if (argc == 32)
                return 0;
            args[argc] = copy_n(s + start, i - start);
            if (!args[argc])
                return 0;
            ++argc;
            if (ch == ')') {
                *count = argc;
                *after = i + 1;
                return 1;
            }
            start = i + 1;
        }
    }
    return 0;
}

/* Build a macro replacement. '#' uses unexpanded arguments, while
 * ordinary formal parameters are expanded before substitution.
 * ## removes adjacent whitespace, joining preprocessing tokens.
 */
static char *substitute(context_t *c, const macro_t *m, char **args,
                        int depth, unsigned char *active)
{
    context_t tmp = {0};
    size_t i = 0, n = strlen(m->value), k;
    char *expanded[32] = {0};
    char *result = NULL;
    int paste_next = 0;
    tmp.out = NULL;
    for (k = 0; k < m->param_count; ++k) {
        expanded[k] = expand_to_string(c, args[k], strlen(args[k]),
                                        depth + 1, active);
        if (!expanded[k])
            goto done;
    }
    while (i < n) {
        size_t j;
        int param;
        if (m->value[i] == '#' && i + 1 < n && m->value[i + 1] == '#') {
            while (tmp.used && isspace((unsigned char)tmp.out[tmp.used - 1]))
                tmp.out[--tmp.used] = '\0';
            i += 2;
            while (i < n && isspace((unsigned char)m->value[i]))
                ++i;
            paste_next = 1;
            continue;
        }
        if (m->value[i] == '#') {
            size_t pos = i + 1;
            while (pos < n && isspace((unsigned char)m->value[pos]))
                ++pos;
            j = pos;
            while (j < n && ident_char(m->value[j]))
                ++j;
            param = formal_index(m, m->value + pos, j - pos);
            if (param >= 0) {
                const char *raw = args[param];
                size_t x;
                if (!append(&tmp, "\"", 1))
                    goto done;
                for (x = 0; raw[x]; ++x) {
                    if ((raw[x] == '\\' || raw[x] == '"') &&
                        !append(&tmp, "\\", 1))
                        goto done;
                    if (!append(&tmp, raw + x, 1))
                        goto done;
                }
                if (!append(&tmp, "\"", 1))
                    goto done;
                i = j;
                continue;
            }
            goto done;
        }
        if (ident_start(m->value[i])) {
            j = i + 1;
            while (j < n && ident_char(m->value[j]))
                ++j;
            param = formal_index(m, m->value + i, j - i);
            if (param >= 0) {
                const char *replacement = expanded[param];
                size_t look = j;
                while (look < n && isspace((unsigned char)m->value[look]))
                    ++look;
                if (paste_next || (look + 1 < n && m->value[look] == '#' &&
                    m->value[look + 1] == '#'))
                    replacement = args[param];
                if (!append(&tmp, replacement, strlen(replacement)))
                    goto done;
            } else if (!append(&tmp, m->value + i, j - i)) {
                goto done;
            }
            paste_next = 0;
            i = j;
            continue;
        }
        if (!append(&tmp, m->value + i, 1))
            goto done;
        ++i;
    }
    result = tmp.out;
    tmp.out = NULL;
    if (!result)
        result = copy_n("", 0);
done:
    free(tmp.out);
    for (k = 0; k < m->param_count; ++k)
        free(expanded[k]);
    return result;
}

/* Expand object-like macros, preserving quoted strings and character literals.
 * The active expansion stack prevents recursive A -> B -> A expansion.
 */
static int expand(context_t *c, const char *s, size_t n,
                  int depth, unsigned char *active)
{
    size_t i = 0;

    if (depth > 32)
        return 0;
    while (i < n) {
        size_t end;
        int index;

        if (s[i] == '"' || s[i] == '\'') {
            char quote = s[i];
            end = i + 1;
            while (end < n) {
                if (s[end] == '\\' && end + 1 < n) {
                    end += 2;
                    continue;
                }
                if (s[end++] == quote)
                    break;
            }
            if (!append(c, s + i, end - i))
                return 0;
            i = end;
            continue;
        }
        if (s[i] == '/' && i + 1 < n && s[i + 1] == '/')
            return append(c, s + i, n - i);
        if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') {
            end = i + 2;
            while (end + 1 < n && !(s[end] == '*' && s[end + 1] == '/'))
                ++end;
            end = end + 1 < n ? end + 2 : n;
            if (!append(c, s + i, end - i))
                return 0;
            i = end;
            continue;
        }
        if (ident_start(s[i])) {
            end = i + 1;
            while (end < n && ident_char(s[end]))
                ++end;
            index = macro_index(c, s + i, end - i);
            if (index >= 0 && !active[index]) {
                macro_t *m = &c->macros[index];
                if (m->function_like) {
                    size_t open = end, argc = 0, after = 0, k;
                    char *args[32] = {0};
                    char *replacement = NULL;
                    int ok = 0;
                    while (open < n && isspace((unsigned char)s[open]))
                        ++open;
                    if (open >= n || s[open] != '(') {
                        if (!append(c, s + i, end - i))
                            return 0;
                        i = end;
                        continue;
                    }
                    if (!read_arguments(s, n, open, args, &argc, &after))
                        goto function_done;
                    if (argc == 0 && m->param_count == 1) {
                        args[0] = copy_n("", 0);
                        if (!args[0]) goto function_done;
                        argc = 1;
                    }
                    if (argc != m->param_count) {
                        fprintf(stderr, "t32-cc: macro %s expects %lu arguments, got %lu\n",
                                m->name, (unsigned long)m->param_count,
                                (unsigned long)argc);
                        goto function_done;
                    }
                    active[index] = 1;
                    replacement = substitute(c, m, args, depth, active);
                    if (replacement) {
                        /*
                         * Rescan a replacement ending in a macro name with
                         * an immediately following call in the outer stream.
                         * E.g. ID(FN)(41) must invoke FN(41).
                         */
                        size_t tail = strlen(replacement);
                        size_t next = after;
                        while (next < n && isspace((unsigned char)s[next]))
                            ++next;
                        if (tail && ident_char(replacement[tail - 1]) &&
                            next < n && s[next] == '(') {
                            size_t call_end, call_count, z;
                            char *call_args[32] = {0};
                            if (read_arguments(s, n, next, call_args,
                                               &call_count, &call_end)) {
                                char *joined = malloc(tail + call_end - after + 1);
                                if (joined) {
                                    memcpy(joined, replacement, tail);
                                    memcpy(joined + tail, s + after,
                                           call_end - after);
                                    joined[tail + call_end - after] = '\0';
                                    ok = expand(c, joined,
                                                tail + call_end - after,
                                                depth + 1, active);
                                    free(joined);
                                    after = call_end;
                                }
                            }
                            for (z = 0; z < 32; ++z)
                                free(call_args[z]);
                        } else {
                            ok = expand(c, replacement, tail,
                                        depth + 1, active);
                        }
                    }
                    active[index] = 0;
function_done:
                    free(replacement);
                    for (k = 0; k < 32; ++k)
                        free(args[k]);
                    if (!ok)
                        return 0;
                    i = after;
                    continue;
                }
                active[index] = 1;
                {
                    size_t tail = strlen(m->value), next = end;
                    int ok;
                    while (next < n && isspace((unsigned char)s[next]))
                        ++next;
                    if (tail && ident_char(m->value[tail - 1]) &&
                        next < n && s[next] == '(') {
                        size_t call_end, call_count, z;
                        char *call_args[32] = {0};
                        ok = 0;
                        if (read_arguments(s, n, next, call_args,
                                           &call_count, &call_end)) {
                            char *joined = malloc(tail + call_end - end + 1);
                            if (joined) {
                                memcpy(joined, m->value, tail);
                                memcpy(joined + tail, s + end, call_end - end);
                                joined[tail + call_end - end] = '\0';
                                ok = expand(c, joined, tail + call_end - end,
                                            depth + 1, active);
                                free(joined);
                                end = call_end;
                            }
                        }
                        for (z = 0; z < 32; ++z)
                            free(call_args[z]);
                    } else {
                        ok = expand(c, m->value, tail, depth + 1, active);
                    }
                    active[index] = 0;
                    if (!ok)
                        return 0;
                }
            } else if (!append(c, s + i, end - i)) {
                return 0;
            }
            i = end;
            continue;
        }
        if (!append(c, s + i, 1))
            return 0;
        ++i;
    }
    return 1;
}

static int expand_line(context_t *c, const char *s, size_t n)
{
    unsigned char active[PP_MAX_MACROS] = {0};
    unsigned char invoked[PP_MAX_MACROS] = {0};
    size_t scan = 0;
    char *current = copy_n(s, n);
    char *next;
    int pass, stable = 0;

    if (!current)
        return 0;
    /* Remember originally invoked function macros: they must not be
     * re-enabled by a later rescan of their own replacement text. */
    while (scan < n) {
        if (s[scan] == '"' || s[scan] == '\'') {
            char q = s[scan++];
            while (scan < n && s[scan] != q) {
                if (s[scan] == '\\' && scan + 1 < n)
                    ++scan;
                ++scan;
            }
            if (scan < n)
                ++scan;
        } else if (ident_start(s[scan])) {
            size_t start = scan, look;
            int mi;
            while (scan < n && ident_char(s[scan]))
                ++scan;
            mi = macro_index(c, s + start, scan - start);
            look = scan;
            while (look < n && isspace((unsigned char)s[look]))
                ++look;
            if (mi >= 0 && c->macros[mi].function_like &&
                look < n && s[look] == '(')
                invoked[mi] = 1;
        } else {
            ++scan;
        }
    }
    /*
     * Rescan the complete logical line after nested substitutions.
     * A nested expansion may expose a function-like macro name whose
     * invocation lies outside the inner replacement (WRAP(ID(FN))(41)).
     * A fixed point avoids repeatedly emitting partially expanded text.
     */
    for (pass = 0; pass < 16; ++pass) {
        memset(active, 0, sizeof(active));
        next = expand_to_string(c, current, strlen(current), 0, active);
        if (!next) {
            free(current);
            return 0;
        }
        if (strcmp(current, next) == 0) {
            stable = 1;
            free(current);
            current = next;
            break;
        }
        /*
         * Only repeat if the output exposes a function-like invocation.
         * Blind fixed-point expansion is incorrect for self-referential
         * object macros such as #define GROW GROW + 1.
         */
        {
            size_t pos = 0;
            int pending = 0;
            while (next[pos]) {
                if (next[pos] == '"' || next[pos] == '\'') {
                    char q = next[pos++];
                    while (next[pos] && next[pos] != q) {
                        if (next[pos] == '\\' && next[pos + 1])
                            ++pos;
                        ++pos;
                    }
                    if (next[pos])
                        ++pos;
                    continue;
                }
                if (ident_start(next[pos])) {
                    size_t start = pos, look;
                    int mi;
                    while (ident_char(next[pos]))
                        ++pos;
                    mi = macro_index(c, next + start, pos - start);
                    look = pos;
                    while (isspace((unsigned char)next[look]))
                        ++look;
                    if (mi >= 0 && !invoked[mi] &&
                        c->macros[mi].function_like &&
                        next[look] == '(') {
                        pending = 1;
                        break;
                    }
                } else {
                    ++pos;
                }
            }
            free(current);
            current = next;
            if (!pending) {
                stable = 1;
                break;
            }
        }
    }
    if (!stable) {
        fprintf(stderr, "t32-cc: macro expansion did not stabilize\n");
        free(current);
        return 0;
    }
    stable = append(c, current, strlen(current));
    free(current);
    return stable;
}

/*
 * Constant-expression evaluator for #if / #elif.
 * PP-02 accepts integer literals, defined(NAME), !, parentheses,
 * relational/equality, &&, and ||. Unsupported syntax fails explicitly.
 */
typedef struct {
    const char *p;
    context_t *ctx;
    int error;
    int depth;
} expr_t;

static long long expr_or(expr_t *e);

static long long expr_primary(expr_t *e)
{
    const char *start;
    long long value;
    char *end;

    e->p = skip_space(e->p);
    if (++e->depth > 64) {
        e->error = 1;
        return 0;
    }
    if (*e->p == '(') {
        ++e->p;
        value = expr_or(e);
        e->p = skip_space(e->p);
        if (*e->p != ')')
            e->error = 1;
        else
            ++e->p;
    } else if (strncmp(e->p, "defined", 7) == 0 &&
               !ident_char(e->p[7])) {
        int parens;
        e->p = skip_space(e->p + 7);
        parens = *e->p == '(';
        if (parens)
            e->p = skip_space(e->p + 1);
        start = e->p;
        if (!ident_start(*e->p))
            e->error = 1;
        while (ident_char(*e->p))
            ++e->p;
        value = macro_index(e->ctx, start, (size_t)(e->p - start)) >= 0;
        e->p = skip_space(e->p);
        if (parens) {
            if (*e->p != ')')
                e->error = 1;
            else
                ++e->p;
        }
    } else if (ident_start(*e->p)) {
        int index;
        start = e->p;
        while (ident_char(*e->p))
            ++e->p;
        index = macro_index(e->ctx, start, (size_t)(e->p - start));
        value = 0;
        if (index >= 0) {
            const char *replacement = e->ctx->macros[index].value;
            char *tail;
            long long number = strtoll(replacement, &tail, 0);
            if (tail != replacement && *skip_space(tail) == '\0')
                value = number;
        }
    } else {
        errno = 0;
        value = strtoll(e->p, &end, 0);
        if (end == e->p || errno == ERANGE)
            e->error = 1;
        else
            e->p = end;
    }
    --e->depth;
    return value;
}

static long long expr_unary(expr_t *e)
{
    e->p = skip_space(e->p);
    if (*e->p == '!') {
        ++e->p;
        return !expr_unary(e);
    }
    if (*e->p == '+') {
        ++e->p;
        return expr_unary(e);
    }
    if (*e->p == '-') {
        ++e->p;
        return -expr_unary(e);
    }
    return expr_primary(e);
}

static long long expr_mul(expr_t *e)
{
    long long lhs = expr_unary(e);

    for (;;) {
        char op;
        long long rhs;
        e->p = skip_space(e->p);
        op = *e->p;
        if (op != '*' && op != '/' && op != '%')
            return lhs;
        ++e->p;
        rhs = expr_unary(e);
        if ((op == '/' || op == '%') && rhs == 0) {
            e->error = 1;
            return 0;
        }
        if (op == '*')
            lhs *= rhs;
        else if (op == '/')
            lhs /= rhs;
        else
            lhs %= rhs;
    }
}

static long long expr_add(expr_t *e)
{
    long long lhs = expr_mul(e);

    for (;;) {
        char op;
        long long rhs;
        e->p = skip_space(e->p);
        op = *e->p;
        if (op != '+' && op != '-')
            return lhs;
        ++e->p;
        rhs = expr_mul(e);
        lhs = op == '+' ? lhs + rhs : lhs - rhs;
    }
}

static long long expr_rel(expr_t *e)
{
    long long lhs = expr_add(e);

    for (;;) {
        long long rhs;
        int op;
        e->p = skip_space(e->p);
        if (strncmp(e->p, "<=", 2) == 0)
            op = 1;
        else if (strncmp(e->p, ">=", 2) == 0)
            op = 2;
        else if (*e->p == '<')
            op = 3;
        else if (*e->p == '>')
            op = 4;
        else
            return lhs;
        e->p += op < 3 ? 2 : 1;
        rhs = expr_add(e);
        lhs = op == 1 ? lhs <= rhs : op == 2 ? lhs >= rhs :
              op == 3 ? lhs < rhs : lhs > rhs;
    }
}

static long long expr_equal(expr_t *e)
{
    long long lhs = expr_rel(e);

    for (;;) {
        int equal;
        long long rhs;
        e->p = skip_space(e->p);
        if (strncmp(e->p, "==", 2) == 0)
            equal = 1;
        else if (strncmp(e->p, "!=", 2) == 0)
            equal = 0;
        else
            return lhs;
        e->p += 2;
        rhs = expr_rel(e);
        lhs = equal ? lhs == rhs : lhs != rhs;
    }
}

static long long expr_and(expr_t *e)
{
    long long lhs = expr_equal(e);

    for (;;) {
        e->p = skip_space(e->p);
        if (strncmp(e->p, "&&", 2) != 0)
            return lhs;
        e->p += 2;
        {
            long long rhs = expr_equal(e);
            lhs = lhs && rhs;
        }
    }
}

static long long expr_or(expr_t *e)
{
    long long lhs = expr_and(e);

    for (;;) {
        e->p = skip_space(e->p);
        if (strncmp(e->p, "||", 2) != 0)
            return lhs;
        e->p += 2;
        {
            long long rhs = expr_and(e);
            lhs = lhs || rhs;
        }
    }
}

static int evaluate_if(context_t *c, const char *text, int *result)
{
    expr_t e = {0};
    long long value;

    e.p = text;
    e.ctx = c;
    value = expr_or(&e);
    e.p = skip_space(e.p);
    if (e.error || *e.p != '\0')
        return 0;
    *result = value != 0;
    return 1;
}

static char *path_join(const char *directory, size_t n, const char *name)
{
    size_t m = strlen(name);
    int separator = n && directory[n - 1] != '/' && directory[n - 1] != '\\';
    char *p = malloc(n + separator + m + 1);

    if (!p)
        return NULL;
    memcpy(p, directory, n);
    if (separator)
        p[n++] = '/';
    memcpy(p + n, name, m + 1);
    return p;
}

static char *find_include(context_t *c, const char *including,
                          const char *name, int quoted)
{
    const char *slash;
    size_t i;
    char *candidate;
    FILE *probe;

    if (quoted) {
        const char *backslash = strrchr(including, '\\');
        slash = strrchr(including, '/');
        if (backslash && (!slash || backslash > slash))
            slash = backslash;
        candidate = path_join(including,
                              slash ? (size_t)(slash - including + 1) : 0,
                              name);
        if (!candidate)
            return NULL;
        probe = fopen(candidate, "rb");
        if (probe) {
            fclose(probe);
            return candidate;
        }
        free(candidate);
    }
    if (c->options) {
        for (i = 0; i < c->options->include_count; ++i) {
            const char *dir = c->options->include_dirs[i];
            candidate = path_join(dir, strlen(dir), name);
            if (!candidate)
                return NULL;
            probe = fopen(candidate, "rb");
            if (probe) {
                fclose(probe);
                return candidate;
            }
            free(candidate);
        }
    }
    return NULL;
}


/*
 * Translation phases 2 and 3 (restricted):
 * splice backslash-newline, then replace comments with whitespace.
 * Retain physical newline counts so diagnostics and line-oriented
 * preprocessing remain meaningful.
 */
static char *normalize_source(const char *source, size_t length,
                              size_t *normalized_length,
                              size_t **line_map_out)
{
    char *spliced = malloc(length + 1);
    char *normalized = malloc(length + 1);
    size_t *line_map = NULL;
    size_t lines = 1, physical_line = 1, logical_line = 0;
    size_t i = 0, j = 0, k = 0;
    int in_block = 0, in_line = 0;
    char quote = 0;
    if (!spliced || !normalized)
        goto fail;
    for (i = 0; i < length; ++i)
        if (source[i] == '\n')
            ++lines;
    if (lines > (size_t)-1 / sizeof(*line_map))
        goto fail;
    line_map = calloc(lines + 1, sizeof(*line_map));
    if (!line_map)
        goto fail;
    line_map[0] = 1;
    i = 0;
    while (i < length) {
        if (source[i] == '\\' && i + 1 < length &&
            (source[i + 1] == '\n' ||
             (source[i + 1] == '\r' && i + 2 < length &&
              source[i + 2] == '\n'))) {
            i += source[i + 1] == '\r' ? 3 : 2;
            ++physical_line;
            continue;
        }
        if (source[i] == '\r' && i + 1 < length && source[i + 1] == '\n') {
            ++i;
            continue;
        }
        if (source[i] == '\n') {
            ++physical_line;
            line_map[++logical_line] = physical_line;
        }
        spliced[j++] = source[i++];
    }
    spliced[j] = '\0';
    for (i = 0; i < j;) {
        char ch = spliced[i];
        if (in_line) {
            if (ch == '\n') {
                in_line = 0;
                normalized[k++] = '\n';
            }
            ++i;
            continue;
        }
        if (in_block) {
            if (ch == '*' && i + 1 < j && spliced[i + 1] == '/') {
                in_block = 0;
                i += 2;
            } else {
                if (ch == '\n')
                    normalized[k++] = '\n';
                ++i;
            }
            continue;
        }
        if (quote) {
            normalized[k++] = ch;
            if (ch == '\\' && i + 1 < j) {
                normalized[k++] = spliced[++i];
            } else if (ch == quote) {
                quote = 0;
            }
            ++i;
            continue;
        }
        if (ch == '"' || ch == '\'') {
            quote = ch;
            normalized[k++] = ch;
            ++i;
            continue;
        }
        if (ch == '/' && i + 1 < j && spliced[i + 1] == '*') {
            normalized[k++] = ' ';
            in_block = 1;
            i += 2;
            continue;
        }
        if (ch == '/' && i + 1 < j && spliced[i + 1] == '/') {
            normalized[k++] = ' ';
            in_line = 1;
            i += 2;
            continue;
        }
        normalized[k++] = ch;
        ++i;
    }
    free(spliced);
    if (in_block || quote) {
        fprintf(stderr, "t32-cc: unterminated comment or literal\n");
        free(normalized);
        free(line_map);
        return NULL;
    }
    normalized[k] = '\0';
    *normalized_length = k;
    *line_map_out = line_map;
    return normalized;
fail:
    free(spliced);
    free(normalized);
    free(line_map);
    return NULL;
}

static int process_file(context_t *c, const char *path, int depth)
{
    FILE *f;
    char *source = NULL;
    char *included = NULL;
    long file_size;
    size_t source_length;
    char *normalized;
    size_t *line_map = NULL;
    size_t offset = 0;
    size_t line_number = 0;
    conditional_t conditions[PP_MAX_CONDITIONALS];
    int nesting = 0;
    int ok = 0;

    if (depth > PP_MAX_DEPTH) {
        fprintf(stderr, "t32-cc: include depth exceeded: %s\n", path);
        return 0;
    }
    f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "t32-cc: cannot open %s\n", path);
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0 ||
        (file_size = ftell(f)) < 0 ||
        (unsigned long)file_size > PP_MAX_BYTES ||
        fseek(f, 0, SEEK_SET) != 0)
        goto done;
    source = malloc((size_t)file_size + 1);
    if (!source)
        goto done;
    if (fread(source, 1, (size_t)file_size, f) != (size_t)file_size)
        goto done;
    source[file_size] = '\0';
    normalized = normalize_source(source, (size_t)file_size,
                                  &source_length, &line_map);
    if (!normalized)
        goto done;
    free(source);
    source = normalized;
    file_size = (long)source_length;

    while (offset < (size_t)file_size) {
        const char *line = source + offset;
        const char *end = memchr(line, '\n', (size_t)file_size - offset);
        const char *p;
        const char *word;
        size_t n, word_length;
        int active, handled = 0;
        size_t diagnostic_line;

        diagnostic_line = line_map[line_number++];
        if (!end)
            end = source + file_size;
        n = (size_t)(end - line);
        p = line;
        while (p < end && (*p == ' ' || *p == '\t'))
            ++p;
        active = nesting == 0 || conditions[nesting - 1].active;
        if (p < end && *p == '#') {
            ++p;
            while (p < end && (*p == ' ' || *p == '\t'))
                ++p;
            word = p;
            while (p < end && ident_char(*p))
                ++p;
            word_length = (size_t)(p - word);
            while (p < end && (*p == ' ' || *p == '\t'))
                ++p;
            if (word_length == 2 && strncmp(word, "if", 2) == 0) {
                int value = 0;
                char *expr = copy_n(p, (size_t)(end - p));
                if (!expr)
                    goto done;
                if (active && !evaluate_if(c, expr, &value)) {
                    fprintf(stderr, "%s:%lu: unsupported #if expression\n",
                            path, (unsigned long)diagnostic_line);
                    free(expr);
                    goto done;
                }
                free(expr);
                if (nesting >= PP_MAX_CONDITIONALS)
                    goto done;
                conditions[nesting].parent_active = active;
                conditions[nesting].active = active && value;
                conditions[nesting].branch_taken = active && value;
                conditions[nesting].saw_else = 0;
                ++nesting;
                handled = 1;
            } else if ((word_length == 5 && strncmp(word, "ifdef", 5) == 0) ||
                       (word_length == 6 && strncmp(word, "ifndef", 6) == 0)) {
                const char *name = p;
                int defined, value;
                while (p < end && ident_char(*p))
                    ++p;
                if (p == name || nesting >= PP_MAX_CONDITIONALS)
                    goto done;
                defined = macro_index(c, name, (size_t)(p - name)) >= 0;
                value = word_length == 5 ? defined : !defined;
                conditions[nesting].parent_active = active;
                conditions[nesting].active = active && value;
                conditions[nesting].branch_taken = active && value;
                conditions[nesting].saw_else = 0;
                ++nesting;
                handled = 1;
            } else if (word_length == 4 && strncmp(word, "elif", 4) == 0) {
                conditional_t *cond;
                int value = 0;
                char *expr;
                if (!nesting || conditions[nesting - 1].saw_else)
                    goto done;
                cond = &conditions[nesting - 1];
                expr = copy_n(p, (size_t)(end - p));
                if (!expr)
                    goto done;
                if (cond->parent_active && !cond->branch_taken &&
                    !evaluate_if(c, expr, &value)) {
                    free(expr);
                    goto done;
                }
                free(expr);
                cond->active = cond->parent_active && !cond->branch_taken && value;
                if (cond->active)
                    cond->branch_taken = 1;
                handled = 1;
            } else if (word_length == 4 && strncmp(word, "else", 4) == 0) {
                conditional_t *cond;
                if (!nesting || conditions[nesting - 1].saw_else)
                    goto done;
                cond = &conditions[nesting - 1];
                cond->active = cond->parent_active && !cond->branch_taken;
                cond->branch_taken = 1;
                cond->saw_else = 1;
                handled = 1;
            } else if (word_length == 5 && strncmp(word, "endif", 5) == 0) {
                if (!nesting)
                    goto done;
                --nesting;
                handled = 1;
            } else if (!active) {
                handled = 1;
            } else if (word_length == 7 && strncmp(word, "include", 7) == 0) {
                const char *name;
                char close;
                char *header;
                int quoted;
                if (p == end || (*p != '"' && *p != '<'))
                    goto done;
                quoted = *p == '"';
                close = quoted ? '"' : '>';
                name = ++p;
                while (p < end && *p != close)
                    ++p;
                if (p == end)
                    goto done;
                header = copy_n(name, (size_t)(p - name));
                if (!header)
                    goto done;
                included = find_include(c, path, header, quoted);
                if (!included)
                    fprintf(stderr, "%s:%lu: cannot find include %s\n",
                            path, (unsigned long)diagnostic_line, header);
                free(header);
                if (!included || !process_file(c, included, depth + 1))
                    goto done;
                free(included);
                included = NULL;
                handled = 1;
            } else if (word_length == 6 && strncmp(word, "define", 6) == 0) {
                const char *name = p;
                size_t name_length;
                while (p < end && ident_char(*p))
                    ++p;
                name_length = (size_t)(p - name);
                if (!name_length || !ident_start(*name))
                    goto done;
                if (p < end && *p == '(') {
                    if (!define_function(c, name, name_length, p, end))
                        goto done;
                    handled = 1;
                    goto directive_done;
                }
                while (p < end && (*p == ' ' || *p == '\t'))
                    ++p;
                if (!define_macro(c, name, name_length, p, (size_t)(end - p)))
                    goto done;
                handled = 1;
            } else if (word_length == 5 && strncmp(word, "undef", 5) == 0) {
                const char *name = p;
                while (p < end && ident_char(*p))
                    ++p;
                if (p == name)
                    goto done;
                undef_macro(c, name, (size_t)(p - name));
                handled = 1;
            } else if (word_length == 0 && p == end) {
                handled = 1;
            } else {
                fprintf(stderr, "%s:%lu: unsupported directive: %.*s\n",
                        path, (unsigned long)diagnostic_line, (int)n, line);
                goto done;
            }
        }
directive_done:
        c->current_path = path;
        c->current_line = diagnostic_line;
        if (!handled && active && !expand_line(c, line, n))
            goto done;
        if (end < source + file_size && !append(c, "\n", 1))
            goto done;
        offset += n + (end < source + file_size);
    }
    if (nesting != 0) {
        fprintf(stderr, "%s: unterminated conditional\n", path);
        goto done;
    }
    ok = 1;
done:
    if (!ok)
        fprintf(stderr, "t32-cc: preprocessing failed: %s:%lu\n",
                path, (unsigned long)(line_map && line_number ?
                       line_map[line_number - 1] : 1));
    free(line_map);
    free(included);
    free(source);
    fclose(f);
    return ok;
}

void t32_preprocess_free_locations(t32_pp_location_t *locations, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i)
        free(locations[i].path);
    free(locations);
}

int t32_preprocess_mapped(const char *path, const t32_pp_options_t *options,
                          char **output, size_t *length,
                          t32_pp_location_t **locations, size_t *line_count)
{
    context_t *c = calloc(1, sizeof(*c));
    size_t i;
    int ok;

    if (!c)
        return 0;
    c->options = options;
    c->collect_locations = locations != NULL && line_count != NULL;
    c->current_path = path;
    c->current_line = 1;
    ok = 1;
    if (options) {
        for (i = 0; i < options->define_count; ++i) {
            const char *def = options->defines[i];
            const char *eq = strchr(def, '=');
            size_t n = eq ? (size_t)(eq - def) : strlen(def);
            size_t j;
            if (!n || !ident_start(def[0])) {
                ok = 0;
                break;
            }
            for (j = 1; j < n; ++j) {
                if (!ident_char(def[j])) {
                    ok = 0;
                    break;
                }
            }
            if (!ok || !define_macro(c, def, n,
                                     eq ? eq + 1 : "1",
                                     eq ? strlen(eq + 1) : 1)) {
                ok = 0;
                break;
            }
        }
        for (i = 0; ok && i < options->undefine_count; ++i) {
            const char *name = options->undefines[i];
            undef_macro(c, name, strlen(name));
        }
    }
    if (ok)
        ok = process_file(c, path, 0);
    if (ok && !c->out)
        ok = append(c, "", 0);
    if (ok) {
        *output = c->out;
        *length = c->used;
        c->out = NULL;
        if (c->collect_locations) {
            *locations = c->locations;
            *line_count = c->location_count;
            c->locations = NULL;
            c->location_count = 0;
        }
    }
    t32_preprocess_free_locations(c->locations, c->location_count);
    for (i = 0; i < c->macro_count; ++i)
        free_macro(&c->macros[i]);
    free(c->out);
    free(c);
    return ok;
}
int t32_preprocess(const char *path, const t32_pp_options_t *options,
                   char **output, size_t *length)
{
    return t32_preprocess_mapped(path, options, output, length, NULL, NULL);
}
