#include "declarators.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

#define DECL_MAX_OPS 64
#define DECL_MAX_PARAMS 32
#define DECL_MAX_RECURSION 32

typedef enum { OP_POINTER, OP_ARRAY, OP_FUNCTION } op_kind;
typedef struct {
    op_kind kind;
    size_t bound;
    type_id params[DECL_MAX_PARAMS];
    size_t param_count;
    int variadic;
} operation;

typedef struct {
    type_table *types;
    const symbol_table *symbols;
    const decl_token *tokens;
    size_t count, pos;
    operation ops[DECL_MAX_OPS];
    size_t op_count;
    unsigned depth;
    decl_status error;
} context;

static const decl_token *peek(context *c)
{
    static const decl_token end = {DECL_END, NULL, 0};
    return c->pos < c->count ? &c->tokens[c->pos] : &end;
}

static int accept(context *c, decl_token_kind kind)
{
    if (peek(c)->kind != kind) return 0;
    ++c->pos;
    return 1;
}

static int word(context *c, const char *name)
{
    return peek(c)->kind == DECL_IDENTIFIER && peek(c)->text &&
           strcmp(peek(c)->text, name) == 0;
}

static int add_op(context *c, operation op)
{
    if (c->op_count == DECL_MAX_OPS) {
        c->error = DECL_TOO_DEEP;
        return 0;
    }
    c->ops[c->op_count++] = op;
    return 1;
}

static type_id specifier(context *c)
{
    type_id id = TYPE_INVALID;
    if (word(c, "int")) id = type_builtin(c->types, TYPE_INT);
    else if (word(c, "char")) id = type_builtin(c->types, TYPE_CHAR);
    else if (word(c, "void")) id = type_builtin(c->types, TYPE_VOID);
    else if (word(c, "struct") || word(c, "union") || word(c, "enum")) {
        type_kind kind = word(c, "struct") ? TYPE_STRUCT :
                         word(c, "union") ? TYPE_UNION : TYPE_ENUM;
        ++c->pos;
        if (peek(c)->kind != DECL_IDENTIFIER || !peek(c)->text) {
            c->error = DECL_SYNTAX;
            return TYPE_INVALID;
        }
        const tag_info *tag = symbols_lookup_tag(c->symbols, peek(c)->text);
        if (!tag || tag->kind != kind) {
            c->error = DECL_TYPE_ERROR;
            return TYPE_INVALID;
        }
        id = tag->type;
    } else if (peek(c)->kind == DECL_IDENTIFIER && peek(c)->text) {
        const symbol_info *sym = symbols_lookup(c->symbols, peek(c)->text);
        if (sym && sym->kind == SYMBOL_TYPEDEF) id = sym->type;
    }
    if (!id) {
        c->error = DECL_TYPE_ERROR;
        return TYPE_INVALID;
    }
    ++c->pos;
    return id;
}

static int declarator(context *c, char *name, size_t capacity, int abstract);

static int parameter(context *c, type_id *out)
{
    type_id base = specifier(c);
    if (!base) return 0;
    /* Parameter declarators have their own operation stack. */
    operation saved[DECL_MAX_OPS];
    size_t saved_count = c->op_count;
    memcpy(saved, c->ops, saved_count * sizeof(*saved));
    c->op_count = 0;
    char ignored[128] = {0};
    if (peek(c)->kind == DECL_STAR || peek(c)->kind == DECL_IDENTIFIER ||
        peek(c)->kind == DECL_LPAREN || peek(c)->kind == DECL_LBRACKET) {
        if (!declarator(c, ignored, sizeof(ignored), 1)) return 0;
    }
    for (size_t n = c->op_count; n; --n) {
        operation *op = &c->ops[n - 1];
        if (op->kind == OP_POINTER) base = type_pointer(c->types, base);
        else if (op->kind == OP_ARRAY)
            base = op->bound ? type_array(c->types, base, op->bound) :
                              type_array_incomplete(c->types, base);
        else base = type_function(c->types, base, op->params,
                                  op->param_count, op->variadic);
        if (!base) { c->error = DECL_TYPE_ERROR; return 0; }
    }
    c->op_count = saved_count;
    memcpy(c->ops, saved, saved_count * sizeof(*saved));
    if (type_kind_of(c->types, base) == TYPE_ARRAY)
        base = type_pointer(c->types, type_element(c->types, base));
    else if (type_kind_of(c->types, base) == TYPE_FUNCTION)
        base = type_pointer(c->types, base);
    if (!base) { c->error = DECL_TYPE_ERROR; return 0; }
    *out = base;
    return 1;
}

static int declarator(context *c, char *name, size_t capacity, int abstract)
{
    if (++c->depth > DECL_MAX_RECURSION) {
        c->error = DECL_TOO_DEEP;
        return 0;
    }
    size_t pointers = 0;
    while (accept(c, DECL_STAR)) ++pointers;
    if (accept(c, DECL_LPAREN)) {
        if (!declarator(c, name, capacity, abstract) ||
            !accept(c, DECL_RPAREN)) {
            c->error = DECL_SYNTAX;
            return 0;
        }
    } else if (peek(c)->kind == DECL_IDENTIFIER && peek(c)->text) {
        size_t length = strlen(peek(c)->text);
        if (length + 1 > capacity) {
            c->error = DECL_SYNTAX;
            return 0;
        }
        memcpy(name, peek(c)->text, length + 1);
        ++c->pos;
    } else if (!abstract) {
        c->error = DECL_SYNTAX;
        return 0;
    }
    for (;;) {
        if (accept(c, DECL_LBRACKET)) {
            operation op = {0};
            op.kind = OP_ARRAY;
            if (peek(c)->kind == DECL_NUMBER) {
                op.bound = peek(c)->number;
                if (!op.bound) { c->error = DECL_TYPE_ERROR; return 0; }
                ++c->pos;
            }
            if (!accept(c, DECL_RBRACKET)) {
                c->error = DECL_SYNTAX;
                return 0;
            }
            if (!add_op(c, op)) return 0;
        } else if (accept(c, DECL_LPAREN)) {
            operation op = {0};
            op.kind = OP_FUNCTION;
            if (word(c, "void") && c->pos + 1 < c->count &&
                c->tokens[c->pos + 1].kind == DECL_RPAREN) {
                ++c->pos;
            } else if (peek(c)->kind != DECL_RPAREN) {
                for (;;) {
                    if (op.param_count == DECL_MAX_PARAMS) {
                        c->error = DECL_TOO_DEEP;
                        return 0;
                    }
                    if (!parameter(c, &op.params[op.param_count++]))
                        return 0;
                    if (!accept(c, DECL_COMMA)) break;
                }
            }
            if (!accept(c, DECL_RPAREN)) {
                c->error = DECL_SYNTAX;
                return 0;
            }
            if (!add_op(c, op)) return 0;
        } else break;
    }
    while (pointers--) {
        operation op = {0};
        op.kind = OP_POINTER;
        if (!add_op(c, op)) return 0;
    }
    --c->depth;
    return 1;
}

decl_status decl_parse(type_table *types, const symbol_table *symbols,
                       const decl_token *tokens, size_t count,
                       decl_result *result)
{
    if (!types || !tokens || !result) return DECL_SYNTAX;
    memset(result, 0, sizeof(*result));
    context c = {0};
    c.types = types;
    c.symbols = symbols;
    c.tokens = tokens;
    c.count = count;
    type_id base = specifier(&c);
    if (!base) return c.error;
    if (!declarator(&c, result->name, sizeof(result->name), 0))
        return c.error ? c.error : DECL_SYNTAX;
    if (peek(&c)->kind != DECL_SEMICOLON &&
        peek(&c)->kind != DECL_END) return DECL_SYNTAX;
    for (size_t n = c.op_count; n; --n) {
        operation *op = &c.ops[n - 1];
        if (op->kind == OP_POINTER) base = type_pointer(types, base);
        else if (op->kind == OP_ARRAY)
            base = op->bound ? type_array(types, base, op->bound) :
                              type_array_incomplete(types, base);
        else base = type_function(types, base, op->params,
                                  op->param_count, op->variadic);
        if (!base) return DECL_TYPE_ERROR;
    }
    result->type = base;
    result->consumed = c.pos;
    return DECL_OK;
}
