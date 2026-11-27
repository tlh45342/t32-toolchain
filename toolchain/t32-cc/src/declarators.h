#ifndef T32_CC_DECLARATORS_H
#define T32_CC_DECLARATORS_H

#include "types.h"
#include "symbols.h"
#include <stddef.h>

/* Token-independent declaration front end. The host lexer supplies tokens. */
typedef enum {
    DECL_IDENTIFIER, DECL_NUMBER, DECL_STAR, DECL_LPAREN, DECL_RPAREN,
    DECL_LBRACKET, DECL_RBRACKET, DECL_COMMA, DECL_SEMICOLON,
    DECL_END
} decl_token_kind;

typedef struct {
    decl_token_kind kind;
    const char *text;
    size_t number;
} decl_token;

typedef struct {
    char name[128];
    type_id type;
    size_t consumed;
} decl_result;

typedef enum {
    DECL_OK, DECL_SYNTAX, DECL_UNSUPPORTED, DECL_TYPE_ERROR,
    DECL_TOO_DEEP
} decl_status;

/* Parses one declaration specifier and one declarator, ending before ';'.
 * Supports int/char/void, typedef names, struct/union/enum tags,
 * pointer, parenthesized declarators, fixed/incomplete arrays, and
 * function parameter type lists. No initializer or storage class yet.
 */
decl_status decl_parse(type_table *types, const symbol_table *symbols,
                       const decl_token *tokens, size_t count,
                       decl_result *result);
#endif
