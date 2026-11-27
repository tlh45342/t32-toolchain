#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "preprocess.h"
#include "declarators.h"

#ifndef T32CC_VERSION
#define T32CC_VERSION "0.9.0"
#endif

#ifdef _WIN32
#define PATH_SEP '\\'
#define NULL_REDIRECT " >NUL"
#else
#define PATH_SEP '/'
#define NULL_REDIRECT " >/dev/null"
#endif

typedef enum {
    TOK_EOF = 0,
    TOK_IDENTIFIER,
    TOK_INTEGER,
    TOK_STRING,
    TOK_LPAREN,
    TOK_RPAREN,
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_LBRACKET,
    TOK_RBRACKET,
    TOK_SEMICOLON,
    TOK_COMMA,
    TOK_DOT,
    TOK_ARROW,
    TOK_MINUS,
    TOK_PLUS,
    TOK_STAR,
    TOK_AMPERSAND,
    TOK_SLASH,
    TOK_PERCENT,
    TOK_ASSIGN,
    TOK_EQ,
    TOK_NE,
    TOK_LT,
    TOK_LE,
    TOK_GT,
    TOK_GE,
    TOK_INVALID
} token_kind_t;

typedef struct {
    token_kind_t kind;
    const char *start;
    size_t length;
    uint32_t integer_value;
    int line;
    int column;
} token_t;

typedef struct {
    const char *path;
    const char *source;
    size_t length;
    size_t offset;
    int line;
    int column;
} lexer_t;

typedef struct {
    lexer_t lexer;
    token_t current;
    int failed;
    int loop_depth;
    const t32_pp_location_t *locations;
    size_t location_count;
} parser_t;

typedef enum { MODE_LINK = 0, MODE_ASSEMBLY, MODE_OBJECT, MODE_PREPROCESS } output_mode_t;

typedef struct {
    const char *input_path;
    const char *output_path;
    output_mode_t mode;
    int verbose;
    int no_startfiles;
    int no_defaultlibs;
    int blackjack;
    t32_pp_options_t preprocessor;
} options_t;

static void print_usage(FILE *stream, const char *program_name)
{
    fprintf(stream,
        "Usage: %s [options] <input.c>\n\n"
        "T32 C compiler driver - Stage 24\n\n"
        "Supported source form:\n"
        "  int main(void) { return <integer>; }\n"
        "  int main(void) { int <name> = <integer>; return <name>; }\n"
        "  int main(void) { int <name> = <integer>; <name> = <expr>; return <expr>; }\n\n"
        "Expressions support chained arithmetic, parentheses, and comparisons.\n"
        "Comparison operators are ==, !=, <, <=, >, and >= and produce integer 0 or 1.\n"
        "Stage 24 adds named structs, local struct objects, and member access.\n\n"
        "Options:\n"
        "  -E                 Preprocess source and stop (writes .i by default)\n"
        "  -I DIR             Add header search directory\n"
        "  -D NAME[=VALUE]    Define an object macro (default value 1)\n"
        "  -U NAME            Undefine a command-line macro\n"
        "  -S                 Compile to assembly and stop\n"
        "  -c                 Compile to relocatable object and stop\n"
        "  -o FILE            Write output to FILE\n"
        "  -v, --verbose      Show compiler phases and invoked tools\n"
        "  --blackjack        Link a BLACKJACK process at 0x00068000\n"
        "  -nostartfiles      Do not link the default crt0.o startup object\n"
        "  -nodefaultlibs     Do not link the default libt32.a runtime library\n"
        "  -nostdlib          Do not link crt0.o or libt32.a\n"
        "      --version      Show version\n"
        "  -h, --help         Show this help\n",
        program_name);
}

static int make_default_output_path(const char *input, const char *suffix,
                                    char *output, size_t output_size)
{
    const char *slash = strrchr(input, '/');
    const char *backslash = strrchr(input, '\\');
    const char *base = input;
    const char *dot;
    size_t prefix_length;
    size_t suffix_length = strlen(suffix);

    if (slash && (!backslash || slash > backslash)) base = slash + 1;
    else if (backslash) base = backslash + 1;

    dot = strrchr(base, '.');
    if (!dot || dot == base) dot = input + strlen(input);
    prefix_length = (size_t)(dot - input);
    if (prefix_length + suffix_length + 1 > output_size) return 0;
    memcpy(output, input, prefix_length);
    memcpy(output + prefix_length, suffix, suffix_length + 1);
    return 1;
}

static int parse_options(int argc, char **argv, options_t *options,
                         char *default_output, size_t default_output_size)
{
    int index;
    int saw_S = 0;
    int saw_c = 0;
    int saw_E = 0;
    const char *suffix;

    memset(options, 0, sizeof(*options));
    options->mode = MODE_LINK;

    for (index = 1; index < argc; ++index) {
        const char *argument = argv[index];
        if (strcmp(argument, "-h") == 0 || strcmp(argument, "--help") == 0) {
            print_usage(stdout, argv[0]); exit(EXIT_SUCCESS);
        } else if (strcmp(argument, "--version") == 0) {
            printf("t32-cc %s\n", T32CC_VERSION); exit(EXIT_SUCCESS);
        } else if (strcmp(argument, "-v") == 0 || strcmp(argument, "--verbose") == 0) {
            options->verbose = 1;
        } else if (strcmp(argument, "-E") == 0) {
            saw_E = 1; options->mode = MODE_PREPROCESS;
        } else if (strcmp(argument, "-S") == 0) {
            saw_S = 1; options->mode = MODE_ASSEMBLY;
        } else if (strcmp(argument, "-c") == 0) {
            saw_c = 1; options->mode = MODE_OBJECT;
        } else if (strcmp(argument, "-I") == 0 || strcmp(argument, "-D") == 0 || strcmp(argument, "-U") == 0 ||
                   (argument[0] == '-' && (argument[1] == 'I' || argument[1] == 'D' || argument[1] == 'U') && argument[2])) {
            char kind = argument[1];
            const char *value = argument[2] ? argument + 2 : NULL;
            if (!value && ++index < argc) value = argv[index];
            if (!value || !*value) { fprintf(stderr, "t32-cc: missing argument for -%c\n", kind); return 0; }
            if (kind == 'I') {
                if (options->preprocessor.include_count == T32_PP_MAX_OPTIONS) return 0;
                options->preprocessor.include_dirs[options->preprocessor.include_count++] = value;
            } else if (kind == 'D') {
                if (options->preprocessor.define_count == T32_PP_MAX_OPTIONS) return 0;
                options->preprocessor.defines[options->preprocessor.define_count++] = value;
            } else {
                if (options->preprocessor.undefine_count == T32_PP_MAX_OPTIONS) return 0;
                options->preprocessor.undefines[options->preprocessor.undefine_count++] = value;
            }
        } else if (strcmp(argument, "--blackjack") == 0) {
            options->blackjack = 1;
        } else if (strcmp(argument, "-nostartfiles") == 0) {
            options->no_startfiles = 1;
        } else if (strcmp(argument, "-nodefaultlibs") == 0) {
            options->no_defaultlibs = 1;
        } else if (strcmp(argument, "-nostdlib") == 0) {
            options->no_startfiles = 1;
            options->no_defaultlibs = 1;
        } else if (strcmp(argument, "-o") == 0 || strcmp(argument, "--output") == 0) {
            if (++index >= argc) { fprintf(stderr, "t32-cc: missing argument for %s\n", argument); return 0; }
            options->output_path = argv[index];
        } else if (argument[0] == '-') {
            fprintf(stderr, "t32-cc: unknown option: %s\n", argument); return 0;
        } else if (options->input_path) {
            fprintf(stderr, "t32-cc: too many input files\n"); return 0;
        } else options->input_path = argument;
    }

    if ((saw_E && (saw_S || saw_c))) { fprintf(stderr, "t32-cc: -E cannot be combined with -S or -c\n"); return 0; }
    if (saw_S && saw_c) { fprintf(stderr, "t32-cc: -S and -c cannot be used together\n"); return 0; }
    if (!options->input_path) { fprintf(stderr, "t32-cc: an input C file is required\n"); return 0; }

    suffix = options->mode == MODE_PREPROCESS ? ".i" :
             options->mode == MODE_ASSEMBLY ? ".s" :
             options->mode == MODE_OBJECT ? ".o" : ".bin";
    if (!options->output_path) {
        if (!make_default_output_path(options->input_path, suffix, default_output, default_output_size)) {
            fprintf(stderr, "t32-cc: output path is too long\n"); return 0;
        }
        options->output_path = default_output;
    }
    return 1;
}

static int lexer_at_end(const lexer_t *lexer)
{
    return lexer->offset >= lexer->length;
}

static char lexer_peek(const lexer_t *lexer)
{
    if (lexer_at_end(lexer))
        return '\0';
    return lexer->source[lexer->offset];
}

static char lexer_peek_next(const lexer_t *lexer)
{
    if (lexer->offset + 1 >= lexer->length)
        return '\0';
    return lexer->source[lexer->offset + 1];
}

static char lexer_advance(lexer_t *lexer)
{
    char character;

    if (lexer_at_end(lexer))
        return '\0';

    character = lexer->source[lexer->offset++];
    if (character == '\n') {
        ++lexer->line;
        lexer->column = 1;
    } else {
        ++lexer->column;
    }

    return character;
}

static int lexer_skip_layout(lexer_t *lexer)
{
    for (;;) {
        char current = lexer_peek(lexer);
        char next = lexer_peek_next(lexer);

        if (isspace((unsigned char)current)) {
            lexer_advance(lexer);
            continue;
        }

        if (current == '/' && next == '/') {
            while (!lexer_at_end(lexer) && lexer_peek(lexer) != '\n')
                lexer_advance(lexer);
            continue;
        }

        if (current == '/' && next == '*') {
            int start_line = lexer->line;
            int start_column = lexer->column;

            lexer_advance(lexer);
            lexer_advance(lexer);

            while (!lexer_at_end(lexer)) {
                if (lexer_peek(lexer) == '*' && lexer_peek_next(lexer) == '/') {
                    lexer_advance(lexer);
                    lexer_advance(lexer);
                    break;
                }
                lexer_advance(lexer);
            }

            if (lexer_at_end(lexer) &&
                !(lexer->offset >= 2 &&
                  lexer->source[lexer->offset - 2] == '*' &&
                  lexer->source[lexer->offset - 1] == '/')) {
                fprintf(stderr,
                    "%s:%d:%d: error: unterminated block comment\n",
                    lexer->path,
                    start_line,
                    start_column);
                return 0;
            }
            continue;
        }

        return 1;
    }
}

static token_t make_token(
    token_kind_t kind,
    const char *start,
    size_t length,
    int line,
    int column)
{
    token_t token;

    memset(&token, 0, sizeof(token));
    token.kind = kind;
    token.start = start;
    token.length = length;
    token.line = line;
    token.column = column;
    return token;
}

static token_t lexer_next_token(lexer_t *lexer)
{
    const char *start;
    size_t start_offset;
    int start_line;
    int start_column;
    char character;

    if (!lexer_skip_layout(lexer))
        return make_token(TOK_INVALID, NULL, 0, lexer->line, lexer->column);

    if (lexer_at_end(lexer))
        return make_token(TOK_EOF, lexer->source + lexer->offset, 0,
                          lexer->line, lexer->column);

    start_offset = lexer->offset;
    start = lexer->source + start_offset;
    start_line = lexer->line;
    start_column = lexer->column;
    character = lexer_advance(lexer);

    if (isalpha((unsigned char)character) || character == '_') {
        while (isalnum((unsigned char)lexer_peek(lexer)) ||
               lexer_peek(lexer) == '_') {
            lexer_advance(lexer);
        }

        return make_token(
            TOK_IDENTIFIER,
            start,
            lexer->offset - start_offset,
            start_line,
            start_column);
    }

    if (isdigit((unsigned char)character)) {
        token_t token;
        char temporary[64];
        char *end = NULL;
        unsigned long value;
        size_t length;

        if (character == '0' &&
            (lexer_peek(lexer) == 'x' || lexer_peek(lexer) == 'X')) {
            lexer_advance(lexer);
            while (isxdigit((unsigned char)lexer_peek(lexer)))
                lexer_advance(lexer);
        } else {
            while (isdigit((unsigned char)lexer_peek(lexer)))
                lexer_advance(lexer);
        }

        length = lexer->offset - start_offset;
        token = make_token(TOK_INTEGER, start, length, start_line, start_column);

        if (length >= sizeof(temporary)) {
            token.kind = TOK_INVALID;
            return token;
        }

        memcpy(temporary, start, length);
        temporary[length] = '\0';

        errno = 0;
        value = strtoul(temporary, &end, 0);
        if (errno != 0 || !end || *end != '\0' || value > UINT32_MAX) {
            token.kind = TOK_INVALID;
            return token;
        }

        token.integer_value = (uint32_t)value;
        return token;
    }

    if (character == '"') {
        int escaped = 0;
        while (!lexer_at_end(lexer)) {
            char c = lexer_advance(lexer);
            if (!escaped && c == '"') {
                return make_token(
                    TOK_STRING,
                    start + 1,
                    (lexer->offset - start_offset) - 2,
                    start_line,
                    start_column);
            }
            if (!escaped && c == '\\')
                escaped = 1;
            else
                escaped = 0;
        }
        return make_token(TOK_INVALID, start,
                          lexer->offset - start_offset,
                          start_line, start_column);
    }

    switch (character) {
    case '(':
        return make_token(TOK_LPAREN, start, 1, start_line, start_column);
    case ')':
        return make_token(TOK_RPAREN, start, 1, start_line, start_column);
    case '{':
        return make_token(TOK_LBRACE, start, 1, start_line, start_column);
    case '}':
        return make_token(TOK_RBRACE, start, 1, start_line, start_column);
    case '[':
        return make_token(TOK_LBRACKET, start, 1, start_line, start_column);
    case ']':
        return make_token(TOK_RBRACKET, start, 1, start_line, start_column);
    case ';':
        return make_token(TOK_SEMICOLON, start, 1, start_line, start_column);
    case ',':
        return make_token(TOK_COMMA, start, 1, start_line, start_column);
    case '.':
        return make_token(TOK_DOT, start, 1, start_line, start_column);
    case '-':
        if (lexer_peek(lexer) == '>') {
            lexer_advance(lexer);
            return make_token(TOK_ARROW, start, 2, start_line, start_column);
        }
        return make_token(TOK_MINUS, start, 1, start_line, start_column);
    case '+':
        return make_token(TOK_PLUS, start, 1, start_line, start_column);
    case '*':
        return make_token(TOK_STAR, start, 1, start_line, start_column);
    case '&':
        return make_token(TOK_AMPERSAND, start, 1, start_line, start_column);
    case '/':
        return make_token(TOK_SLASH, start, 1, start_line, start_column);
    case '%':
        return make_token(TOK_PERCENT, start, 1, start_line, start_column);
    case '=':
        if (lexer_peek(lexer) == '=') {
            lexer_advance(lexer);
            return make_token(TOK_EQ, start, 2, start_line, start_column);
        }
        return make_token(TOK_ASSIGN, start, 1, start_line, start_column);
    case '!':
        if (lexer_peek(lexer) == '=') {
            lexer_advance(lexer);
            return make_token(TOK_NE, start, 2, start_line, start_column);
        }
        return make_token(TOK_INVALID, start, 1, start_line, start_column);
    case '<':
        if (lexer_peek(lexer) == '=') {
            lexer_advance(lexer);
            return make_token(TOK_LE, start, 2, start_line, start_column);
        }
        return make_token(TOK_LT, start, 1, start_line, start_column);
    case '>':
        if (lexer_peek(lexer) == '=') {
            lexer_advance(lexer);
            return make_token(TOK_GE, start, 2, start_line, start_column);
        }
        return make_token(TOK_GT, start, 1, start_line, start_column);
    default:
        return make_token(TOK_INVALID, start, 1, start_line, start_column);
    }
}

static const char *token_kind_name(token_kind_t kind)
{
    switch (kind) {
    case TOK_EOF: return "end of file";
    case TOK_IDENTIFIER: return "identifier";
    case TOK_INTEGER: return "integer literal";
    case TOK_STRING: return "string literal";
    case TOK_LPAREN: return "'('";
    case TOK_RPAREN: return "')'";
    case TOK_LBRACE: return "'{'";
    case TOK_RBRACE: return "'}'";
    case TOK_SEMICOLON: return "';'";
    case TOK_DOT: return "'.'";
    case TOK_ARROW: return "'->'";
    case TOK_MINUS: return "'-'";
    case TOK_PLUS: return "'+'";
    case TOK_STAR: return "'*'";
    case TOK_AMPERSAND: return "'&'";
    case TOK_SLASH: return "'/'";
    case TOK_PERCENT: return "'%'";
    case TOK_ASSIGN: return "'='";
    case TOK_EQ: return "'=='";
    case TOK_NE: return "'!='";
    case TOK_LT: return "'<'";
    case TOK_LE: return "'<='";
    case TOK_GT: return "'>'";
    case TOK_GE: return "'>='";
    default: return "invalid token";
    }
}

static int token_is_identifier(const token_t *token, const char *text)
{
    size_t length = strlen(text);

    return token->kind == TOK_IDENTIFIER &&
           token->length == length &&
           memcmp(token->start, text, length) == 0;
}

static void parser_error(parser_t *parser, const char *message)
{
    const token_t *token = &parser->current;

    if (parser->failed)
        return;

    {
        const char *path = parser->lexer.path;
        size_t line = (size_t)token->line;
        if (token->line > 0 &&
            (size_t)token->line <= parser->location_count) {
            const t32_pp_location_t *loc =
                &parser->locations[token->line - 1];
            path = loc->path;
            line = loc->line;
        }
        fprintf(stderr, "%s:%lu:%d: error: %s",
                path, (unsigned long)line, token->column, message);
    }

    if (token->kind == TOK_EOF) {
        fprintf(stderr, " at end of file\n");
    } else if (token->start && token->length > 0) {
        fprintf(stderr, " near '%.*s'\n", (int)token->length, token->start);
    } else {
        fputc('\n', stderr);
    }

    parser->failed = 1;
}

static void parser_advance(parser_t *parser)
{
    if (parser->failed)
        return;

    parser->current = lexer_next_token(&parser->lexer);
    if (parser->current.kind == TOK_INVALID)
        parser_error(parser, "invalid token");
}

static int parser_expect_kind(
    parser_t *parser,
    token_kind_t kind,
    const char *description)
{
    char message[160];

    if (parser->current.kind != kind) {
        snprintf(message, sizeof(message),
                 "expected %s, found %s",
                 description,
                 token_kind_name(parser->current.kind));
        parser_error(parser, message);
        return 0;
    }

    parser_advance(parser);
    return !parser->failed;
}

static int parser_expect_word(parser_t *parser, const char *word)
{
    char message[160];

    if (!token_is_identifier(&parser->current, word)) {
        snprintf(message, sizeof(message), "expected '%s'", word);
        parser_error(parser, message);
        return 0;
    }

    parser_advance(parser);
    return !parser->failed;
}

typedef enum {
    OPERAND_INTEGER = 0,
    OPERAND_LOCAL
} operand_kind_t;

typedef struct {
    operand_kind_t kind;
    uint32_t value;
} operand_t;

typedef enum {
    EXPR_OPERAND = 0,
    EXPR_BINARY,
    EXPR_CALL,
    EXPR_STRING,
    EXPR_ADDRESS_OF,
    EXPR_DEREF,
    EXPR_ARRAY_SUBSCRIPT,
    EXPR_STRUCT_MEMBER
} expression_kind_t;

#define MAX_EXPRESSION_NODES 64

typedef struct {
    expression_kind_t kind;
    operand_t operand;
    token_kind_t operator_kind;
    int left;
    int right;
    char call_name[64];
    int call_args[4];
    size_t call_arg_count;
    unsigned string_id;
    char string_value[160];
    int local_index;
    int child;
    int byte_access;
    unsigned pointer_scale;
    int array_local;
    uint32_t member_offset;
} expression_node_t;

typedef struct {
    expression_node_t nodes[MAX_EXPRESSION_NODES];
    size_t node_count;
    int root;
} expression_t;

typedef enum {
    STMT_ASSIGN = 0,
    STMT_IF,
    STMT_WHILE,
    STMT_FOR,
    STMT_BREAK,
    STMT_CONTINUE,
    STMT_RETURN,
    STMT_EXPR,
    STMT_STORE_INDIRECT,
    STMT_STORE_ARRAY,
    STMT_STORE_MEMBER
} statement_kind_t;

typedef struct {
    statement_kind_t kind;
    expression_t expression;   /* assignment RHS or loop/if condition */
    expression_t for_init;     /* STMT_FOR initializer RHS */
    expression_t for_update;   /* STMT_FOR update RHS */
    int target_local;          /* STMT_ASSIGN: local-symbol index */
    int pointer_local;         /* STMT_STORE_INDIRECT: pointer local */
    int array_local;           /* STMT_STORE_ARRAY: array local */
    expression_t array_index;  /* STMT_STORE_ARRAY: subscript */
    int member_local;          /* STMT_STORE_MEMBER: struct local */
    uint32_t member_offset;   /* STMT_STORE_MEMBER: member offset */
    int member_is_char;       /* STMT_STORE_MEMBER: byte member */
    int member_through_pointer; /* STMT_STORE_MEMBER: base is struct pointer */
    int for_init_local;        /* STMT_FOR initializer target */
    int for_update_local;      /* STMT_FOR update target */
    int then_first;            /* STMT_IF/STMT_WHILE/STMT_FOR body */
    int else_first;            /* STMT_IF: first statement in false arm, or -1 */
    int next;                  /* next statement in the same sequence, or -1 */
} statement_t;

typedef struct {
    char name[64];
    int has_initializer;
    int is_parameter;
    unsigned parameter_index;
    int is_pointer;
    int is_char;
    int is_array;
    uint32_t array_length;
    uint32_t offset;
    uint32_t storage_size;
    int is_struct;
    int struct_index;
    type_id canonical_type; /* C-01D: canonical type of this declaration */
    expression_t initializer;
} local_t;


static int token_matches_name(const token_t *token, const char *name);

#define MAX_STRUCTS 16
#define MAX_STRUCT_MEMBERS 32

typedef struct {
    char name[64];
    int is_char;
} struct_member_t;

typedef struct {
    char name[64];
    struct_member_t members[MAX_STRUCT_MEMBERS];
    size_t member_count;
} struct_def_t;

static struct_def_t struct_defs[MAX_STRUCTS];
static size_t struct_def_count = 0;

static int find_struct_by_name(const token_t *token)
{
    size_t i;
    for (i = 0; i < struct_def_count; ++i) {
        if (token_matches_name(token, struct_defs[i].name))
            return (int)i;
    }
    return -1;
}

typedef struct {
    char function_name[64];
    const type_table *types; /* borrowed from translation unit */
    int is_main;
    size_t parameter_count;
    local_t *locals;
    size_t local_count;
    size_t local_capacity;
    statement_t *statements;
    size_t statement_count;
    size_t statement_capacity;
    int first_statement;
    int has_explicit_return;
    expression_t return_expression;
    uint32_t frame_bytes;
} program_t;

/*
 * Resolve aggregate member information exclusively from canonical types.
 * The legacy AST keeps byte offsets for the backend, but no longer reads
 * the old struct member table when compiling expressions or stores.
 */
static int canonical_member_info(const program_t *program,
                                 const local_t *local,
                                 const token_t *member_token,
                                 uint32_t *offset, int *byte_access)
{
    type_id tag = local->canonical_type;
    size_t i;
    if (type_kind_of(program->types, tag) == TYPE_POINTER)
        tag = type_referent(program->types, tag);
    if (type_kind_of(program->types, tag) != TYPE_STRUCT)
        return 0;
    for (i = 0; i < type_member_count(program->types, tag); ++i) {
        const char *name = NULL;
        type_id member_type = TYPE_INVALID;
        size_t member_offset = 0;
        if (type_member(program->types, tag, i, &name,
                        &member_type, &member_offset) != TYPE_OK)
            return 0;
        if (token_matches_name(member_token, name)) {
            if (member_offset > UINT32_MAX)
                return 0;
            *offset = (uint32_t)member_offset;
            *byte_access = type_kind_of(program->types, member_type)
                == TYPE_CHAR;
            return 1;
        }
    }
    return 0;
}

typedef struct {
    char name[64];
    size_t parameter_count;
} external_t;

typedef struct {
    program_t *functions;
    size_t function_count;
    size_t function_capacity;
    external_t *externals;
    size_t external_count;
    size_t external_capacity;
    int main_index;
    type_table *types; /* owns canonical types for this translation unit */
    symbol_table *symbols; /* root and lexical declaration namespaces */
    type_id legacy_struct_types[MAX_STRUCTS];
} translation_unit_t;

static int grow_array(void **items, size_t *capacity, size_t count, size_t item_size)
{
    size_t new_capacity;
    void *new_items;

    if (count < *capacity)
        return 1;
    new_capacity = *capacity ? *capacity * 2u : 16u;
    if (new_capacity <= count)
        new_capacity = count + 1u;
    if (item_size != 0 && new_capacity > SIZE_MAX / item_size)
        return 0;
    new_items = realloc(*items, new_capacity * item_size);
    if (!new_items)
        return 0;
    *items = new_items;
    *capacity = new_capacity;
    return 1;
}

static void free_translation_unit(translation_unit_t *unit)
{
    size_t i;
    for (i = 0; i < unit->function_count; ++i) {
        free(unit->functions[i].locals);
        free(unit->functions[i].statements);
    }
    free(unit->functions);
    free(unit->externals);
    symbols_destroy(unit->symbols);
    type_table_destroy(unit->types);
    memset(unit, 0, sizeof(*unit));
    unit->main_index = -1;
}

static int copy_identifier(const token_t *token, char *buffer, size_t size)
{
    if (token->kind != TOK_IDENTIFIER || token->length + 1 > size)
        return 0;
    memcpy(buffer, token->start, token->length);
    buffer[token->length] = '\0';
    return 1;
}

static int token_matches_name(const token_t *token, const char *name)
{
    size_t length = strlen(name);
    return token->kind == TOK_IDENTIFIER &&
           token->length == length &&
           memcmp(token->start, name, length) == 0;
}

static int find_local(const program_t *program, const token_t *token)
{
    size_t index;

    for (index = 0; index < program->local_count; ++index) {
        if (token_matches_name(token, program->locals[index].name))
            return (int)index;
    }

    return -1;
}

static token_t parser_peek_token(const parser_t *parser)
{
    lexer_t copy = parser->lexer;
    return lexer_next_token(&copy);
}

static int parse_integer_literal(parser_t *parser, uint32_t *value_out)
{
    int negative = 0;
    uint32_t magnitude;

    if (parser->current.kind == TOK_MINUS) {
        negative = 1;
        parser_advance(parser);
    }

    if (parser->current.kind != TOK_INTEGER) {
        parser_error(parser, "expected integer literal");
        return 0;
    }

    magnitude = parser->current.integer_value;
    parser_advance(parser);

    if (negative) {
        if (magnitude > UINT32_C(2147483648)) {
            parser_error(parser, "negative integer literal is out of range");
            return 0;
        }
        *value_out = (uint32_t)(0u - magnitude);
    } else {
        *value_out = magnitude;
    }

    return 1;
}

static int parse_operand(
    parser_t *parser,
    const program_t *program,
    operand_t *operand)
{
    if (parser->current.kind == TOK_INTEGER ||
        parser->current.kind == TOK_MINUS) {
        operand->kind = OPERAND_INTEGER;
        return parse_integer_literal(parser, &operand->value);
    }

    if (parser->current.kind == TOK_IDENTIFIER) {
        int local_index = find_local(program, &parser->current);

        if (local_index < 0) {
            parser_error(parser, "use of undeclared local variable");
            return 0;
        }

        if (program->locals[local_index].is_struct &&
            !program->locals[local_index].is_pointer) {
            parser_error(parser, "struct object requires member access");
            return 0;
        }
        operand->kind = OPERAND_LOCAL;
        operand->value = (uint32_t)local_index;
        parser_advance(parser);
        return !parser->failed;
    }

    parser_error(parser, "expected integer literal or local variable");
    return 0;
}

static int expression_add_node(
    parser_t *parser,
    expression_t *expression,
    const expression_node_t *node)
{
    if (expression->node_count >= MAX_EXPRESSION_NODES) {
        parser_error(parser, "expression is too complex");
        return -1;
    }

    expression->nodes[expression->node_count] = *node;
    return (int)expression->node_count++;
}

static int parse_equality(
    parser_t *parser,
    const program_t *program,
    expression_t *expression);

static unsigned next_string_id = 0;

static int parse_primary(
    parser_t *parser,
    const program_t *program,
    expression_t *expression)
{
    expression_node_t node;
    memset(&node, 0, sizeof(node));

    if (parser->current.kind == TOK_LPAREN) {
        int root;
        parser_advance(parser);
        root = parse_equality(parser, program, expression);
        if (root < 0)
            return -1;
        if (!parser_expect_kind(parser, TOK_RPAREN, "')'"))
            return -1;
        return root;
    }

    if (parser->current.kind == TOK_STRING) {
        size_t i = 0;
        size_t o = 0;
        const token_t token = parser->current;

        node.kind = EXPR_STRING;
        node.string_id = next_string_id++;

        while (i < token.length) {
            unsigned char c = (unsigned char)token.start[i++];
            if (c == '\\' && i < token.length) {
                unsigned char e = (unsigned char)token.start[i++];
                if (e == 'n') c = '\n';
                else if (e == 'r') c = '\r';
                else if (e == 't') c = '\t';
                else if (e == '\\') c = '\\';
                else if (e == '"') c = '"';
                else {
                    parser_error(parser, "unsupported string escape");
                    return -1;
                }
            }
            if (o + 1 >= sizeof(node.string_value)) {
                parser_error(parser, "string literal is too long");
                return -1;
            }
            node.string_value[o++] = (char)c;
        }
        node.string_value[o] = '\0';
        parser_advance(parser);
        return expression_add_node(parser, expression, &node);
    }

    if (parser->current.kind == TOK_IDENTIFIER &&
        parser_peek_token(parser).kind == TOK_ARROW) {
        token_t pointer_name = parser->current;
        int local_index = find_local(program, &pointer_name);
        uint32_t member_offset;
        int member_is_char;

        if (local_index < 0 ||
            !program->locals[local_index].is_struct ||
            !program->locals[local_index].is_pointer) {
            parser_error(parser, "arrow requires a struct pointer local");
            return -1;
        }

        parser_advance(parser);
        parser_advance(parser); /* '->' */

        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "expected struct member name");
            return -1;
        }

        if (!canonical_member_info(program, &program->locals[local_index],
                                   &parser->current, &member_offset,
                                   &member_is_char)) {
            parser_error(parser, "unknown struct member");
            return -1;
        }

        memset(&node, 0, sizeof(node));
        node.kind = EXPR_STRUCT_MEMBER;
        node.local_index = local_index;
        node.member_offset = member_offset;
        node.byte_access = member_is_char;
        node.array_local = 1; /* Stage 24 marker: member base is pointer value. */
        parser_advance(parser);
        return expression_add_node(parser, expression, &node);
    }

    if (parser->current.kind == TOK_IDENTIFIER &&
        parser_peek_token(parser).kind == TOK_DOT) {
        token_t object_name = parser->current;
        int local_index = find_local(program, &object_name);
        uint32_t member_offset;
        int member_is_char;

        if (local_index < 0 ||
            !program->locals[local_index].is_struct ||
            program->locals[local_index].is_pointer) {
            parser_error(parser, "dot member access requires a struct object");
            return -1;
        }

        parser_advance(parser);
        parser_advance(parser); /* '.' */

        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "expected struct member name");
            return -1;
        }

        if (!canonical_member_info(program, &program->locals[local_index],
                                   &parser->current, &member_offset,
                                   &member_is_char)) {
            parser_error(parser, "unknown struct member");
            return -1;
        }

        memset(&node, 0, sizeof(node));
        node.kind = EXPR_STRUCT_MEMBER;
        node.local_index = local_index;
        node.member_offset = member_offset;
        node.byte_access = member_is_char;
        parser_advance(parser);
        return expression_add_node(parser, expression, &node);
    }

    if (parser->current.kind == TOK_IDENTIFIER &&
        parser_peek_token(parser).kind == TOK_LBRACKET) {
        token_t name = parser->current;
        int local_index = find_local(program, &name);
        int index_root;
        if (local_index < 0 || !program->locals[local_index].is_array) {
            parser_error(parser, "subscript requires an array local");
            return -1;
        }
        parser_advance(parser);
        parser_advance(parser); /* '[' */
        index_root = parse_equality(parser, program, expression);
        if (index_root < 0)
            return -1;
        if (!parser_expect_kind(parser, TOK_RBRACKET, "']'"))
            return -1;
        memset(&node, 0, sizeof(node));
        node.kind = EXPR_ARRAY_SUBSCRIPT;
        node.array_local = local_index;
        node.child = index_root;
        node.byte_access = program->locals[local_index].is_char;
        return expression_add_node(parser, expression, &node);
    }

    if (parser->current.kind == TOK_IDENTIFIER &&
        parser_peek_token(parser).kind == TOK_LPAREN) {
        token_t name = parser->current;
        size_t arg_count = 0;

        node.kind = EXPR_CALL;
        if (!copy_identifier(&name, node.call_name, sizeof(node.call_name))) {
            parser_error(parser, "function name is too long");
            return -1;
        }

        parser_advance(parser);
        if (!parser_expect_kind(parser, TOK_LPAREN, "'('"))
            return -1;

        if (parser->current.kind != TOK_RPAREN) {
            for (;;) {
                int arg_root;
                if (arg_count >= 4) {
                    parser_error(parser, "Stage 17 supports at most four function arguments");
                    return -1;
                }
                arg_root = parse_equality(parser, program, expression);
                if (arg_root < 0)
                    return -1;
                node.call_args[arg_count++] = arg_root;
                if (parser->current.kind != TOK_COMMA)
                    break;
                parser_advance(parser);
            }
        }

        if (!parser_expect_kind(parser, TOK_RPAREN, "')'"))
            return -1;
        node.call_arg_count = arg_count;
        return expression_add_node(parser, expression, &node);
    }

    node.kind = EXPR_OPERAND;
    if (!parse_operand(parser, program, &node.operand))
        return -1;
    return expression_add_node(parser, expression, &node);
}

static int parse_unary(
    parser_t *parser,
    const program_t *program,
    expression_t *expression)
{
    expression_node_t node;

    if (parser->current.kind == TOK_AMPERSAND) {
        int local_index;
        parser_advance(parser);
        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "address-of currently requires a local variable");
            return -1;
        }
        local_index = find_local(program, &parser->current);
        if (local_index < 0) {
            parser_error(parser, "address-of undeclared local variable");
            return -1;
        }
        memset(&node, 0, sizeof(node));
        node.kind = EXPR_ADDRESS_OF;
        node.local_index = local_index;
        parser_advance(parser);
        return expression_add_node(parser, expression, &node);
    }

    if (parser->current.kind == TOK_STAR) {
        int child;
        token_t pointer_name;
        int local_index;

        parser_advance(parser);
        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "dereference currently requires a pointer local");
            return -1;
        }
        pointer_name = parser->current;
        local_index = find_local(program, &pointer_name);
        if (local_index < 0 || !program->locals[local_index].is_pointer) {
            parser_error(parser, "dereference requires a pointer local");
            return -1;
        }
        child = parse_primary(parser, program, expression);
        if (child < 0)
            return -1;
        memset(&node, 0, sizeof(node));
        node.kind = EXPR_DEREF;
        node.child = child;
        node.byte_access = program->locals[local_index].is_char;
        return expression_add_node(parser, expression, &node);
    }

    return parse_primary(parser, program, expression);
}

typedef enum {
    EXPR_TYPE_INT = 0,
    EXPR_TYPE_CHAR,
    EXPR_TYPE_INT_PTR,
    EXPR_TYPE_CHAR_PTR
} expression_type_t;

static int expression_type_is_pointer(expression_type_t type)
{
    return type == EXPR_TYPE_INT_PTR || type == EXPR_TYPE_CHAR_PTR;
}

/*
 * C-01D: interpret local types through the canonical type graph.
 * Arrays decay to pointers in value expressions; a struct pointer
 * remains represented as a word pointer in the current backend.
 */
static type_kind local_base_kind(const program_t *program,
                                 const local_t *local)
{
    type_id id = local->canonical_type;
    type_kind kind = type_kind_of(program->types, id);
    if (kind == TYPE_POINTER)
        id = type_referent(program->types, id);
    else if (kind == TYPE_ARRAY)
        id = type_element(program->types, id);
    return type_kind_of(program->types, id);
}

static int local_is_pointer_or_array(const program_t *program,
                                     const local_t *local)
{
    type_kind kind = type_kind_of(program->types, local->canonical_type);
    return kind == TYPE_POINTER || kind == TYPE_ARRAY;
}

static expression_type_t expression_node_type(
    const program_t *program,
    const expression_t *expression,
    int node_index)
{
    const expression_node_t *node;

    if (node_index < 0 || (size_t)node_index >= expression->node_count)
        return EXPR_TYPE_INT;

    node = &expression->nodes[node_index];

    if (node->kind == EXPR_STRING)
        return EXPR_TYPE_CHAR_PTR;

    if (node->kind == EXPR_ADDRESS_OF) {
        const local_t *local = &program->locals[node->local_index];
        return local_base_kind(program, local) == TYPE_CHAR
            ? EXPR_TYPE_CHAR_PTR : EXPR_TYPE_INT_PTR;
    }

    if (node->kind == EXPR_DEREF || node->kind == EXPR_ARRAY_SUBSCRIPT ||
        node->kind == EXPR_STRUCT_MEMBER)
        return node->byte_access ? EXPR_TYPE_CHAR : EXPR_TYPE_INT;

    if (node->kind == EXPR_OPERAND) {
        if (node->operand.kind == OPERAND_LOCAL) {
            const local_t *local =
                &program->locals[node->operand.value];
            if (local_is_pointer_or_array(program, local))
                return local_base_kind(program, local) == TYPE_CHAR
                    ? EXPR_TYPE_CHAR_PTR : EXPR_TYPE_INT_PTR;
            return local_base_kind(program, local) == TYPE_CHAR
                ? EXPR_TYPE_CHAR : EXPR_TYPE_INT;
        }
        return EXPR_TYPE_INT;
    }

    if (node->kind == EXPR_BINARY && node->pointer_scale != 0u)
        return expression_node_type(program, expression, node->left);

    return EXPR_TYPE_INT;
}

static int parse_multiplicative(
    parser_t *parser,
    const program_t *program,
    expression_t *expression)
{
    int left = parse_unary(parser, program, expression);

    if (left < 0)
        return -1;

    while (parser->current.kind == TOK_STAR ||
           parser->current.kind == TOK_SLASH ||
           parser->current.kind == TOK_PERCENT) {
        token_kind_t operator_kind = parser->current.kind;
        expression_node_t node;
        int right;

        parser_advance(parser);
        right = parse_unary(parser, program, expression);
        if (right < 0)
            return -1;

        memset(&node, 0, sizeof(node));
        node.kind = EXPR_BINARY;
        node.operator_kind = operator_kind;
        node.left = left;
        node.right = right;
        left = expression_add_node(parser, expression, &node);
        if (left < 0)
            return -1;
    }

    return left;
}

static int parse_additive(
    parser_t *parser,
    const program_t *program,
    expression_t *expression)
{
    int left = parse_multiplicative(parser, program, expression);

    if (left < 0)
        return -1;

    while (parser->current.kind == TOK_PLUS ||
           parser->current.kind == TOK_MINUS) {
        token_kind_t operator_kind = parser->current.kind;
        expression_node_t node;
        expression_type_t left_type;
        expression_type_t right_type;
        int right;

        parser_advance(parser);
        right = parse_multiplicative(parser, program, expression);
        if (right < 0)
            return -1;

        left_type = expression_node_type(program, expression, left);
        right_type = expression_node_type(program, expression, right);

        memset(&node, 0, sizeof(node));
        node.kind = EXPR_BINARY;
        node.operator_kind = operator_kind;
        node.left = left;
        node.right = right;

        if (expression_type_is_pointer(left_type)) {
            if (expression_type_is_pointer(right_type)) {
                parser_error(parser,
                    "Stage 24 does not yet support pointer-to-pointer arithmetic");
                return -1;
            }
            node.pointer_scale =
                left_type == EXPR_TYPE_INT_PTR ? 4u : 1u;
        } else if (expression_type_is_pointer(right_type)) {
            parser_error(parser,
                "Stage 24 pointer arithmetic requires the pointer on the left");
            return -1;
        }

        left = expression_add_node(parser, expression, &node);
        if (left < 0)
            return -1;
    }

    return left;
}

static int parse_relational(
    parser_t *parser,
    const program_t *program,
    expression_t *expression)
{
    int left = parse_additive(parser, program, expression);

    if (left < 0)
        return -1;

    while (parser->current.kind == TOK_LT ||
           parser->current.kind == TOK_LE ||
           parser->current.kind == TOK_GT ||
           parser->current.kind == TOK_GE) {
        token_kind_t operator_kind = parser->current.kind;
        expression_node_t node;
        int right;

        parser_advance(parser);
        right = parse_additive(parser, program, expression);
        if (right < 0)
            return -1;

        memset(&node, 0, sizeof(node));
        node.kind = EXPR_BINARY;
        node.operator_kind = operator_kind;
        node.left = left;
        node.right = right;
        left = expression_add_node(parser, expression, &node);
        if (left < 0)
            return -1;
    }

    return left;
}

static int parse_equality(
    parser_t *parser,
    const program_t *program,
    expression_t *expression)
{
    int left = parse_relational(parser, program, expression);

    if (left < 0)
        return -1;

    while (parser->current.kind == TOK_EQ ||
           parser->current.kind == TOK_NE) {
        token_kind_t operator_kind = parser->current.kind;
        expression_node_t node;
        int right;

        parser_advance(parser);
        right = parse_relational(parser, program, expression);
        if (right < 0)
            return -1;

        memset(&node, 0, sizeof(node));
        node.kind = EXPR_BINARY;
        node.operator_kind = operator_kind;
        node.left = left;
        node.right = right;
        left = expression_add_node(parser, expression, &node);
        if (left < 0)
            return -1;
    }

    return left;
}

static int parse_expression(
    parser_t *parser,
    const program_t *program,
    expression_t *expression)
{
    memset(expression, 0, sizeof(*expression));
    expression->root = parse_equality(parser, program, expression);
    return expression->root >= 0 && !parser->failed;
}

static int statement_add(program_t *program, const statement_t *statement)
{
    if (!grow_array((void **)&program->statements, &program->statement_capacity,
                    program->statement_count, sizeof(*program->statements)))
        return -1;

    program->statements[program->statement_count] = *statement;
    return (int)program->statement_count++;
}

static int parse_statement(
    parser_t *parser,
    program_t *program,
    int *statement_index_out);

static int parse_statement_sequence(
    parser_t *parser,
    program_t *program,
    int stop_at_rbrace,
    int *first_out)
{
    int first = -1;
    int last = -1;

    while (!parser->failed) {
        int current;

        if (stop_at_rbrace && parser->current.kind == TOK_RBRACE)
            break;

        if (!stop_at_rbrace &&
            (token_is_identifier(&parser->current, "return") ||
             parser->current.kind == TOK_RBRACE))
            break;

        if (parser->current.kind == TOK_EOF) {
            parser_error(parser,
                stop_at_rbrace ? "expected '}'" : "expected return statement or '}'");
            return 0;
        }

        if (!parse_statement(parser, program, &current))
            return 0;

        if (first < 0)
            first = current;
        if (last >= 0)
            program->statements[last].next = current;
        last = current;
    }

    *first_out = first;
    return !parser->failed;
}

static int parse_statement_or_block(
    parser_t *parser,
    program_t *program,
    int *first_out)
{
    if (parser->current.kind == TOK_LBRACE) {
        parser_advance(parser);

        if (!parse_statement_sequence(parser, program, 1, first_out))
            return 0;

        if (!parser_expect_kind(parser, TOK_RBRACE, "'}'"))
            return 0;

        return 1;
    }

    return parse_statement(parser, program, first_out);
}

static int parse_assignment_clause(
    parser_t *parser,
    program_t *program,
    int *target_local_out,
    expression_t *expression_out)
{
    int local_index;

    if (parser->current.kind != TOK_IDENTIFIER) {
        parser_error(parser, "expected local variable assignment");
        return 0;
    }

    local_index = find_local(program, &parser->current);
    if (local_index < 0) {
        parser_error(parser, "assignment to undeclared local variable");
        return 0;
    }

    parser_advance(parser);
    if (!parser_expect_kind(parser, TOK_ASSIGN, "'='"))
        return 0;
    if (!parse_expression(parser, program, expression_out))
        return 0;

    *target_local_out = local_index;
    return 1;
}

static int parse_statement(
    parser_t *parser,
    program_t *program,
    int *statement_index_out)
{
    statement_t statement;
    int index;

    memset(&statement, 0, sizeof(statement));
    statement.target_local = -1;
    statement.pointer_local = -1;
    statement.array_local = -1;
    statement.member_local = -1;
    statement.for_init_local = -1;
    statement.for_update_local = -1;
    statement.then_first = -1;
    statement.else_first = -1;
    statement.next = -1;

    if (token_is_identifier(&parser->current, "break")) {
        if (parser->loop_depth <= 0) {
            parser_error(parser, "break statement is not inside a loop");
            return 0;
        }
        statement.kind = STMT_BREAK;
        parser_advance(parser);
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;
        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }
        *statement_index_out = index;
        return 1;
    }

    if (token_is_identifier(&parser->current, "continue")) {
        if (parser->loop_depth <= 0) {
            parser_error(parser, "continue statement is not inside a loop");
            return 0;
        }
        statement.kind = STMT_CONTINUE;
        parser_advance(parser);
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;
        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }
        *statement_index_out = index;
        return 1;
    }

    if (token_is_identifier(&parser->current, "for")) {
        statement.kind = STMT_FOR;
        parser_advance(parser);

        if (!parser_expect_kind(parser, TOK_LPAREN, "'('"))
            return 0;
        if (!parse_assignment_clause(
                parser, program,
                &statement.for_init_local,
                &statement.for_init))
            return 0;
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;
        if (!parse_assignment_clause(
                parser, program,
                &statement.for_update_local,
                &statement.for_update))
            return 0;
        if (!parser_expect_kind(parser, TOK_RPAREN, "')'"))
            return 0;

        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }

        {
            int then_first;
            parser->loop_depth++;
            if (!parse_statement_or_block(parser, program, &then_first)) {
                parser->loop_depth--;
                return 0;
            }
            parser->loop_depth--;
            program->statements[index].then_first = then_first;
        }

        *statement_index_out = index;
        return 1;
    }

    if (token_is_identifier(&parser->current, "while")) {
        statement.kind = STMT_WHILE;
        parser_advance(parser);

        if (!parser_expect_kind(parser, TOK_LPAREN, "'('"))
            return 0;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
        if (!parser_expect_kind(parser, TOK_RPAREN, "')'"))
            return 0;

        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }

        {
            int then_first;
            parser->loop_depth++;
            if (!parse_statement_or_block(parser, program, &then_first)) {
                parser->loop_depth--;
                return 0;
            }
            parser->loop_depth--;
            program->statements[index].then_first = then_first;
        }

        *statement_index_out = index;
        return 1;
    }

    if (token_is_identifier(&parser->current, "if")) {
        statement.kind = STMT_IF;
        parser_advance(parser);

        if (!parser_expect_kind(parser, TOK_LPAREN, "'('"))
            return 0;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
        if (!parser_expect_kind(parser, TOK_RPAREN, "')'"))
            return 0;

        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }

        {
            int then_first;
            if (!parse_statement_or_block(parser, program, &then_first))
                return 0;
            program->statements[index].then_first = then_first;
        }

        if (token_is_identifier(&parser->current, "else")) {
            int else_first;
            parser_advance(parser);
            if (!parse_statement_or_block(parser, program, &else_first))
                return 0;
            program->statements[index].else_first = else_first;
        }

        *statement_index_out = index;
        return 1;
    }

    if (token_is_identifier(&parser->current, "int") ||
        token_is_identifier(&parser->current, "char")) {
        parser_error(parser,
            "Stage 24 requires local declarations before executable statements");
        return 0;
    }

    if (token_is_identifier(&parser->current, "return")) {
        statement.kind = STMT_RETURN;
        parser_advance(parser);
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;

        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }

        *statement_index_out = index;
        return 1;
    }

    if (parser->current.kind != TOK_IDENTIFIER &&
        parser->current.kind != TOK_INTEGER &&
        parser->current.kind != TOK_STRING &&
        parser->current.kind != TOK_LPAREN &&
        parser->current.kind != TOK_MINUS &&
        parser->current.kind != TOK_STAR &&
        parser->current.kind != TOK_AMPERSAND) {
        parser_error(parser,
            "expected expression, assignment, if, while, for, break, continue, or return statement");
        return 0;
    }

    /* Store through a pointer local: *p = expression; */
    if (parser->current.kind == TOK_STAR) {
        token_t pointer_name;
        int pointer_local;
        parser_advance(parser);
        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "indirect assignment requires a pointer local");
            return 0;
        }
        pointer_name = parser->current;
        pointer_local = find_local(program, &pointer_name);
        if (pointer_local < 0 || !program->locals[pointer_local].is_pointer) {
            parser_error(parser, "indirect assignment requires a pointer local");
            return 0;
        }
        statement.kind = STMT_STORE_INDIRECT;
        statement.pointer_local = pointer_local;
        parser_advance(parser);
        if (!parser_expect_kind(parser, TOK_ASSIGN, "'='"))
            return 0;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;

        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;
        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }
        *statement_index_out = index;
        return 1;
    }

    /* Struct-pointer member assignment: pointer->member = expression; */
    if (parser->current.kind == TOK_IDENTIFIER &&
        parser_peek_token(parser).kind == TOK_ARROW) {
        token_t pointer_name = parser->current;
        int local_index = find_local(program, &pointer_name);
        uint32_t member_offset;
        int member_is_char;

        if (local_index < 0 ||
            !program->locals[local_index].is_struct ||
            !program->locals[local_index].is_pointer) {
            parser_error(parser, "arrow assignment requires a struct pointer local");
            return 0;
        }

        statement.kind = STMT_STORE_MEMBER;
        statement.member_local = local_index;
        statement.member_through_pointer = 1;
        parser_advance(parser);
        parser_advance(parser); /* '->' */

        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "expected struct member name");
            return 0;
        }

        if (!canonical_member_info(program, &program->locals[local_index],
                                   &parser->current, &member_offset,
                                   &member_is_char)) {
            parser_error(parser, "unknown struct member");
            return 0;
        }
        statement.member_offset = member_offset;
        statement.member_is_char = member_is_char;
        parser_advance(parser);

        if (!parser_expect_kind(parser, TOK_ASSIGN, "'='"))
            return 0;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;

        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }
        *statement_index_out = index;
        return 1;
    }

    /* Struct member assignment: object.member = expression; */
    if (parser->current.kind == TOK_IDENTIFIER &&
        parser_peek_token(parser).kind == TOK_DOT) {
        token_t object_name = parser->current;
        int local_index = find_local(program, &object_name);
        uint32_t member_offset;
        int member_is_char;

        if (local_index < 0 ||
            !program->locals[local_index].is_struct ||
            program->locals[local_index].is_pointer) {
            parser_error(parser, "dot member assignment requires a struct object");
            return 0;
        }

        statement.kind = STMT_STORE_MEMBER;
        statement.member_local = local_index;
        parser_advance(parser);
        parser_advance(parser); /* '.' */

        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "expected struct member name");
            return 0;
        }

        if (!canonical_member_info(program, &program->locals[local_index],
                                   &parser->current, &member_offset,
                                   &member_is_char)) {
            parser_error(parser, "unknown struct member");
            return 0;
        }
        statement.member_offset = member_offset;
        statement.member_is_char = member_is_char;
        parser_advance(parser);

        if (!parser_expect_kind(parser, TOK_ASSIGN, "'='"))
            return 0;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;

        index = statement_add(program, &statement);
        if (index < 0) {
            parser_error(parser, "too many statements");
            return 0;
        }
        *statement_index_out = index;
        return 1;
    }

    /* Array element assignment: a[index] = expression; */
    if (parser->current.kind == TOK_IDENTIFIER &&
        parser_peek_token(parser).kind == TOK_LBRACKET) {
        token_t array_name = parser->current;
        int array_local = find_local(program, &array_name);
        if (array_local < 0 || !program->locals[array_local].is_array) {
            parser_error(parser, "subscript assignment requires an array local");
            return 0;
        }
        statement.kind = STMT_STORE_ARRAY;
        statement.array_local = array_local;
        parser_advance(parser);
        parser_advance(parser); /* '[' */
        if (!parse_expression(parser, program, &statement.array_index))
            return 0;
        if (!parser_expect_kind(parser, TOK_RBRACKET, "']'"))
            return 0;
        if (!parser_expect_kind(parser, TOK_ASSIGN, "'='"))
            return 0;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;
        index = statement_add(program, &statement);
        if (index < 0) { parser_error(parser, "too many statements"); return 0; }
        *statement_index_out = index;
        return 1;
    }

    /*
     * An identifier followed by '=' is an assignment statement. Everything
     * else that can begin an expression is parsed as an expression statement;
     * its computed value is deliberately discarded.
     */
    if (parser->current.kind == TOK_IDENTIFIER &&
        parser_peek_token(parser).kind == TOK_ASSIGN) {
        statement.target_local = find_local(program, &parser->current);
        if (statement.target_local < 0) {
            parser_error(parser, "assignment to undeclared local variable");
            return 0;
        }
        if (program->locals[statement.target_local].is_array) {
            parser_error(parser, "array objects are not assignable");
            return 0;
        }
        if (program->locals[statement.target_local].is_struct &&
            !program->locals[statement.target_local].is_pointer) {
            parser_error(parser, "Stage 24 does not yet support whole-struct assignment");
            return 0;
        }

        statement.kind = STMT_ASSIGN;
        parser_advance(parser);

        if (!parser_expect_kind(parser, TOK_ASSIGN, "'='"))
            return 0;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
    } else {
        statement.kind = STMT_EXPR;
        if (!parse_expression(parser, program, &statement.expression))
            return 0;
    }

    if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
        return 0;

    index = statement_add(program, &statement);
    if (index < 0) {
        parser_error(parser, "too many statements");
        return 0;
    }

    *statement_index_out = index;
    return 1;
}


static int find_external(const translation_unit_t *unit, const char *name)
{
    size_t i;
    for (i = 0; i < unit->external_count; ++i) {
        if (strcmp(unit->externals[i].name, name) == 0)
            return (int)i;
    }
    return -1;
}

static int find_function(const translation_unit_t *unit, const char *name)
{
    size_t i;
    for (i = 0; i < unit->function_count; ++i) {
        if (strcmp(unit->functions[i].function_name, name) == 0)
            return (int)i;
    }
    return -1;
}

static int expression_validate_calls(
    parser_t *parser,
    const translation_unit_t *unit,
    const expression_t *expression)
{
    size_t i;
    for (i = 0; i < expression->node_count; ++i) {
        const expression_node_t *node = &expression->nodes[i];
        int function_index;
        if (node->kind != EXPR_CALL)
            continue;
function_index = find_function(unit, node->call_name);
        if (function_index < 0) {
            int external_index = find_external(unit, node->call_name);
            if (external_index < 0) {
                parser_error(parser, "call to undefined function");
                return 0;
            }
            if (unit->externals[external_index].parameter_count !=
                node->call_arg_count) {
                parser_error(parser, "function argument count mismatch");
                return 0;
            }
            continue;
        }
        if (unit->functions[function_index].parameter_count != node->call_arg_count) {
            parser_error(parser, "function argument count mismatch");
            return 0;
        }
    }
    return 1;
}

static int validate_program_calls(
    parser_t *parser,
    const translation_unit_t *unit,
    const program_t *program)
{
    size_t i;
    for (i = program->parameter_count; i < program->local_count; ++i) {
        if (program->locals[i].has_initializer &&
            !expression_validate_calls(parser, unit, &program->locals[i].initializer))
            return 0;
    }
    for (i = 0; i < program->statement_count; ++i) {
        const statement_t *st = &program->statements[i];
        if ((st->kind == STMT_ASSIGN || st->kind == STMT_EXPR) &&
            !expression_validate_calls(parser, unit, &st->expression)) return 0;
        if ((st->kind == STMT_IF || st->kind == STMT_WHILE) &&
            !expression_validate_calls(parser, unit, &st->expression)) return 0;
        if (st->kind == STMT_FOR) {
            if (!expression_validate_calls(parser, unit, &st->for_init)) return 0;
            if (!expression_validate_calls(parser, unit, &st->expression)) return 0;
            if (!expression_validate_calls(parser, unit, &st->for_update)) return 0;
        }
        if (st->kind == STMT_RETURN &&
            !expression_validate_calls(parser, unit, &st->expression))
            return 0;
    }
    if (program->has_explicit_return &&
        !expression_validate_calls(parser, unit, &program->return_expression))
        return 0;
    return 1;
}

static int parse_external_declaration(
    parser_t *parser,
    translation_unit_t *unit)
{
    external_t declaration;
    token_t name;
    size_t parameter_count = 0;

    memset(&declaration, 0, sizeof(declaration));

    if (!parser_expect_word(parser, "extern"))
        return 0;
    if (!parser_expect_word(parser, "int"))
        return 0;

    if (parser->current.kind != TOK_IDENTIFIER) {
        parser_error(parser, "expected external function name");
        return 0;
    }
    name = parser->current;
    if (!copy_identifier(&name, declaration.name, sizeof(declaration.name))) {
        parser_error(parser, "external function name is too long");
        return 0;
    }
    parser_advance(parser);

    if (!parser_expect_kind(parser, TOK_LPAREN, "'('"))
        return 0;

    if (token_is_identifier(&parser->current, "void")) {
        parser_advance(parser);
    } else if (parser->current.kind != TOK_RPAREN) {
        for (;;) {
            if (parameter_count >= 4) {
                parser_error(parser,
                    "Stage 24 supports at most four external parameters");
                return 0;
            }
            if (!token_is_identifier(&parser->current, "int") &&
                !token_is_identifier(&parser->current, "char")) {
                parser_error(parser, "expected external parameter type");
                return 0;
            }
            parser_advance(parser);
            if (parser->current.kind == TOK_STAR)
                parser_advance(parser);
            if (parser->current.kind != TOK_IDENTIFIER) {
                parser_error(parser, "expected external parameter name");
                return 0;
            }
            parser_advance(parser);
            parameter_count++;
            if (parser->current.kind != TOK_COMMA)
                break;
            parser_advance(parser);
        }
    }

    if (!parser_expect_kind(parser, TOK_RPAREN, "')'"))
        return 0;
    if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
        return 0;

    declaration.parameter_count = parameter_count;

    if (find_external(unit, declaration.name) >= 0) {
        parser_error(parser, "duplicate external declaration");
        return 0;
    }
    if (!grow_array((void **)&unit->externals, &unit->external_capacity,
                    unit->external_count, sizeof(*unit->externals))) {
        parser_error(parser, "out of memory while adding external declaration");
        return 0;
    }

    unit->externals[unit->external_count++] = declaration;
    return 1;
}

static int parse_struct_definition(parser_t *parser, translation_unit_t *unit)
{
    struct_def_t *def;
    token_t name;
    if (!parser_expect_word(parser, "struct"))
        return 0;
    if (parser->current.kind != TOK_IDENTIFIER) {
        parser_error(parser, "expected struct name");
        return 0;
    }
    if (struct_def_count >= MAX_STRUCTS) {
        parser_error(parser, "too many struct definitions");
        return 0;
    }

    name = parser->current;
    {
        size_t i;
        for (i = 0; i < struct_def_count; ++i) {
            if (token_matches_name(&name, struct_defs[i].name)) {
                parser_error(parser, "duplicate struct definition");
                return 0;
            }
        }
    }

    def = &struct_defs[struct_def_count];
    memset(def, 0, sizeof(*def));
    if (!copy_identifier(&name, def->name, sizeof(def->name))) {
        parser_error(parser, "struct name is too long");
        return 0;
    }
    parser_advance(parser);

    if (!parser_expect_kind(parser, TOK_LBRACE, "'{'"))
        return 0;

    while (parser->current.kind != TOK_RBRACE) {
        struct_member_t *member;
        token_t member_name;
        int is_char;
        size_t i;

        if (!token_is_identifier(&parser->current, "int") &&
            !token_is_identifier(&parser->current, "char")) {
            parser_error(parser, "Stage 24 struct members must be int or char");
            return 0;
        }

        is_char = token_is_identifier(&parser->current, "char");
        parser_advance(parser);

        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "expected struct member name");
            return 0;
        }
        if (def->member_count >= MAX_STRUCT_MEMBERS) {
            parser_error(parser, "too many struct members");
            return 0;
        }

        member_name = parser->current;
        for (i = 0; i < def->member_count; ++i) {
            if (token_matches_name(&member_name, def->members[i].name)) {
                parser_error(parser, "duplicate struct member");
                return 0;
            }
        }

        member = &def->members[def->member_count];
        memset(member, 0, sizeof(*member));
        if (!copy_identifier(&member_name, member->name, sizeof(member->name))) {
            parser_error(parser, "struct member name is too long");
            return 0;
        }

        member->is_char = is_char;
        /* Canonical type layout assigns member sizes and offsets below. */

        def->member_count++;
        parser_advance(parser);
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
            return 0;
    }

    if (def->member_count == 0u) {
        parser_error(parser, "empty structs are not supported");
        return 0;
    }

    parser_advance(parser); /* '}' */
    if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'"))
        return 0;

    {
        type_id tag = type_tag(unit->types, TYPE_STRUCT, def->name);
        const char *names[MAX_STRUCT_MEMBERS];
        type_id members[MAX_STRUCT_MEMBERS];
        size_t j;
        if (!tag || symbols_bind_tag(unit->symbols, def->name,
                                     TYPE_STRUCT, tag) != SYMBOL_OK) {
            parser_error(parser, "cannot register canonical struct tag");
            return 0;
        }
        for (j = 0; j < def->member_count; ++j) {
            names[j] = def->members[j].name;
            members[j] = type_builtin(unit->types,
                         def->members[j].is_char ? TYPE_CHAR : TYPE_INT);
        }
        if (type_define_tag(unit->types, tag, names, members,
                            def->member_count) != TYPE_OK) {
            parser_error(parser, "cannot construct canonical struct layout");
            return 0;
        }
        {
            size_t canonical_size = 0;
            if (type_layout(unit->types, tag, &canonical_size,
                            NULL) != TYPE_OK ||
                canonical_size > UINT32_MAX) {
                parser_error(parser, "invalid canonical struct layout");
                return 0;
            }
        }
        unit->legacy_struct_types[struct_def_count] = tag;
    }
    struct_def_count++;
    return 1;
}

/*
 * C-01D bridge: feed the existing lexer into the canonical declarator
 * parser for function signatures in the legacy int-only subset.
 * The original parser still owns the AST and code generation.  Unsupported
 * signatures remain on the legacy path until the front end is migrated.
 */
static int validate_canonical_function_signature(parser_t *parser)
{
    lexer_t lookahead = parser->lexer;
    token_t token = parser->current;
    decl_token tokens[64];
    char spelling[64][128];
    size_t count = 0;
    int parens = 0;
    int supported = 1;
    type_table *types;
    symbol_table *symbols;
    decl_result result;
    decl_status status;

    while (token.kind != TOK_EOF && count < 63) {
        decl_token *out = &tokens[count];
        memset(out, 0, sizeof(*out));
        switch (token.kind) {
        case TOK_IDENTIFIER:
            if (token_is_identifier(&token, "struct")) return 1;
            if (token.length >= sizeof(spelling[0])) return 1;
            memcpy(spelling[count], token.start, token.length);
            spelling[count][token.length] = '\0';
            out->kind = DECL_IDENTIFIER;
            out->text = spelling[count];
            break;
        case TOK_STAR: out->kind = DECL_STAR; break;
        case TOK_LPAREN: out->kind = DECL_LPAREN; ++parens; break;
        case TOK_RPAREN: out->kind = DECL_RPAREN; --parens; break;
        case TOK_COMMA: out->kind = DECL_COMMA; break;
        default: supported = 0; break;
        }
        if (!supported) break;
        ++count;
        if (token.kind == TOK_RPAREN && parens == 0) break;
        token = lexer_next_token(&lookahead);
    }
    if (!supported || count == 63 || parens != 0 ||
        token.kind != TOK_RPAREN) return 1;
    types = type_table_create();
    symbols = symbols_create();
    if (!types || !symbols) {
        type_table_destroy(types);
        symbols_destroy(symbols);
        parser_error(parser, "out of memory validating function declarator");
        return 0;
    }
    status = decl_parse(types, symbols, tokens, count, &result);
    if (status != DECL_OK ||
        type_kind_of(types, result.type) != TYPE_FUNCTION) {
        parser_error(parser, "invalid function declarator");
    }
    symbols_destroy(symbols);
    type_table_destroy(types);
    return !parser->failed;
}

/*
 * Mirror legacy declarations into the translation-unit-owned canonical
 * type graph. The legacy code generator remains the ABI authority until
 * the declaration migration has been verified end-to-end.
 */
static int register_canonical_local(parser_t *parser,
                                    translation_unit_t *unit,
                                    local_t *local)
{
    type_id type;
    symbol_status status;
    if (local->is_struct) {
        if (local->struct_index < 0 ||
            (size_t)local->struct_index >= struct_def_count) {
            parser_error(parser, "invalid canonical struct declaration");
            return 0;
        }
        type = unit->legacy_struct_types[local->struct_index];
    } else {
        type = type_builtin(unit->types,
                            local->is_char ? TYPE_CHAR : TYPE_INT);
    }
    if (local->is_pointer)
        type = type_pointer(unit->types, type);
    if (local->is_array)
        type = type_array(unit->types, type, local->array_length);
    if (!type) {
        parser_error(parser, "cannot construct canonical declaration type");
        return 0;
    }
    status = symbols_bind(unit->symbols, local->name,
                          SYMBOL_OBJECT, type, 0);
    if (status != SYMBOL_OK) {
        parser_error(parser, "duplicate or invalid scoped declaration");
        return 0;
    }
    local->canonical_type = type;
    {
        size_t bytes = 0, alignment = 0;
        size_t allocated;
        if (type_layout(unit->types, type, &bytes, &alignment) != TYPE_OK ||
            bytes > UINT32_MAX - 3u) {
            parser_error(parser, "canonical local type has invalid storage size");
            return 0;
        }
        /* The existing T32 stack allocator reserves full 32-bit slots. */
        allocated = (bytes + 3u) & ~(size_t)3u;
        if (allocated < 4u) allocated = 4u;
        /* Canonical type layout now determines the allocated stack size. */
        local->storage_size = (uint32_t)allocated;
        (void)alignment;
    }
    return 1;
}

static int parse_function(parser_t *parser, translation_unit_t *unit,
                          program_t *program)
{
    token_t function_name;
    memset(program, 0, sizeof(*program));
    program->types = unit->types;
    program->first_statement = -1;

    if (!validate_canonical_function_signature(parser)) return 0;
    if (symbols_enter(unit->symbols) != SYMBOL_OK) {
        parser_error(parser, "cannot enter canonical function scope");
        return 0;
    }
    if (!parser_expect_word(parser, "int")) return 0;
    if (parser->current.kind != TOK_IDENTIFIER) {
        parser_error(parser, "expected function name");
        return 0;
    }
    function_name = parser->current;
    if (!copy_identifier(&function_name, program->function_name,
                         sizeof(program->function_name))) {
        parser_error(parser, "function name is too long");
        return 0;
    }
    program->is_main = strcmp(program->function_name, "main") == 0;
    parser_advance(parser);

    if (!parser_expect_kind(parser, TOK_LPAREN, "'('")) return 0;
    if (token_is_identifier(&parser->current, "void")) {
        parser_advance(parser);
    } else if (parser->current.kind != TOK_RPAREN) {
        for (;;) {
            local_t *parameter;
            token_t name;
            if (program->parameter_count >= 4) {
                parser_error(parser, "Stage 25 supports at most four parameters");
                return 0;
            }
            {
                int declared_struct = token_is_identifier(&parser->current, "struct");
                int struct_index = -1;
                int declared_pointer = 0;

                if (declared_struct) {
                    parser_advance(parser);
                    if (parser->current.kind != TOK_IDENTIFIER) {
                        parser_error(parser, "expected struct type name");
                        return 0;
                    }
                    struct_index = find_struct_by_name(&parser->current);
                    if (struct_index < 0) {
                        parser_error(parser, "unknown struct type");
                        return 0;
                    }
                    parser_advance(parser);
                    if (parser->current.kind != TOK_STAR) {
                        parser_error(parser,
                            "Stage 25 supports struct parameters only by pointer");
                        return 0;
                    }
                    declared_pointer = 1;
                    parser_advance(parser);
                } else {
                    if (!parser_expect_word(parser, "int")) return 0;
                }

                if (parser->current.kind != TOK_IDENTIFIER) {
                    parser_error(parser, "expected parameter name");
                    return 0;
                }
                name = parser->current;
                if (find_local(program, &name) >= 0) {
                    parser_error(parser, "duplicate parameter name");
                    return 0;
                }
                if (!grow_array((void **)&program->locals, &program->local_capacity,
                                program->local_count, sizeof(*program->locals))) {
                    parser_error(parser, "out of memory while adding parameter");
                    return 0;
                }
                parameter = &program->locals[program->local_count];
                if (!copy_identifier(&name, parameter->name, sizeof(parameter->name))) {
                    parser_error(parser, "parameter name is too long");
                    return 0;
                }
                parameter->is_parameter = 1;
                parameter->parameter_index = (unsigned)program->parameter_count;
                parameter->has_initializer = 0;
                parameter->is_pointer = declared_pointer;
                parameter->is_char = 0;
                parameter->is_array = 0;
                parameter->is_struct = declared_struct;
                parameter->struct_index = struct_index;
                parameter->offset = program->frame_bytes;
                parameter->storage_size = 4u;
            }
            if (!register_canonical_local(parser, unit, parameter)) return 0;
            program->frame_bytes += 4u;
            program->parameter_count++;
            program->local_count++;
            parser_advance(parser);
            if (parser->current.kind != TOK_COMMA)
                break;
            parser_advance(parser);
        }
    }
    if (!parser_expect_kind(parser, TOK_RPAREN, "')'")) return 0;
    if (program->is_main && program->parameter_count != 0) {
        parser_error(parser, "Stage 25 main must have no parameters");
        return 0;
    }
    if (!parser_expect_kind(parser, TOK_LBRACE, "'{'")) return 0;

    while (token_is_identifier(&parser->current, "int") ||
           token_is_identifier(&parser->current, "char") ||
           token_is_identifier(&parser->current, "struct")) {
        token_t name_token;
        local_t *local;
        if (!grow_array((void **)&program->locals, &program->local_capacity,
                        program->local_count, sizeof(*program->locals))) {
            parser_error(parser, "out of memory while adding local variable");
            return 0;
        }
        {
            int declared_char = token_is_identifier(&parser->current, "char");
            int declared_struct = token_is_identifier(&parser->current, "struct");
            int struct_index = -1;

            parser_advance(parser);
            if (declared_struct) {
                if (parser->current.kind != TOK_IDENTIFIER) {
                    parser_error(parser, "expected struct type name");
                    return 0;
                }
                struct_index = find_struct_by_name(&parser->current);
                if (struct_index < 0) {
                    parser_error(parser, "unknown struct type");
                    return 0;
                }
                parser_advance(parser);
            }

            local = &program->locals[program->local_count];
            local->is_pointer = 0;
            local->is_char = declared_char;
            local->is_array = 0;
            local->array_length = 0;
            local->is_struct = declared_struct;
            local->struct_index = struct_index;
            local->offset = program->frame_bytes;
            local->storage_size = 0; /* computed from canonical type */
        }
        if (parser->current.kind == TOK_STAR) {
            local->is_pointer = 1;
            parser_advance(parser);
        }
        if (parser->current.kind != TOK_IDENTIFIER) {
            parser_error(parser, "expected local variable name");
            return 0;
        }
        name_token = parser->current;
        if (find_local(program, &name_token) >= 0) {
            parser_error(parser, "duplicate local variable");
            return 0;
        }
        if (!copy_identifier(&name_token, local->name, sizeof(local->name))) {
            parser_error(parser, "local variable name is too long");
            return 0;
        }
        parser_advance(parser);
        if (parser->current.kind == TOK_LBRACKET) {
            if (local->is_struct && !local->is_pointer) { parser_error(parser, "Stage 24 arrays of structs are not yet supported"); return 0; }
            if (local->is_pointer) { parser_error(parser, "Stage 24 does not support arrays of pointers"); return 0; }
            parser_advance(parser);
            if (parser->current.kind != TOK_INTEGER || parser->current.integer_value == 0u) {
                parser_error(parser, "array length must be a positive integer constant");
                return 0;
            }
            local->is_array = 1;
            local->array_length = parser->current.integer_value;
            parser_advance(parser);
            if (!parser_expect_kind(parser, TOK_RBRACKET, "']'")) return 0;
        }
        if (parser->current.kind == TOK_ASSIGN) {
            if (local->is_struct && !local->is_pointer) { parser_error(parser, "Stage 24 does not support struct initializers"); return 0; }
            if (local->is_array) { parser_error(parser, "Stage 24 does not support array initializers"); return 0; }
            local->has_initializer = 1;
            parser_advance(parser);
            if (!parse_expression(parser, program, &local->initializer)) return 0;
        } else {
            local->has_initializer = 0;
        }
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'")) return 0;
        if (!register_canonical_local(parser, unit, local)) return 0;
        program->frame_bytes += local->storage_size;
        program->local_count++;
    }

    if (!parse_statement_sequence(parser, program, 0, &program->first_statement))
        return 0;

    if (token_is_identifier(&parser->current, "return")) {
        program->has_explicit_return = 1;
        parser_advance(parser);
        if (!parse_expression(parser, program, &program->return_expression)) return 0;
        if (!parser_expect_kind(parser, TOK_SEMICOLON, "';'")) return 0;
    } else {
        program->has_explicit_return = 0;
        if (!program->is_main) {
            parser_error(parser, "non-main int function requires return value");
            return 0;
        }
    }
    if (!parser_expect_kind(parser, TOK_RBRACE, "'}'")) return 0;
    if (symbols_leave(unit->symbols) != SYMBOL_OK) {
        parser_error(parser, "cannot leave canonical function scope");
        return 0;
    }
    return !parser->failed;
}

static int parse_translation_unit(parser_t *parser, translation_unit_t *unit)
{
    size_t i;
    memset(unit, 0, sizeof(*unit));
    memset(struct_defs, 0, sizeof(struct_defs));
    struct_def_count = 0;
    unit->main_index = -1;
    unit->types = type_table_create();
    unit->symbols = symbols_create();
    if (!unit->types || !unit->symbols) {
        parser_error(parser, "cannot allocate translation-unit type or symbol table");
        return 0;
    }
    parser_advance(parser);

    while (parser->current.kind != TOK_EOF) {
        program_t *function;

        if (token_is_identifier(&parser->current, "struct")) {
            if (!parse_struct_definition(parser, unit))
                return 0;
            continue;
        }

        if (token_is_identifier(&parser->current, "extern")) {
            if (!parse_external_declaration(parser, unit))
                return 0;
            continue;
        }

        if (!grow_array((void **)&unit->functions, &unit->function_capacity,
                        unit->function_count, sizeof(*unit->functions))) {
            parser_error(parser, "out of memory while adding function");
            return 0;
        }
        function = &unit->functions[unit->function_count];
        if (!parse_function(parser, unit, function)) return 0;
        for (i = 0; i < unit->function_count; ++i) {
            if (strcmp(unit->functions[i].function_name, function->function_name) == 0) {
                parser_error(parser, "duplicate function definition");
                return 0;
            }
        }
        {
            type_id params[4];
            type_id function_type;
            for (i = 0; i < function->parameter_count; ++i)
                params[i] = function->locals[i].canonical_type;
            function_type = type_function(unit->types,
                type_builtin(unit->types, TYPE_INT), params,
                function->parameter_count, 0);
            if (!function_type ||
                symbols_bind(unit->symbols, function->function_name,
                             SYMBOL_FUNCTION, function_type, 0) != SYMBOL_OK) {
                parser_error(parser, "cannot register canonical function declaration");
                return 0;
            }
        }
        if (function->is_main) {
            if (unit->main_index >= 0) {
                parser_error(parser, "duplicate main definition");
                return 0;
            }
            unit->main_index = (int)unit->function_count;
        }
        unit->function_count++;
    }
    /* Library translation units do not require a main function.
     * The final executable's entry point is selected by the linker. */
    for (i = 0; i < unit->function_count; ++i) {
        if (!validate_program_calls(parser, unit, &unit->functions[i]))
            return 0;
    }
    return !parser->failed;
}

static const program_t *current_program = NULL;

static void emit_local_address(FILE *output, uint32_t local_index)
{
    uint32_t offset = current_program && local_index < current_program->local_count
        ? current_program->locals[local_index].offset : local_index * 4u;

    if (offset == 0u)
        return;

    fprintf(output, "    movi r10, 0x%08X\n", offset);
    fprintf(output, "    add  r10, r15, r10\n");
}

static void emit_local_address_to(
    FILE *output,
    uint32_t local_index,
    unsigned reg)
{
    uint32_t offset = current_program && local_index < current_program->local_count
        ? current_program->locals[local_index].offset : local_index * 4u;

    if (offset == 0u) {
        fprintf(output, "    mov  r%u, r15\n", reg);
        return;
    }

    if (offset <= 2047u)
        fprintf(output, "    adds r%u, r15, %u\n", reg, offset);
    else {
        fprintf(output, "    movi r10, 0x%08X\n", offset);
        fprintf(output, "    add  r%u, r15, r10\n", reg);
    }
}

static void emit_load_local(
    FILE *output,
    uint32_t local_index,
    unsigned reg)
{
    uint32_t off = current_program && local_index < current_program->local_count
        ? current_program->locals[local_index].offset : local_index * 4u;
    if (off <= 2047u) {
        fprintf(output, "    ldwo r%u, r15, %u\n", reg, off);
        return;
    }
    if (local_index == 0u) {
        fprintf(output, "    ldw  r%u, [r15]\n", reg);
        return;
    }

    emit_local_address(output, local_index);
    fprintf(output, "    ldw  r%u, [r10]\n", reg);
}

static void emit_store_local(
    FILE *output,
    uint32_t local_index,
    unsigned reg)
{
    uint32_t off = current_program && local_index < current_program->local_count
        ? current_program->locals[local_index].offset : local_index * 4u;
    if (off <= 2047u) {
        fprintf(output, "    stwo r%u, r15, %u\n", reg, off);
        return;
    }
    if (local_index == 0u) {
        fprintf(output, "    stw  r%u, [r15]\n", reg);
        return;
    }

    emit_local_address(output, local_index);
    fprintf(output, "    stw  r%u, [r10]\n", reg);
}

static void emit_load_local_value(
    FILE *output,
    uint32_t local_index,
    unsigned reg)
{
    int byte_value = current_program &&
        local_index < current_program->local_count &&
        current_program->locals[local_index].is_char &&
        !current_program->locals[local_index].is_pointer;

    if (!byte_value) {
        emit_load_local(output, local_index, reg);
        return;
    }

    if (local_index == 0u) {
        fprintf(output, "    ldb  r%u, [r15]\n", reg);
        return;
    }

    emit_local_address(output, local_index);
    fprintf(output, "    ldb  r%u, [r10]\n", reg);
}

static void emit_store_local_value(
    FILE *output,
    uint32_t local_index,
    unsigned reg)
{
    int byte_value = current_program &&
        local_index < current_program->local_count &&
        current_program->locals[local_index].is_char &&
        !current_program->locals[local_index].is_pointer;

    if (!byte_value) {
        emit_store_local(output, local_index, reg);
        return;
    }

    if (local_index == 0u) {
        fprintf(output, "    stb  r%u, [r15]\n", reg);
        return;
    }

    emit_local_address(output, local_index);
    fprintf(output, "    stb  r%u, [r10]\n", reg);
}

static void emit_truncate_char(FILE *output, unsigned reg)
{
    fprintf(output, "    movi r10, 0x000000FF\n");
    fprintf(output, "    and  r%u, r%u, r10\n", reg, reg);
}

static void emit_operand(FILE *output, const operand_t *operand, unsigned reg)
{
    if (operand->kind == OPERAND_LOCAL) {
        if (current_program && operand->value < current_program->local_count &&
            current_program->locals[operand->value].is_array)
            emit_local_address_to(output, operand->value, reg);
        else
            emit_load_local_value(output, operand->value, reg);
    }
    else
        fprintf(output, "    movi r%u, 0x%08X\n", reg, operand->value);
}

#define MAX_CALL_SCRATCH_SLOTS 16

static uint32_t expression_scratch_base = 0;
static unsigned expression_scratch_depth = 0;

static int expression_node_contains_call(
    const expression_t *expression,
    int node_index)
{
    const expression_node_t *node;
    size_t i;

    if (node_index < 0 || (size_t)node_index >= expression->node_count)
        return 0;

    node = &expression->nodes[node_index];
    if (node->kind == EXPR_CALL)
        return 1;
    if (node->kind == EXPR_BINARY)
        return expression_node_contains_call(expression, node->left) ||
               expression_node_contains_call(expression, node->right);
    if (node->kind == EXPR_DEREF || node->kind == EXPR_ARRAY_SUBSCRIPT)
        return expression_node_contains_call(expression, node->child);

    for (i = 0; i < node->call_arg_count; ++i) {
        if (expression_node_contains_call(expression, node->call_args[i]))
            return 1;
    }
    return 0;
}

static int expression_contains_call(const expression_t *expression)
{
    return expression_node_contains_call(expression, expression->root);
}

static int scratch_store(FILE *output, unsigned reg, unsigned *slot_out)
{
    unsigned slot;

    if (expression_scratch_depth >= MAX_CALL_SCRATCH_SLOTS) {
        fprintf(stderr,
            "t32-cc: Stage 17 expression call nesting exceeds scratch capacity\n");
        return 0;
    }

    slot = expression_scratch_depth++;
    {
        uint32_t offset = expression_scratch_base + slot * 4u;
        if (offset <= 2047u) fprintf(output, "    stwo r%u, r15, %u\n", reg, offset);
        else { fprintf(output, "    movi r10, 0x%08X\n", offset); fprintf(output, "    add  r10, r15, r10\n"); fprintf(output, "    stw  r%u, [r10]\n", reg); }
    }
    if (slot_out)
        *slot_out = slot;
    return 1;
}

static void scratch_load_slot(FILE *output, unsigned slot, unsigned reg)
{
    {
        uint32_t offset = expression_scratch_base + slot * 4u;
        if (offset <= 2047u) fprintf(output, "    ldwo r%u, r15, %u\n", reg, offset);
        else { fprintf(output, "    movi r10, 0x%08X\n", offset); fprintf(output, "    add  r10, r15, r10\n"); fprintf(output, "    ldw  r%u, [r10]\n", reg); }
    }
}

static void scratch_release_to(unsigned depth)
{
    expression_scratch_depth = depth;
}

static int program_contains_calls(const program_t *program)
{
    size_t i;

    for (i = program->parameter_count; i < program->local_count; ++i) {
        if (program->locals[i].has_initializer &&
            expression_contains_call(&program->locals[i].initializer))
            return 1;
    }

    for (i = 0; i < program->statement_count; ++i) {
        const statement_t *st = &program->statements[i];
        if ((st->kind == STMT_ASSIGN ||
             st->kind == STMT_EXPR ||
             st->kind == STMT_IF ||
             st->kind == STMT_WHILE ||
             st->kind == STMT_RETURN ||
             st->kind == STMT_STORE_INDIRECT ||
             st->kind == STMT_STORE_ARRAY ||
             st->kind == STMT_STORE_MEMBER) &&
            expression_contains_call(&st->expression))
            return 1;
        if (st->kind == STMT_STORE_ARRAY && expression_contains_call(&st->array_index))
            return 1;
        if (st->kind == STMT_FOR &&
            (expression_contains_call(&st->for_init) ||
             expression_contains_call(&st->expression) ||
             expression_contains_call(&st->for_update)))
            return 1;
    }

    return program->has_explicit_return &&
           expression_contains_call(&program->return_expression);
}

static int emit_expression_node(
    FILE *output,
    const expression_t *expression,
    int node_index,
    unsigned destination,
    unsigned next_register)
{
    const expression_node_t *node;

    if (node_index < 0 || (size_t)node_index >= expression->node_count)
        return 0;

    node = &expression->nodes[node_index];

    if (node->kind == EXPR_OPERAND) {
        emit_operand(output, &node->operand, destination);
        return 1;
    }

    if (node->kind == EXPR_STRING) {
        fprintf(output, "    movi r%u, .Lstr_%u\n",
                destination, node->string_id);
        return 1;
    }

    if (node->kind == EXPR_ADDRESS_OF) {
        emit_local_address_to(output, (uint32_t)node->local_index, destination);
        return 1;
    }

    if (node->kind == EXPR_DEREF) {
        if (!emit_expression_node(output, expression, node->child,
                                  destination, next_register))
            return 0;
        fprintf(output, "    %s  r%u, [r%u]\n",
                node->byte_access ? "ldb" : "ldw",
                destination, destination);
        return 1;
    }

    if (node->kind == EXPR_ARRAY_SUBSCRIPT) {
        emit_local_address_to(output, (uint32_t)node->array_local, destination);
        if (!emit_expression_node(output, expression, node->child, next_register, next_register + 1))
            return 0;
        if (!node->byte_access) {
            fprintf(output, "    movi r10, 0x00000004\n");
            fprintf(output, "    mul  r%u, r%u, r10\n", next_register, next_register);
        }
        fprintf(output, "    add  r%u, r%u, r%u\n", destination, destination, next_register);
        fprintf(output, "    %s  r%u, [r%u]\n", node->byte_access ? "ldb" : "ldw", destination, destination);
        return 1;
    }

    if (node->kind == EXPR_STRUCT_MEMBER) {
        const local_t *object = &current_program->locals[node->local_index];
        if (node->array_local) {
            emit_operand(output,
                         &(operand_t){ OPERAND_LOCAL, (uint32_t)node->local_index },
                         destination);
            if (node->member_offset != 0u) {
                fprintf(output, "    movi r10, 0x%08X\n", node->member_offset);
                fprintf(output, "    add  r%u, r%u, r10\n",
                        destination, destination);
            }
            fprintf(output, "    %s  r%u, [r%u]\n",
                    node->byte_access ? "ldb" : "ldw",
                    destination, destination);
        } else {
            uint32_t offset = object->offset + node->member_offset;
            if (offset == 0u) {
                fprintf(output, "    %s  r%u, [r15]\n",
                        node->byte_access ? "ldb" : "ldw", destination);
            } else {
                fprintf(output, "    movi r10, 0x%08X\n", offset);
                fprintf(output, "    add  r10, r15, r10\n");
                fprintf(output, "    %s  r%u, [r10]\n",
                        node->byte_access ? "ldb" : "ldw", destination);
            }
        }
        return 1;
    }

    if (node->kind == EXPR_CALL) {
        size_t i;
        unsigned start_depth = expression_scratch_depth;
        unsigned arg_slots[4];

        /*
         * Evaluate argument expressions first and stage their values in
         * caller-owned scratch slots. Only after all arguments are stable do
         * we load r0-r3. This makes nested calls safe even though r0-r7 are
         * caller-saved.
         */
        for (i = 0; i < node->call_arg_count; ++i) {
            if (!emit_expression_node(
                    output, expression, node->call_args[i], 0, 1))
                return 0;
            if (!scratch_store(output, 0, &arg_slots[i]))
                return 0;
        }

        for (i = 0; i < node->call_arg_count; ++i)
            scratch_load_slot(output, arg_slots[i], (unsigned)i);

        scratch_release_to(start_depth);
        fprintf(output, "    call %s\n", node->call_name);
        if (destination != 0u)
            fprintf(output, "    mov  r%u, r0\n", destination);
        return 1;
    }

    /*
     * Stage 17 deliberately uses a simple temporary-register stack.
     * r10-r13 are reserved for comparison/remainder scratch work. This keeps
     * expression code generation transparent until a real allocator/spill
     * policy is introduced.
     */
    if (next_register >= 10) {
        fprintf(stderr,
            "t32-cc: expression requires more temporary registers than Stage 17 provides\n");
        return 0;
    }

    if (!emit_expression_node(
            output, expression, node->left, destination, next_register))
        return 0;

    if (expression_node_contains_call(expression, node->right)) {
        unsigned saved_slot;
        unsigned saved_depth = expression_scratch_depth;

        if (!scratch_store(output, destination, &saved_slot))
            return 0;
        if (!emit_expression_node(
                output, expression, node->right,
                next_register, next_register + 1))
            return 0;
        scratch_load_slot(output, saved_slot, destination);
        scratch_release_to(saved_depth);
    } else {
        if (!emit_expression_node(
                output, expression, node->right,
                next_register, next_register + 1))
            return 0;
    }

    if ((node->operator_kind == TOK_PLUS ||
         node->operator_kind == TOK_MINUS) &&
        node->pointer_scale == 4u) {
        fprintf(output, "    movi r10, 0x00000004\n");
        fprintf(output, "    mul  r%u, r%u, r10\n",
            next_register, next_register);
    }

    if (node->operator_kind == TOK_PLUS) {
        fprintf(output, "    add  r%u, r%u, r%u\n",
            destination, destination, next_register);
    } else if (node->operator_kind == TOK_MINUS) {
        fprintf(output, "    sub  r%u, r%u, r%u\n",
            destination, destination, next_register);
    } else if (node->operator_kind == TOK_STAR) {
        fprintf(output, "    mul  r%u, r%u, r%u\n",
            destination, destination, next_register);
    } else if (node->operator_kind == TOK_SLASH) {
        fprintf(output, "    div  r%u, r%u, r%u\n",
            destination, destination, next_register);
    } else if (node->operator_kind == TOK_PERCENT) {
        /* C remainder: a - (a / b) * b, with division toward zero. */
        fprintf(output, "    div  r13, r%u, r%u\n",
            destination, next_register);
        fprintf(output, "    mul  r13, r13, r%u\n", next_register);
        fprintf(output, "    sub  r%u, r%u, r13\n",
            destination, destination);
    } else if (node->operator_kind == TOK_EQ) {
        fprintf(output, "    seq  r%u, r%u, r%u\n", destination, destination, next_register);
    } else if (node->operator_kind == TOK_NE) {
        fprintf(output, "    sne  r%u, r%u, r%u\n", destination, destination, next_register);
    } else if (node->operator_kind == TOK_LT) {
        fprintf(output, "    slt  r%u, r%u, r%u\n", destination, destination, next_register);
    } else if (node->operator_kind == TOK_GT) {
        fprintf(output, "    slt  r%u, r%u, r%u\n", destination, next_register, destination);
    } else if (node->operator_kind == TOK_LE) {
        fprintf(output, "    sle  r%u, r%u, r%u\n", destination, destination, next_register);
    } else if (node->operator_kind == TOK_GE) {
        fprintf(output, "    sle  r%u, r%u, r%u\n", destination, next_register, destination);
    } else {
        return 0;
    }

    return 1;
}

static int emit_expression(
    FILE *output,
    const expression_t *expression,
    unsigned destination,
    unsigned temporary)
{
    expression_scratch_depth = 0;
    return emit_expression_node(
        output, expression, expression->root, destination, temporary);
}

typedef enum {
    LOOP_NONE = 0,
    LOOP_WHILE,
    LOOP_FOR
} loop_kind_t;

typedef struct loop_context {
    loop_kind_t kind;
    unsigned id;
    const struct loop_context *outer;
} loop_context_t;

static int emit_statement_sequence(
    FILE *output,
    const program_t *program,
    int first_statement,
    unsigned *label_counter,
    const loop_context_t *loop_context);

static const char *current_function_epilogue = NULL;

static int emit_statement(
    FILE *output,
    const program_t *program,
    int statement_index,
    unsigned *label_counter,
    const loop_context_t *loop_context)
{
    const statement_t *statement;

    if (statement_index < 0 ||
        (size_t)statement_index >= program->statement_count)
        return 0;

    statement = &program->statements[statement_index];

    if (statement->kind == STMT_ASSIGN) {
        fprintf(output, "    ; assign %s\n",
            program->locals[statement->target_local].name);
        if (!emit_expression(output, &statement->expression, 1, 2))
            return 0;
        if (program->locals[statement->target_local].is_char &&
            !program->locals[statement->target_local].is_pointer)
            emit_truncate_char(output, 1);
        emit_store_local_value(output, (uint32_t)statement->target_local, 1);
        return 1;
    }

    if (statement->kind == STMT_STORE_INDIRECT) {
        int byte_access = program->locals[statement->pointer_local].is_char;
        fprintf(output, "    ; store through %s pointer %s\n",
            byte_access ? "char" : "int",
            program->locals[statement->pointer_local].name);
        if (!emit_expression(output, &statement->expression, 1, 2))
            return 0;
        emit_load_local(output, (uint32_t)statement->pointer_local, 2);
        fprintf(output, "    %s  r1, [r2]\n", byte_access ? "stb" : "stw");
        return 1;
    }

    if (statement->kind == STMT_STORE_ARRAY) {
        const local_t *array = &program->locals[statement->array_local];
        fprintf(output, "    ; store %s array element %s[index]\n", array->is_char ? "char" : "int", array->name);
        if (!emit_expression(output, &statement->expression, 1, 2)) return 0;
        if (array->is_char) emit_truncate_char(output, 1);
        if (!emit_expression(output, &statement->array_index, 2, 3)) return 0;
        if (!array->is_char) { fprintf(output, "    movi r10, 0x00000004\n"); fprintf(output, "    mul  r2, r2, r10\n"); }
        emit_local_address_to(output, (uint32_t)statement->array_local, 3);
        fprintf(output, "    add  r3, r3, r2\n");
        fprintf(output, "    %s  r1, [r3]\n", array->is_char ? "stb" : "stw");
        return 1;
    }

    if (statement->kind == STMT_STORE_MEMBER) {
        const local_t *object = &program->locals[statement->member_local];
        fprintf(output, "    ; store struct member %s + %u\n",
                object->name, statement->member_offset);
        if (!emit_expression(output, &statement->expression, 1, 2))
            return 0;
        if (statement->member_is_char)
            emit_truncate_char(output, 1);
        if (statement->member_through_pointer) {
            emit_operand(output,
                         &(operand_t){ OPERAND_LOCAL,
                                      (uint32_t)statement->member_local },
                         10);
            if (statement->member_offset != 0u) {
                fprintf(output, "    movi r9, 0x%08X\n",
                        statement->member_offset);
                fprintf(output, "    add  r10, r10, r9\n");
            }
            fprintf(output, "    %s  r1, [r10]\n",
                    statement->member_is_char ? "stb" : "stw");
        } else {
            uint32_t offset = object->offset + statement->member_offset;
            if (offset == 0u) {
                fprintf(output, "    %s  r1, [r15]\n",
                        statement->member_is_char ? "stb" : "stw");
            } else {
                fprintf(output, "    movi r10, 0x%08X\n", offset);
                fprintf(output, "    add  r10, r15, r10\n");
                fprintf(output, "    %s  r1, [r10]\n",
                        statement->member_is_char ? "stb" : "stw");
            }
        }
        return 1;
    }

    if (statement->kind == STMT_EXPR) {
        fprintf(output, "    ; expression statement (result discarded)\n");
        if (!emit_expression(output, &statement->expression, 0, 1))
            return 0;
        return 1;
    }

    if (statement->kind == STMT_RETURN) {
        if (!emit_expression(output, &statement->expression, 0, 1))
            return 0;
        if (!current_function_epilogue)
            return 0;
        fprintf(output, "    jmp  %s\n", current_function_epilogue);
        return 1;
    }

    if (statement->kind == STMT_BREAK) {
        if (!loop_context)
            return 0;
        if (loop_context->kind == LOOP_WHILE)
            fprintf(output, "    jmp  .Lendwhile_%u\n", loop_context->id);
        else
            fprintf(output, "    jmp  .Lendfor_%u\n", loop_context->id);
        return 1;
    }

    if (statement->kind == STMT_CONTINUE) {
        if (!loop_context)
            return 0;
        if (loop_context->kind == LOOP_WHILE)
            fprintf(output, "    jmp  .Lwhile_%u\n", loop_context->id);
        else
            fprintf(output, "    jmp  .Lfor_update_%u\n", loop_context->id);
        return 1;
    }

    if (statement->kind == STMT_IF) {
        unsigned id = (*label_counter)++;
        const char *false_prefix =
            statement->else_first >= 0 ? ".Lelse" : ".Lendif";

        fprintf(output, "    ; if condition\n");
        if (!emit_expression(output, &statement->expression, 0, 1))
            return 0;

        fprintf(output, "    jz   r0, %s_%u\n", false_prefix, id);

        if (!emit_statement_sequence(
                output, program, statement->then_first,
                label_counter, loop_context))
            return 0;

        if (statement->else_first >= 0) {
            fprintf(output, "    jmp  .Lendif_%u\n", id);
            fprintf(output, ".Lelse_%u:\n", id);

            if (!emit_statement_sequence(
                    output, program, statement->else_first,
                    label_counter, loop_context))
                return 0;
        }

        fprintf(output, ".Lendif_%u:\n", id);
        return 1;
    }

    if (statement->kind == STMT_WHILE) {
        unsigned id = (*label_counter)++;
        loop_context_t inner;

        inner.kind = LOOP_WHILE;
        inner.id = id;
        inner.outer = loop_context;

        fprintf(output, ".Lwhile_%u:\n", id);
        fprintf(output, "    ; while condition\n");
        if (!emit_expression(output, &statement->expression, 0, 1))
            return 0;
        fprintf(output, "    jz   r0, .Lendwhile_%u\n", id);

        if (!emit_statement_sequence(
                output, program, statement->then_first,
                label_counter, &inner))
            return 0;

        fprintf(output, "    jmp  .Lwhile_%u\n", id);
        fprintf(output, ".Lendwhile_%u:\n", id);
        return 1;
    }

    if (statement->kind == STMT_FOR) {
        unsigned id = (*label_counter)++;
        loop_context_t inner;

        inner.kind = LOOP_FOR;
        inner.id = id;
        inner.outer = loop_context;

        fprintf(output, "    ; for initializer\n");
        if (!emit_expression(output, &statement->for_init, 1, 2))
            return 0;
        emit_store_local(
            output, (uint32_t)statement->for_init_local, 1);

        fprintf(output, ".Lfor_%u:\n", id);
        fprintf(output, "    ; for condition\n");
        if (!emit_expression(output, &statement->expression, 0, 1))
            return 0;
        fprintf(output, "    jz   r0, .Lendfor_%u\n", id);

        if (!emit_statement_sequence(
                output, program, statement->then_first,
                label_counter, &inner))
            return 0;

        fprintf(output, ".Lfor_update_%u:\n", id);
        fprintf(output, "    ; for update\n");
        if (!emit_expression(output, &statement->for_update, 1, 2))
            return 0;
        emit_store_local(
            output, (uint32_t)statement->for_update_local, 1);
        fprintf(output, "    jmp  .Lfor_%u\n", id);
        fprintf(output, ".Lendfor_%u:\n", id);
        return 1;
    }

    return 0;
}

static int emit_statement_sequence(
    FILE *output,
    const program_t *program,
    int first_statement,
    unsigned *label_counter,
    const loop_context_t *loop_context)
{
    int current = first_statement;

    while (current >= 0) {
        int next = program->statements[current].next;

        if (!emit_statement(
                output, program, current,
                label_counter, loop_context))
            return 0;

        current = next;
    }

    return 1;
}

static int emit_function(
    FILE *output,
    const program_t *program,
    unsigned *global_label_counter)
{
    size_t local_index;
    int has_calls = program_contains_calls(program);
    uint32_t frame_size = program->frame_bytes +
        (has_calls ? MAX_CALL_SCRATCH_SLOTS * 4u : 0u);
    char epilogue_label[96];

    snprintf(epilogue_label, sizeof(epilogue_label),
             ".Lreturn_%s", program->function_name);
    current_function_epilogue = epilogue_label;
    current_program = program;
    expression_scratch_base = program->frame_bytes;
    expression_scratch_depth = 0;

    fprintf(output, "%s:\n", program->function_name);

    if (frame_size > 0) {
        if (program->is_main && program->parameter_count == 0) {
            fprintf(output,
                "    ; %zu local int(s), %u-byte stack frame\n"
                "    %s r15, r15, %u\n",
                program->local_count, frame_size,
                frame_size <= 2047u ? "subs" : "subi", frame_size);
        } else {
            fprintf(output,
                "    ; %zu parameter/local slot(s), %u-byte stack frame\n"
                "    %s r15, r15, %u\n",
                program->local_count, frame_size,
                frame_size <= 2047u ? "subs" : "subi", frame_size);
        }

        for (local_index = 0; local_index < program->parameter_count; ++local_index) {
            fprintf(output, "    ; parameter int %s from r%zu\n",
                program->locals[local_index].name, local_index);
            emit_store_local(output, (uint32_t)local_index, (unsigned)local_index);
        }

        for (local_index = program->parameter_count;
             local_index < program->local_count; ++local_index) {
            if (!program->locals[local_index].has_initializer) {
                fprintf(output,
                    "    ; uninitialized local %s%s %s at [r15 + %zu]\n",
                    program->locals[local_index].is_char ? "char" : "int",
                    program->locals[local_index].is_pointer ? " *" : "",
                    program->locals[local_index].name, (size_t)program->locals[local_index].offset);
                continue;
            }
            fprintf(output,
                "    ; initialize local %s%s %s at [r15 + %zu]\n",
                program->locals[local_index].is_char ? "char" : "int",
                program->locals[local_index].is_pointer ? " *" : "",
                program->locals[local_index].name, (size_t)program->locals[local_index].offset);
            if (!emit_expression(output, &program->locals[local_index].initializer, 1, 2))
                return 0;
            if (program->locals[local_index].is_char &&
                !program->locals[local_index].is_pointer)
                emit_truncate_char(output, 1);
            emit_store_local_value(output, (uint32_t)local_index, 1);
        }
    }

    if (!emit_statement_sequence(output, program, program->first_statement,
                                 global_label_counter, NULL))
        return 0;

    if (program->has_explicit_return) {
        if (!emit_expression(output, &program->return_expression, 0, 1))
            return 0;
    } else {
        fprintf(output,
            "    ; implicit return 0 from main\n"
            "    movi r0, 0x00000000\n");
    }

    fprintf(output, "%s:\n", epilogue_label);
    if (frame_size > 0)
        fprintf(output, "    %s r15, r15, %u\n",
                frame_size <= 2047u ? "adds" : "addi", frame_size);
    fprintf(output, "    ret\n");
    current_function_epilogue = NULL;
    current_program = NULL;
    return 1;
}

static void emit_expression_strings(FILE *output, const expression_t *expression)
{
    size_t i;
    for (i = 0; i < expression->node_count; ++i) {
        const expression_node_t *node = &expression->nodes[i];
        size_t j;
        if (node->kind != EXPR_STRING)
            continue;
        fprintf(output, ".Lstr_%u:\n", node->string_id);
        j = 0;
        for (;;) {
            size_t column = 0;
            int emitted_terminator = 0;
            fprintf(output, "    .byte ");
            while (column < 8) {
                unsigned value;
                if (node->string_value[j] == '\0')
                    value = 0;
                else
                    value = (unsigned)(unsigned char)node->string_value[j];

                if (column)
                    fprintf(output, ", ");
                fprintf(output, "%u", value);
                ++column;

                if (node->string_value[j] == '\0') {
                    emitted_terminator = 1;
                    break;
                }
                ++j;
            }
            fprintf(output, "\n");
            if (emitted_terminator)
                break;
        }
    }
}

static void emit_program_strings(FILE *output, const program_t *program)
{
    size_t i;
    for (i = 0; i < program->local_count; ++i)
        if (program->locals[i].has_initializer)
            emit_expression_strings(output, &program->locals[i].initializer);

    for (i = 0; i < program->statement_count; ++i) {
        const statement_t *st = &program->statements[i];
        emit_expression_strings(output, &st->expression);
        emit_expression_strings(output, &st->for_init);
        emit_expression_strings(output, &st->for_update);
    }

    if (program->has_explicit_return)
        emit_expression_strings(output, &program->return_expression);
}

static int expression_uses_call_name(
    const expression_t *expression,
    const char *name)
{
    size_t i;
    for (i = 0; i < expression->node_count; ++i) {
        if (expression->nodes[i].kind == EXPR_CALL &&
            strcmp(expression->nodes[i].call_name, name) == 0)
            return 1;
    }
    return 0;
}

static int program_uses_call_name(const program_t *program, const char *name)
{
    size_t i;

    for (i = 0; i < program->local_count; ++i) {
        if (program->locals[i].has_initializer &&
            expression_uses_call_name(&program->locals[i].initializer, name))
            return 1;
    }

    for (i = 0; i < program->statement_count; ++i) {
        const statement_t *st = &program->statements[i];
        if (expression_uses_call_name(&st->expression, name) ||
            expression_uses_call_name(&st->for_init, name) ||
            expression_uses_call_name(&st->for_update, name))
            return 1;
    }

    return program->has_explicit_return &&
           expression_uses_call_name(&program->return_expression, name);
}

static int unit_uses_call_name(const translation_unit_t *unit, const char *name)
{
    size_t i;
    for (i = 0; i < unit->function_count; ++i) {
        if (program_uses_call_name(&unit->functions[i], name))
            return 1;
    }
    return 0;
}

static int emit_assembly(const char *path, const translation_unit_t *unit)
{
    FILE *output = fopen(path, "w");
    size_t i;
    unsigned label_counter = 0;
    if (!output) {
        fprintf(stderr, "t32-cc: cannot create %s: %s\n", path, strerror(errno));
        return 0;
    }
    fprintf(output,
        "; generated by t32-cc %s\n"
        "; Stage 24 ABI 0.1 translation unit\n\n"
        ".section .text\n",
        T32CC_VERSION);

    /* Export definitions from this TU for independent-object linking. */
    for (i = 0; i < unit->function_count; ++i)
        fprintf(output, ".global %s\n", unit->functions[i].function_name);

    for (i = 0; i < unit->external_count; ++i) {
        if (find_function(unit, unit->externals[i].name) < 0 &&
            unit_uses_call_name(unit, unit->externals[i].name))
            fprintf(output, ".extern %s\n", unit->externals[i].name);
    }
    fprintf(output, "\n");

    for (i = 0; i < unit->function_count; ++i) {
        if (i > 0)
            fprintf(output, "\n");
        if (!emit_function(output, &unit->functions[i], &label_counter)) {
            fclose(output); remove(path); return 0;
        }
    }

    if (next_string_id > 0) {
        fprintf(output, "\n.section .data\n");
        for (i = 0; i < unit->function_count; ++i)
            emit_program_strings(output, &unit->functions[i]);
    }

    if (fclose(output) != 0) {
        fprintf(stderr, "t32-cc: error closing %s\n", path);
        return 0;
    }
    return 1;
}

static void remove_file_quietly(const char *path) { if (path) remove(path); }

static int run_command(const char *command, int verbose)
{
    char full[4096];
    int rc;
    if (verbose) printf("invoke: %s\n", command);
    if (verbose) snprintf(full, sizeof(full), "%s", command);
    else snprintf(full, sizeof(full), "%s%s", command, NULL_REDIRECT);
    rc = system(full);
    return rc == 0;
}

static int get_prefix(char *buffer, size_t size)
{
    const char *explicit_prefix = getenv("T32_PREFIX");
    const char *home;
    if (explicit_prefix && *explicit_prefix) {
        return snprintf(buffer, size, "%s", explicit_prefix) > 0 && strlen(explicit_prefix) < size;
    }
#ifdef _WIN32
    home = getenv("USERPROFILE");
#else
    home = getenv("HOME");
#endif
    if (!home || !*home) return 0;
    return snprintf(buffer, size, "%s%c.local", home, PATH_SEP) > 0;
}

static void make_temp_path(const char *output, const char *suffix, char *buffer, size_t size)
{
    snprintf(buffer, size, "%s%s", output, suffix);
}

static int assemble_object(const char *assembly, const char *object, int verbose)
{
    char command[8192];
    snprintf(command, sizeof(command), "t32-as -f obj \"%s\" -o \"%s\"", assembly, object);
    if (!run_command(command, verbose)) {
        fprintf(stderr, "t32-cc: assembler failed\n"); remove_file_quietly(object); return 0;
    }
    return 1;
}

#define T32_DEFAULT_APP_ORIGIN "0x00040000"

static int file_exists(const char *path)
{
    FILE *probe = fopen(path, "rb");
    if (!probe) return 0;
    fclose(probe);
    return 1;
}

static int link_program(const char *object, const char *output,
                        const options_t *options)
{
    char prefix[1024], crt0[1400], library[1400], command[8192];
    size_t used;

    crt0[0] = '\0';
    library[0] = '\0';

    if (!options->no_startfiles || !options->no_defaultlibs) {
        if (!get_prefix(prefix, sizeof(prefix))) {
            fprintf(stderr, "t32-cc: cannot determine T32 installation prefix\n");
            return 0;
        }
    }

    if (!options->no_startfiles) {
        snprintf(crt0, sizeof(crt0), "%s%clib%ct32%c%s",
                 prefix, PATH_SEP, PATH_SEP, PATH_SEP,
                 options->blackjack ? "crt0-blackjack.o" : "crt0.o");
        if (!file_exists(crt0)) {
            fprintf(stderr, "t32-cc: missing startup object: %s\n", crt0);
            return 0;
        }
    }

    if (!options->no_defaultlibs) {
        snprintf(library, sizeof(library), "%s%clib%ct32%clibt32.a",
                 prefix, PATH_SEP, PATH_SEP, PATH_SEP);
        if (!file_exists(library)) {
            fprintf(stderr, "t32-cc: missing runtime library: %s\n", library);
            return 0;
        }
    }

    used = (size_t)snprintf(command, sizeof(command),
                            "t32-ld -Ttext %s", options->blackjack ? "0x00068000" : T32_DEFAULT_APP_ORIGIN);
    if (used >= sizeof(command)) return 0;

    if (!options->no_startfiles)
        used += (size_t)snprintf(command + used, sizeof(command) - used,
                                 " \"%s\"", crt0);

    used += (size_t)snprintf(command + used, sizeof(command) - used,
                             " \"%s\"", object);

    if (!options->no_defaultlibs)
        used += (size_t)snprintf(command + used, sizeof(command) - used,
                                 " \"%s\"", library);

    if (used >= sizeof(command)) {
        fprintf(stderr, "t32-cc: linker command is too long\n");
        return 0;
    }

    snprintf(command + used, sizeof(command) - used,
             " -o \"%s\"", output);

    if (!run_command(command, options->verbose)) {
        fprintf(stderr, "t32-cc: linker failed\n");
        remove_file_quietly(output);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    options_t options;
    char default_output[1024];
    char temp_assembly[1200];
    char temp_object[1200];
    const char *assembly_path = NULL;
    const char *object_path = NULL;
    char *source;
    size_t source_length;
    t32_pp_location_t *locations = NULL;
    size_t location_count = 0;
    parser_t parser;
    translation_unit_t unit;
    int success = 0;

    if (argc == 1) { print_usage(stderr, argv[0]); return EXIT_FAILURE; }
    if (!parse_options(argc, argv, &options, default_output, sizeof(default_output))) return EXIT_FAILURE;

    if (!t32_preprocess_mapped(options.input_path, &options.preprocessor,
                               &source, &source_length,
                               &locations, &location_count))
        return EXIT_FAILURE;
    if (options.mode == MODE_PREPROCESS) {
        FILE *out = fopen(options.output_path, "wb");
        if (!out) {
            fprintf(stderr, "t32-cc: cannot write %s\n", options.output_path);
            free(source);
            t32_preprocess_free_locations(locations, location_count);
            return EXIT_FAILURE;
        }
        success = fwrite(source, 1, source_length, out) == source_length;
        if (fclose(out) != 0) success = 0;
        if (!success) remove(options.output_path);
        free(source);
        t32_preprocess_free_locations(locations, location_count);
        return success ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    memset(&parser, 0, sizeof(parser));
    memset(&unit, 0, sizeof(unit));
    unit.main_index = -1;
    next_string_id = 0;
    parser.lexer.path = options.input_path;
    parser.lexer.source = source;
    parser.lexer.length = source_length;
    parser.lexer.line = 1;
    parser.lexer.column = 1;
    parser.locations = locations;
    parser.location_count = location_count;
    if (!parse_translation_unit(&parser, &unit)) {
        free_translation_unit(&unit);
        free(source);
        t32_preprocess_free_locations(locations, location_count);
        return EXIT_FAILURE;
    }

    if (options.mode == MODE_ASSEMBLY) assembly_path = options.output_path;
    else { make_temp_path(options.output_path, ".t32cc.s", temp_assembly, sizeof(temp_assembly)); assembly_path = temp_assembly; }

    if (options.verbose) printf("compile: %s -> %s\n", options.input_path, assembly_path);
    if (!emit_assembly(assembly_path, &unit)) goto done;

    if (options.mode == MODE_ASSEMBLY) { success = 1; goto done; }

    if (options.mode == MODE_OBJECT) object_path = options.output_path;
    else { make_temp_path(options.output_path, ".t32cc.o", temp_object, sizeof(temp_object)); object_path = temp_object; }

    if (!assemble_object(assembly_path, object_path, options.verbose)) goto done;
    if (options.mode == MODE_OBJECT) { success = 1; goto done; }
    if (!link_program(object_path, options.output_path, &options)) goto done;
    success = 1;

done:
    if (options.mode != MODE_ASSEMBLY) remove_file_quietly(assembly_path);
    if (options.mode == MODE_LINK) remove_file_quietly(object_path);
    if (!success) remove_file_quietly(options.output_path);
    free_translation_unit(&unit);
    free(source);
    t32_preprocess_free_locations(locations, location_count);
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
