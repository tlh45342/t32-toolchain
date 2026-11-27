/*
 * t32-asm.c
 *
 * T32 assembler.
 *
 * Supported command forms:
 *
 *   t32-as input.asm output.t32
 *   t32-as -f bin input.asm -o output.bin
 *   t32-as --format bin --output output.bin input.asm
 *
 * The positional form is retained for compatibility with the earliest
 * assembler and existing scripts.
 *
 * Output formats:
 *
 *   bin     Flat, directly loadable T32 binary image.
 *   obj     T32OBJ v1 relocatable object file.
 *
 * Directives include .org, .equ, .byte, .word, and .ascii.
 * .org changes logical addresses only; it does not pad the output file.
 *
 * Future formats such as "obj" should be introduced through the output-format
 * dispatch layer rather than by changing the command-line parser again.
 */

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "include/version.h"

#define MAX_LINES   32768
#define MAX_SYMS    4096
#define MAX_TOKENS  16
#define MAX_LINE    512

typedef enum {
    FORMAT_BIN = 0,
    FORMAT_OBJ = 1
} output_format_t;

typedef struct {
    const char *input_path;
    const char *output_path;
    output_format_t format;
    int verbose;
} options_t;

enum
{
    /*----------------------------------------------------------
     * System
     *----------------------------------------------------------*/

    OP_HALT    = 0x00,
    OP_NOP     = 0x01,
    OP_TRAP    = 0x02,
    OP_IRET    = 0x03,
    OP_CPUID   = 0x04,
    OP_MRS     = 0x05,
    OP_MSR     = 0x06,
    OP_SVC     = 0x07,

    /*----------------------------------------------------------
     * Register Movement
     *----------------------------------------------------------*/

    OP_MOV     = 0x08,
    OP_MOVI    = 0x09,

    /* 0x0A - 0x0F Reserved */

    /*----------------------------------------------------------
     * Memory
     *----------------------------------------------------------*/

    OP_LDB     = 0x10,
    OP_LDH     = 0x11,
    OP_LDW     = 0x12,

    OP_STB     = 0x13,
    OP_STH     = 0x14,
    OP_STW     = 0x15,

    /* 0x16 - 0x17 Reserved */

    /*----------------------------------------------------------
     * Arithmetic
     *----------------------------------------------------------*/

    OP_ADD     = 0x18,
    OP_ADDI    = 0x19,

    OP_SUB     = 0x1A,
    OP_SUBI    = 0x1B,

    OP_MUL     = 0x1C,
    OP_MULU    = 0x1D,

    OP_DIV     = 0x1E,
    OP_DIVU    = 0x1F,

    /*----------------------------------------------------------
     * Logic
     *----------------------------------------------------------*/

    OP_AND     = 0x20,
    OP_OR      = 0x21,
    OP_XOR     = 0x22,
    OP_NOT     = 0x23,

    OP_SHL     = 0x24,
    OP_SHR     = 0x25,
    OP_SAR     = 0x26,

    /* 0x27 Reserved */

    /*----------------------------------------------------------
     * Compare / Branch
     *----------------------------------------------------------*/

    OP_CMP     = 0x28,
    OP_CMPI    = 0x29,

    OP_JMP     = 0x2A,
    OP_JZ      = 0x2B,
    OP_JNZ     = 0x2C,

    /* 0x2D - 0x2F Reserved */

    /*----------------------------------------------------------
     * Stack / Call
     *----------------------------------------------------------*/

    OP_PUSH    = 0x30,
    OP_POP     = 0x31,

    OP_CALL    = 0x32,
    OP_RET     = 0x33,
    OP_LDWO    = 0x34,
    OP_STWO    = 0x35,
    OP_SEQ     = 0x36,
    OP_SNE     = 0x37,
    OP_SLT     = 0x38,
    OP_SLTU    = 0x39,
    OP_SLE     = 0x3A,
    OP_SLEU    = 0x3B,
    OP_ADDS    = 0x3C,
    OP_SUBS    = 0x3D
};

typedef struct {
    char name[64];
    uint32_t value;
} symbol_t;

typedef struct {
    char text[MAX_LINE];
    int line_number;
    uint32_t address;
} source_line_t;

static symbol_t symbols[MAX_SYMS];
static int symbol_count = 0;

static source_line_t source_lines[MAX_LINES];
static int source_line_count = 0;

/*
 * Flat-binary origin. .org changes logical addresses used for labels, but
 * does not emit padding bytes. It is intentionally restricted to one use
 * before the first emitted byte.
 */
static uint32_t assembly_origin = 0;
static int origin_seen = 0;

static void print_usage(FILE *stream, const char *program)
{
    fprintf(
        stream,
        "usage:\n"
        "  %s input.asm output.t32\n"
        "  %s [options] input.asm\n"
        "\n"
        "options:\n"
        "  -f, --format <format>   Output format: bin or obj\n"
        "  -o, --output <file>     Output file\n"
        "  -v, --verbose           Show selected format and paths\n"
        "      --version           Show version\n"
        "  -h, --help              Show this help\n",
        program,
        program
    );
}

static void fail_line(int line_number, const char *message)
{
    fprintf(stderr, "error:%d: %s\n", line_number, message);
    exit(EXIT_FAILURE);
}

static void fail_message(const char *message)
{
    fprintf(stderr, "%s: %s\n", T32_PRODUCT, message);
    exit(EXIT_FAILURE);
}

static int copy_text(char *destination, size_t size, const char *source)
{
    size_t length;

    if (!destination || size == 0 || !source)
        return 0;

    length = strlen(source);
    if (length >= size)
        return 0;

    memcpy(destination, source, length + 1);
    return 1;
}

static void trim(char *text)
{
    char *start = text;
    size_t length;

    while (*start && isspace((unsigned char)*start))
        ++start;

    if (start != text)
        memmove(text, start, strlen(start) + 1);

    length = strlen(text);

    while (length > 0 &&
           isspace((unsigned char)text[length - 1])) {
        text[--length] = '\0';
    }
}

static void strip_comment(char *text)
{
    int in_single_quote = 0;
    int in_double_quote = 0;
    int escaped = 0;
    char *cursor;

    for (cursor = text; *cursor; ++cursor) {
        if (escaped) {
            escaped = 0;
            continue;
        }

        if (*cursor == '\\' && (in_single_quote || in_double_quote)) {
            escaped = 1;
            continue;
        }

        if (*cursor == '\'' && !in_double_quote) {
            in_single_quote = !in_single_quote;
            continue;
        }

        if (*cursor == '"' && !in_single_quote) {
            in_double_quote = !in_double_quote;
            continue;
        }

        if (*cursor == ';' && !in_single_quote && !in_double_quote) {
            *cursor = '\0';
            return;
        }
    }
}

static int is_blank(const char *text)
{
    while (*text) {
        if (!isspace((unsigned char)*text))
            return 0;

        ++text;
    }

    return 1;
}

static void reset_assembler_state(void)
{
    symbol_count = 0;
    source_line_count = 0;
    assembly_origin = 0;
    origin_seen = 0;
    memset(symbols, 0, sizeof(symbols));
    memset(source_lines, 0, sizeof(source_lines));
}

static void add_symbol(
    const char *name,
    uint32_t value,
    int line_number
)
{
    int index;

    for (index = 0; index < symbol_count; ++index) {
        if (strcmp(symbols[index].name, name) == 0)
            fail_line(line_number, "duplicate symbol");
    }

    if (symbol_count >= MAX_SYMS)
        fail_line(line_number, "too many symbols");

    if (!copy_text(
            symbols[symbol_count].name,
            sizeof(symbols[symbol_count].name),
            name)) {
        fail_line(line_number, "symbol name is too long");
    }

    symbols[symbol_count].value = value;
    ++symbol_count;
}

static int find_symbol(const char *name, uint32_t *value)
{
    int index;

    for (index = 0; index < symbol_count; ++index) {
        if (strcmp(symbols[index].name, name) == 0) {
            *value = symbols[index].value;
            return 1;
        }
    }

    return 0;
}

static uint32_t parse_character_literal(
    const char *text,
    int line_number
)
{
    const unsigned char *cursor = (const unsigned char *)text;
    uint32_t value;

    if (*cursor++ != '\'')
        fail_line(line_number, "internal character literal error");

    if (*cursor == '\0')
        fail_line(line_number, "unterminated character literal");

    if (*cursor == '\\') {
        ++cursor;

        switch (*cursor) {
        case '0': value = 0x00u; break;
        case 'b': value = 0x08u; break;
        case 't': value = 0x09u; break;
        case 'n': value = 0x0au; break;
        case 'r': value = 0x0du; break;
        case '\'': value = 0x27u; break;
        case '\\': value = 0x5cu; break;
        case '\0':
            fail_line(line_number, "unterminated character escape");
            return 0;
        default:
            fail_line(line_number, "unknown character escape");
            return 0;
        }

        ++cursor;
    } else {
        value = *cursor++;
    }

    if (*cursor != '\'')
        fail_line(
            line_number,
            "character literal must contain exactly one character"
        );

    ++cursor;

    if (*cursor != '\0')
        fail_line(line_number, "unexpected text after character literal");

    return value;
}

static uint32_t parse_value(const char *text, int line_number)
{
    uint32_t symbol_value;
    char *end = NULL;
    unsigned long value;

    if (text[0] == '\'')
        return parse_character_literal(text, line_number);

    if (find_symbol(text, &symbol_value))
        return symbol_value;

    errno = 0;
    value = strtoul(text, &end, 0);

    if (errno == 0 &&
        end != text &&
        end &&
        *end == '\0' &&
        value <= 0xfffffffful) {
        return (uint32_t)value;
    }

    fail_line(line_number, "unknown value or symbol");
    return 0;
}

static int parse_register(const char *text, int line_number)
{
    char *end = NULL;
    long register_number;

    if ((text[0] != 'r' && text[0] != 'R') ||
        !isdigit((unsigned char)text[1])) {
        fail_line(line_number, "expected register r0-r15");
    }

    register_number = strtol(text + 1, &end, 10);

    if (!end ||
        *end != '\0' ||
        register_number < 0 ||
        register_number > 15) {
        fail_line(line_number, "register out of range");
    }

    return (int)register_number;
}


static int parse_special_register(const char *text, int line_number)
{
    {
        char lower[32];
        size_t i;
        size_t length = strlen(text);

        if (length >= sizeof(lower))
            fail_line(line_number, "special register name is too long");
        for (i = 0; i <= length; ++i)
            lower[i] = (char)tolower((unsigned char)text[i]);

        if (strcmp(lower, "status") == 0)
            return 0;
        if (strcmp(lower, "control") == 0)
            return 1;
        if (strcmp(lower, "vbr") == 0)
            return 2;
        if (strcmp(lower, "cause") == 0)
            return 3;
    }

    fail_line(line_number, "expected special register status, control, vbr, or cause");
    return 0;
}

static uint32_t encode_instruction(
    uint8_t opcode,
    uint8_t destination,
    uint8_t source_a,
    uint8_t source_b
)
{
    return
        ((uint32_t)opcode << 24) |
        ((uint32_t)destination << 20) |
        ((uint32_t)source_a << 16) |
        ((uint32_t)source_b << 12);
}

static void write_u32(FILE *output, uint32_t value)
{
    fputc((int)((value >> 0) & 0xffu), output);
    fputc((int)((value >> 8) & 0xffu), output);
    fputc((int)((value >> 16) & 0xffu), output);
    fputc((int)((value >> 24) & 0xffu), output);
}

static int tokenize(char *text, char *tokens[])
{
    int count = 0;
    char *cursor = text;

    while (*cursor) {
        int in_single_quote = 0;
        int in_double_quote = 0;
        int escaped = 0;

        while (*cursor &&
               (isspace((unsigned char)*cursor) ||
                *cursor == ',' ||
                *cursor == '[' ||
                *cursor == ']')) {
            ++cursor;
        }

        if (!*cursor)
            break;

        if (count >= MAX_TOKENS)
            break;

        tokens[count++] = cursor;

        while (*cursor) {
            if (escaped) {
                escaped = 0;
                ++cursor;
                continue;
            }

            if (*cursor == '\\' &&
                (in_single_quote || in_double_quote)) {
                escaped = 1;
                ++cursor;
                continue;
            }

            if (*cursor == '\'' && !in_double_quote) {
                in_single_quote = !in_single_quote;
                ++cursor;
                continue;
            }

            if (*cursor == '"' && !in_single_quote) {
                in_double_quote = !in_double_quote;
                ++cursor;
                continue;
            }

            if (!in_single_quote &&
                !in_double_quote &&
                (isspace((unsigned char)*cursor) ||
                 *cursor == ',' ||
                 *cursor == '[' ||
                 *cursor == ']')) {
                *cursor++ = '\0';
                break;
            }

            ++cursor;
        }
    }

    return count;
}



static uint32_t instruction_size(char *line, int line_number)
{
    char temporary[MAX_LINE];
    char *tokens[MAX_TOKENS];
    int count;

    if (!copy_text(temporary, sizeof(temporary), line))
        fail_line(line_number, "source line is too long");

    count = tokenize(temporary, tokens);

    if (count == 0)
        return 0;

    if (tokens[0][0] == '.') {
        if (strcmp(tokens[0], ".byte") == 0) {
            if (count < 2)
                fail_line(
                    line_number,
                    "usage: .byte VALUE [, VALUE ...]"
                );

            return (uint32_t)(count - 1);
        }

        if (strcmp(tokens[0], ".word") == 0)
            return 4;

        if (strcmp(tokens[0], ".ascii") == 0) {
            char *first_quote = strchr(line, '"');
            char *last_quote =
                first_quote ? strrchr(first_quote + 1, '"') : NULL;

            if (!first_quote ||
                !last_quote ||
                last_quote <= first_quote) {
                fail_line(line_number, "bad .ascii string");
            }

            return (uint32_t)(last_quote - first_quote - 1);
        }

        if (strcmp(tokens[0], ".equ") == 0 ||
            strcmp(tokens[0], ".org") == 0)
            return 0;

        fail_line(line_number, "unknown directive");
    }

    if (strcmp(tokens[0], "trap") == 0 ||
        strcmp(tokens[0], "movi") == 0 ||
        strcmp(tokens[0], "addi") == 0 ||
        strcmp(tokens[0], "subi") == 0 ||
        strcmp(tokens[0], "cmpi") == 0 ||
        strcmp(tokens[0], "jmp") == 0 ||
        strcmp(tokens[0], "jz") == 0 ||
        strcmp(tokens[0], "jnz") == 0 ||
        strcmp(tokens[0], "call") == 0) {
        return 8;
    }

    return 4;
}

static void first_pass(void)
{
    uint32_t program_counter = 0;
    int emitted_content = 0;
    int index;

    for (index = 0; index < source_line_count; ++index) {
        source_line_t *line = &source_lines[index];
        char buffer[MAX_LINE];
        char *colon;

        if (!copy_text(buffer, sizeof(buffer), line->text))
            fail_line(line->line_number, "source line is too long");

        trim(buffer);

        if (is_blank(buffer))
            continue;

        colon = strchr(buffer, ':');

        if (colon) {
            char *remainder;

            *colon = '\0';
            trim(buffer);
            add_symbol(buffer, program_counter, line->line_number);

            remainder = colon + 1;
            trim(remainder);

            if (is_blank(remainder)) {
                line->address = program_counter;
                continue;
            }

            if (!copy_text(line->text, sizeof(line->text), remainder))
                fail_line(line->line_number, "source line is too long");
        }

        line->address = program_counter;

        {
            char temporary[MAX_LINE];

            if (!copy_text(temporary, sizeof(temporary), line->text))
                fail_line(line->line_number, "source line is too long");

            trim(temporary);

            if (strncmp(temporary, ".equ", 4) == 0) {
                char *tokens[MAX_TOKENS];
                int count = tokenize(temporary, tokens);

                if (count != 3)
                    fail_line(
                        line->line_number,
                        "usage: .equ NAME VALUE"
                    );

                add_symbol(
                    tokens[1],
                    parse_value(tokens[2], line->line_number),
                    line->line_number
                );
                continue;
            }

            if (strncmp(temporary, ".org", 4) == 0) {
                char *tokens[MAX_TOKENS];
                int count = tokenize(temporary, tokens);

                if (count != 2)
                    fail_line(
                        line->line_number,
                        "usage: .org ADDRESS"
                    );

                if (origin_seen)
                    fail_line(
                        line->line_number,
                        ".org may appear only once"
                    );

                if (emitted_content)
                    fail_line(
                        line->line_number,
                        ".org must appear before code or data"
                    );

                assembly_origin =
                    parse_value(tokens[1], line->line_number);
                program_counter = assembly_origin;
                origin_seen = 1;
                line->address = program_counter;
                continue;
            }
        }

        program_counter +=
            instruction_size(line->text, line->line_number);
        emitted_content = 1;
    }
}

static void emit_ascii(
    FILE *output,
    char *line,
    int line_number
)
{
    char *first_quote = strchr(line, '"');
    char *last_quote =
        first_quote ? strrchr(first_quote + 1, '"') : NULL;
    char *cursor;

    if (!first_quote ||
        !last_quote ||
        last_quote <= first_quote) {
        fail_line(line_number, "bad .ascii string");
    }

    for (cursor = first_quote + 1;
         cursor < last_quote;
         ++cursor) {
        if (*cursor == '\\' && cursor + 1 < last_quote) {
            ++cursor;

            if (*cursor == 'n')
                fputc('\n', output);
            else if (*cursor == 'r')
                fputc('\r', output);
            else if (*cursor == 't')
                fputc('\t', output);
            else
                fputc((unsigned char)*cursor, output);
        } else {
            fputc((unsigned char)*cursor, output);
        }
    }
}


static void emit_instruction(
    FILE *output,
    char *tokens[],
    int count,
    int line_number
)
{
    const char *operation = tokens[0];

#define REQUIRE_COUNT(expected, usage_text) \
    do { if (count != (expected)) fail_line(line_number, (usage_text)); } while (0)

#define EMIT0(opcode_value) \
    write_u32(output, encode_instruction((opcode_value), 0, 0, 0))

#define EMIT_R(opcode_value, reg_a) \
    write_u32(output, encode_instruction((opcode_value), \
        (uint8_t)parse_register((reg_a), line_number), 0, 0))

#define EMIT_RA(opcode_value, reg_a) \
    write_u32(output, encode_instruction((opcode_value), 0, \
        (uint8_t)parse_register((reg_a), line_number), 0))

#define EMIT_RR(opcode_value, rd_text, ra_text) \
    write_u32(output, encode_instruction((opcode_value), \
        (uint8_t)parse_register((rd_text), line_number), \
        (uint8_t)parse_register((ra_text), line_number), 0))

#define EMIT_RRR(opcode_value, rd_text, ra_text, rb_text) \
    write_u32(output, encode_instruction((opcode_value), \
        (uint8_t)parse_register((rd_text), line_number), \
        (uint8_t)parse_register((ra_text), line_number), \
        (uint8_t)parse_register((rb_text), line_number)))

    if (strcmp(operation, "halt") == 0) {
        REQUIRE_COUNT(1, "usage: halt");
        EMIT0(OP_HALT);
    } else if (strcmp(operation, "nop") == 0) {
        REQUIRE_COUNT(1, "usage: nop");
        EMIT0(OP_NOP);
    } else if (strcmp(operation, "trap") == 0) {
        REQUIRE_COUNT(2, "usage: trap vector");
        EMIT0(OP_TRAP);
        write_u32(output, parse_value(tokens[1], line_number));
    } else if (strcmp(operation, "iret") == 0) {
        REQUIRE_COUNT(1, "usage: iret");
        EMIT0(OP_IRET);
    } else if (strcmp(operation, "svc") == 0) {
        REQUIRE_COUNT(1, "usage: svc");
        EMIT0(OP_SVC);
    } else if (strcmp(operation, "cpuid") == 0) {
        REQUIRE_COUNT(2, "usage: cpuid rd");
        EMIT_R(OP_CPUID, tokens[1]);
    } else if (strcmp(operation, "mrs") == 0) {
        REQUIRE_COUNT(3, "usage: mrs rd, special");
        write_u32(output, encode_instruction(
            OP_MRS,
            (uint8_t)parse_register(tokens[1], line_number),
            (uint8_t)parse_special_register(tokens[2], line_number),
            0));
    } else if (strcmp(operation, "msr") == 0) {
        REQUIRE_COUNT(3, "usage: msr special, ra");
        write_u32(output, encode_instruction(
            OP_MSR,
            (uint8_t)parse_special_register(tokens[1], line_number),
            (uint8_t)parse_register(tokens[2], line_number),
            0));

    } else if (strcmp(operation, "mov") == 0) {
        REQUIRE_COUNT(3, "usage: mov rd, ra");
        EMIT_RR(OP_MOV, tokens[1], tokens[2]);
    } else if (strcmp(operation, "movi") == 0) {
        REQUIRE_COUNT(3, "usage: movi rd, imm32");
        EMIT_R(OP_MOVI, tokens[1]);
        write_u32(output, parse_value(tokens[2], line_number));

    } else if (strcmp(operation, "ldwo") == 0 || strcmp(operation, "stwo") == 0 ||
               strcmp(operation, "adds") == 0 || strcmp(operation, "subs") == 0) {
        uint8_t code = !strcmp(operation,"ldwo")?OP_LDWO:!strcmp(operation,"stwo")?OP_STWO:
                       !strcmp(operation,"adds")?OP_ADDS:OP_SUBS;
        uint32_t imm;
        REQUIRE_COUNT(4, "usage: ldwo/stwo/adds/subs rd, ra, signed_imm12");
        imm = parse_value(tokens[3], line_number);
        if (!(imm <= 2047u || imm >= 0xfffff800u))
            fail_line(line_number, "signed immediate must fit -2048..2047");
        write_u32(output, encode_instruction(code,
            (uint8_t)parse_register(tokens[1],line_number),
            (uint8_t)parse_register(tokens[2],line_number),0) | (imm & 0xfffu));
    } else if (!strcmp(operation,"seq") || !strcmp(operation,"sne") ||
               !strcmp(operation,"slt") || !strcmp(operation,"sltu") ||
               !strcmp(operation,"sle") || !strcmp(operation,"sleu")) {
        uint8_t code = !strcmp(operation,"seq")?OP_SEQ:!strcmp(operation,"sne")?OP_SNE:
                       !strcmp(operation,"slt")?OP_SLT:!strcmp(operation,"sltu")?OP_SLTU:
                       !strcmp(operation,"sle")?OP_SLE:OP_SLEU;
        REQUIRE_COUNT(4, "usage: comparison rd, ra, rb");
        EMIT_RRR(code,tokens[1],tokens[2],tokens[3]);
    } else if (strcmp(operation, "ldb") == 0) {
        REQUIRE_COUNT(3, "usage: ldb rd, [ra]");
        EMIT_RR(OP_LDB, tokens[1], tokens[2]);
    } else if (strcmp(operation, "ldh") == 0) {
        REQUIRE_COUNT(3, "usage: ldh rd, [ra]");
        EMIT_RR(OP_LDH, tokens[1], tokens[2]);
    } else if (strcmp(operation, "ldw") == 0) {
        REQUIRE_COUNT(3, "usage: ldw rd, [ra]");
        EMIT_RR(OP_LDW, tokens[1], tokens[2]);
    } else if (strcmp(operation, "stb") == 0) {
        REQUIRE_COUNT(3, "usage: stb rb, [ra]");
        write_u32(output, encode_instruction(
            OP_STB, 0,
            (uint8_t)parse_register(tokens[2], line_number),
            (uint8_t)parse_register(tokens[1], line_number)));
    } else if (strcmp(operation, "sth") == 0) {
        REQUIRE_COUNT(3, "usage: sth rb, [ra]");
        write_u32(output, encode_instruction(
            OP_STH, 0,
            (uint8_t)parse_register(tokens[2], line_number),
            (uint8_t)parse_register(tokens[1], line_number)));
    } else if (strcmp(operation, "stw") == 0) {
        REQUIRE_COUNT(3, "usage: stw rb, [ra]");
        write_u32(output, encode_instruction(
            OP_STW, 0,
            (uint8_t)parse_register(tokens[2], line_number),
            (uint8_t)parse_register(tokens[1], line_number)));

    } else if (strcmp(operation, "add") == 0) {
        REQUIRE_COUNT(4, "usage: add rd, ra, rb");
        EMIT_RRR(OP_ADD, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "addi") == 0) {
        REQUIRE_COUNT(4, "usage: addi rd, ra, imm32");
        EMIT_RR(OP_ADDI, tokens[1], tokens[2]);
        write_u32(output, parse_value(tokens[3], line_number));
    } else if (strcmp(operation, "sub") == 0) {
        REQUIRE_COUNT(4, "usage: sub rd, ra, rb");
        EMIT_RRR(OP_SUB, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "subi") == 0) {
        REQUIRE_COUNT(4, "usage: subi rd, ra, imm32");
        EMIT_RR(OP_SUBI, tokens[1], tokens[2]);
        write_u32(output, parse_value(tokens[3], line_number));
    } else if (strcmp(operation, "mul") == 0) {
        REQUIRE_COUNT(4, "usage: mul rd, ra, rb");
        EMIT_RRR(OP_MUL, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "mulu") == 0) {
        REQUIRE_COUNT(4, "usage: mulu rd, ra, rb");
        EMIT_RRR(OP_MULU, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "div") == 0) {
        REQUIRE_COUNT(4, "usage: div rd, ra, rb");
        EMIT_RRR(OP_DIV, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "divu") == 0) {
        REQUIRE_COUNT(4, "usage: divu rd, ra, rb");
        EMIT_RRR(OP_DIVU, tokens[1], tokens[2], tokens[3]);

    } else if (strcmp(operation, "and") == 0) {
        REQUIRE_COUNT(4, "usage: and rd, ra, rb");
        EMIT_RRR(OP_AND, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "or") == 0) {
        REQUIRE_COUNT(4, "usage: or rd, ra, rb");
        EMIT_RRR(OP_OR, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "xor") == 0) {
        REQUIRE_COUNT(4, "usage: xor rd, ra, rb");
        EMIT_RRR(OP_XOR, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "not") == 0) {
        REQUIRE_COUNT(3, "usage: not rd, ra");
        EMIT_RR(OP_NOT, tokens[1], tokens[2]);
    } else if (strcmp(operation, "shl") == 0) {
        REQUIRE_COUNT(4, "usage: shl rd, ra, rb");
        EMIT_RRR(OP_SHL, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "shr") == 0) {
        REQUIRE_COUNT(4, "usage: shr rd, ra, rb");
        EMIT_RRR(OP_SHR, tokens[1], tokens[2], tokens[3]);
    } else if (strcmp(operation, "sar") == 0) {
        REQUIRE_COUNT(4, "usage: sar rd, ra, rb");
        EMIT_RRR(OP_SAR, tokens[1], tokens[2], tokens[3]);

    } else if (strcmp(operation, "cmp") == 0) {
        REQUIRE_COUNT(3, "usage: cmp ra, rb");
        write_u32(output, encode_instruction(
            OP_CMP, 0,
            (uint8_t)parse_register(tokens[1], line_number),
            (uint8_t)parse_register(tokens[2], line_number)));
    } else if (strcmp(operation, "cmpi") == 0) {
        REQUIRE_COUNT(3, "usage: cmpi ra, imm32");
        EMIT_RA(OP_CMPI, tokens[1]);
        write_u32(output, parse_value(tokens[2], line_number));
    } else if (strcmp(operation, "jmp") == 0) {
        REQUIRE_COUNT(2, "usage: jmp target");
        EMIT0(OP_JMP);
        write_u32(output, parse_value(tokens[1], line_number));
    } else if (strcmp(operation, "jz") == 0) {
        REQUIRE_COUNT(3, "usage: jz ra, target");
        EMIT_RA(OP_JZ, tokens[1]);
        write_u32(output, parse_value(tokens[2], line_number));
    } else if (strcmp(operation, "jnz") == 0) {
        REQUIRE_COUNT(3, "usage: jnz ra, target");
        EMIT_RA(OP_JNZ, tokens[1]);
        write_u32(output, parse_value(tokens[2], line_number));

    } else if (strcmp(operation, "push") == 0) {
        REQUIRE_COUNT(2, "usage: push ra");
        EMIT_RA(OP_PUSH, tokens[1]);
    } else if (strcmp(operation, "pop") == 0) {
        REQUIRE_COUNT(2, "usage: pop rd");
        EMIT_R(OP_POP, tokens[1]);
    } else if (strcmp(operation, "call") == 0) {
        REQUIRE_COUNT(2, "usage: call target");
        EMIT0(OP_CALL);
        write_u32(output, parse_value(tokens[1], line_number));
    } else if (strcmp(operation, "ret") == 0) {
        REQUIRE_COUNT(1, "usage: ret");
        EMIT0(OP_RET);
    } else {
        fail_line(line_number, "unknown instruction");
    }

#undef EMIT_RRR
#undef EMIT_RR
#undef EMIT_RA
#undef EMIT_R
#undef EMIT0
#undef REQUIRE_COUNT
}

static void second_pass_binary(FILE *output)
{
    int index;

    for (index = 0; index < source_line_count; ++index) {
        source_line_t *line = &source_lines[index];
        char buffer[MAX_LINE];
        char temporary[MAX_LINE];
        char *tokens[MAX_TOKENS];
        char *colon;
        int count;

        if (!copy_text(buffer, sizeof(buffer), line->text))
            fail_line(line->line_number, "source line is too long");

        trim(buffer);

        if (is_blank(buffer))
            continue;

        colon = strchr(buffer, ':');

        if (colon) {
            char *remainder = colon + 1;

            trim(remainder);

            if (is_blank(remainder))
                continue;

            memmove(buffer, remainder, strlen(remainder) + 1);
        }

        if (!copy_text(temporary, sizeof(temporary), buffer))
            fail_line(line->line_number, "source line is too long");

        count = tokenize(temporary, tokens);

        if (count == 0)
            continue;

        if (tokens[0][0] == '.') {
            if (strcmp(tokens[0], ".equ") == 0 ||
                strcmp(tokens[0], ".org") == 0) {
                continue;
            } else if (strcmp(tokens[0], ".byte") == 0) {
                int token_index;

                if (count < 2) {
                    fail_line(
                        line->line_number,
                        "usage: .byte VALUE [, VALUE ...]"
                    );
                }

                for (token_index = 1; token_index < count; ++token_index) {
                    uint32_t value;

                    if (tokens[token_index][0] == '-') {
                        fail_line(
                            line->line_number,
                            ".byte value must be between 0 and 255"
                        );
                    }

                    value = parse_value(
                        tokens[token_index],
                        line->line_number
                    );

                    if (value > 0xffu) {
                        fail_line(
                            line->line_number,
                            ".byte value must be between 0 and 255"
                        );
                    }

                    fputc((int)value, output);
                }
                continue;
            } else if (strcmp(tokens[0], ".word") == 0) {
                if (count != 2)
                    fail_line(line->line_number, "usage: .word VALUE");

                write_u32(
                    output,
                    parse_value(tokens[1], line->line_number)
                );
                continue;
            } else if (strcmp(tokens[0], ".ascii") == 0) {
                emit_ascii(output, buffer, line->line_number);
                continue;
            }

            fail_line(line->line_number, "unknown directive");
        }

        emit_instruction(
            output,
            tokens,
            count,
            line->line_number
        );
    }
}


/* -------------------------------------------------------------------------
 * T32OBJ v1 relocatable-object support.
 *
 * This path is intentionally separate from the established flat-binary
 * passes.  FORMAT_BIN therefore retains its existing behavior.
 * ------------------------------------------------------------------------- */

#define OBJ_MAX_SYMBOLS 4096
#define OBJ_MAX_RELOCS  32768
#define OBJ_MAX_SECTION_BYTES (4u * 1024u * 1024u)

#define OBJ_SEC_TEXT 1u
#define OBJ_SEC_DATA 2u
#define OBJ_SEC_BSS  3u

#define OBJ_BIND_LOCAL  0u
#define OBJ_BIND_GLOBAL 1u

#define OBJ_SYM_NOTYPE   0u
#define OBJ_SYM_FUNCTION 1u
#define OBJ_SYM_OBJECT   2u

#define OBJ_RELOC_ABS32    1u
#define OBJ_RELOC_TARGET32 2u
#define OBJ_RELOC_ADDR32   3u

typedef struct {
    char name[64];
    uint32_t section_index;
    uint32_t value;
    uint32_t size;
    uint8_t binding;
    uint8_t type;
    int defined;
    int declared_extern;
} obj_symbol_t;

typedef struct {
    uint32_t section_index;
    uint32_t offset;
    uint32_t symbol_index;
    uint32_t type;
    int32_t addend;
} obj_reloc_t;

typedef struct {
    const char *name;
    uint32_t type;
    uint32_t flags;
    uint32_t alignment;
    uint8_t *bytes;
    uint32_t size;
    uint32_t capacity;
} obj_section_t;

static obj_symbol_t obj_symbols[OBJ_MAX_SYMBOLS];
static uint32_t obj_symbol_count;
static obj_reloc_t obj_relocs[OBJ_MAX_RELOCS];
static uint32_t obj_reloc_count;
static obj_section_t obj_sections[4];
static uint32_t obj_current_section;

static void obj_write_u16(FILE *output, uint16_t value)
{
    fputc((int)(value & 0xffu), output);
    fputc((int)((value >> 8) & 0xffu), output);
}

static void obj_write_u32(FILE *output, uint32_t value)
{
    write_u32(output, value);
}

static void obj_section_reserve(obj_section_t *section, uint32_t needed)
{
    uint32_t capacity;
    uint8_t *replacement;

    if (needed <= section->capacity)
        return;
    if (needed > OBJ_MAX_SECTION_BYTES)
        fail_message("object section exceeds size limit");

    capacity = section->capacity ? section->capacity : 256u;
    while (capacity < needed) {
        if (capacity > OBJ_MAX_SECTION_BYTES / 2u)
            capacity = OBJ_MAX_SECTION_BYTES;
        else
            capacity *= 2u;
    }

    replacement = (uint8_t *)realloc(section->bytes, capacity);
    if (!replacement)
        fail_message("out of memory while building object section");
    memset(replacement + section->capacity, 0, capacity - section->capacity);
    section->bytes = replacement;
    section->capacity = capacity;
}

static void obj_emit_byte(uint32_t section_index, uint8_t value)
{
    obj_section_t *section = &obj_sections[section_index];
    if (section_index == OBJ_SEC_BSS) {
        section->size += 1u;
        return;
    }
    obj_section_reserve(section, section->size + 1u);
    section->bytes[section->size++] = value;
}

static void obj_emit_u32(uint32_t section_index, uint32_t value)
{
    obj_emit_byte(section_index, (uint8_t)(value & 0xffu));
    obj_emit_byte(section_index, (uint8_t)((value >> 8) & 0xffu));
    obj_emit_byte(section_index, (uint8_t)((value >> 16) & 0xffu));
    obj_emit_byte(section_index, (uint8_t)((value >> 24) & 0xffu));
}

static int obj_find_symbol_index(const char *name)
{
    uint32_t index;
    for (index = 0; index < obj_symbol_count; ++index) {
        if (strcmp(obj_symbols[index].name, name) == 0)
            return (int)index;
    }
    return -1;
}

static uint32_t obj_get_symbol(const char *name, int line_number)
{
    int found = obj_find_symbol_index(name);
    obj_symbol_t *symbol;
    if (found >= 0)
        return (uint32_t)found;
    if (obj_symbol_count >= OBJ_MAX_SYMBOLS)
        fail_line(line_number, "too many object symbols");
    symbol = &obj_symbols[obj_symbol_count];
    memset(symbol, 0, sizeof(*symbol));
    if (!copy_text(symbol->name, sizeof(symbol->name), name))
        fail_line(line_number, "symbol name is too long");
    return obj_symbol_count++;
}

static void obj_define_symbol(const char *name, uint32_t section_index,
                              uint32_t value, int line_number)
{
    uint32_t index = obj_get_symbol(name, line_number);
    obj_symbol_t *symbol = &obj_symbols[index];
    if (symbol->defined)
        fail_line(line_number, "duplicate symbol");
    symbol->section_index = section_index;
    symbol->value = value;
    symbol->defined = 1;
}

static void obj_mark_global(const char *name, int line_number)
{
    uint32_t index = obj_get_symbol(name, line_number);
    obj_symbols[index].binding = OBJ_BIND_GLOBAL;
}

static void obj_mark_extern(const char *name, int line_number)
{
    uint32_t index = obj_get_symbol(name, line_number);
    obj_symbols[index].binding = OBJ_BIND_GLOBAL;
    obj_symbols[index].declared_extern = 1;
}

static uint32_t obj_section_from_name(const char *name, int line_number)
{
    if (strcmp(name, ".text") == 0) return OBJ_SEC_TEXT;
    if (strcmp(name, ".data") == 0) return OBJ_SEC_DATA;
    if (strcmp(name, ".bss") == 0) return OBJ_SEC_BSS;
    fail_line(line_number, "unknown object section");
    return 0;
}

static uint32_t obj_align_value(uint32_t value, uint32_t alignment,
                                int line_number)
{
    if (alignment == 0 || (alignment & (alignment - 1u)) != 0)
        fail_line(line_number, "alignment must be a positive power of two");
    return (value + alignment - 1u) & ~(alignment - 1u);
}

static int obj_parse_numeric(const char *text, uint32_t *value)
{
    char *end = NULL;
    unsigned long parsed;
    if (text[0] == '\'') {
        *value = parse_character_literal(text, 0);
        return 1;
    }
    if (text[0] == '-')
        return 0;
    errno = 0;
    parsed = strtoul(text, &end, 0);
    if (errno == 0 && end != text && *end == '\0' && parsed <= 0xfffffffful) {
        *value = (uint32_t)parsed;
        return 1;
    }
    return 0;
}

static void obj_add_reloc(uint32_t section_index, uint32_t offset,
                          uint32_t symbol_index, uint32_t type, int32_t addend,
                          int line_number)
{
    obj_reloc_t *reloc;
    if (obj_reloc_count >= OBJ_MAX_RELOCS)
        fail_line(line_number, "too many relocations");
    reloc = &obj_relocs[obj_reloc_count++];
    reloc->section_index = section_index;
    reloc->offset = offset;
    reloc->symbol_index = symbol_index;
    reloc->type = type;
    reloc->addend = addend;
}

static void obj_emit_value_or_reloc(const char *text, uint32_t reloc_type,
                                    int line_number)
{
    uint32_t value;
    int symbol_index;
    if (obj_parse_numeric(text, &value)) {
        obj_emit_u32(obj_current_section, value);
        return;
    }
    symbol_index = obj_find_symbol_index(text);
    if (symbol_index < 0)
        fail_line(line_number, "undefined symbol; use .extern for external references");
    obj_add_reloc(obj_current_section, obj_sections[obj_current_section].size,
                  (uint32_t)symbol_index, reloc_type, 0, line_number);
    obj_emit_u32(obj_current_section, 0);
}

static uint32_t obj_ascii_size(const char *line, int line_number)
{
    char *first = strchr(line, '"');
    char *last = first ? strrchr(first + 1, '"') : NULL;
    if (!first || !last || last <= first)
        fail_line(line_number, "bad .ascii string");
    return (uint32_t)(last - first - 1);
}

static void obj_reset(void)
{
    uint32_t i;
    for (i = 0; i < 4; ++i) free(obj_sections[i].bytes);
    memset(obj_sections, 0, sizeof(obj_sections));
    memset(obj_symbols, 0, sizeof(obj_symbols));
    memset(obj_relocs, 0, sizeof(obj_relocs));
    obj_symbol_count = 1; /* null symbol */
    obj_reloc_count = 0;
    obj_current_section = OBJ_SEC_TEXT;
    obj_sections[OBJ_SEC_TEXT].name = ".text";
    obj_sections[OBJ_SEC_TEXT].type = 1;
    obj_sections[OBJ_SEC_TEXT].flags = 0x3;
    obj_sections[OBJ_SEC_TEXT].alignment = 4;
    obj_sections[OBJ_SEC_DATA].name = ".data";
    obj_sections[OBJ_SEC_DATA].type = 1;
    obj_sections[OBJ_SEC_DATA].flags = 0x5;
    obj_sections[OBJ_SEC_DATA].alignment = 1;
    obj_sections[OBJ_SEC_BSS].name = ".bss";
    obj_sections[OBJ_SEC_BSS].type = 2;
    obj_sections[OBJ_SEC_BSS].flags = 0x5;
    obj_sections[OBJ_SEC_BSS].alignment = 4;
}

static void obj_first_pass(void)
{
    int index;
    obj_reset();
    for (index = 0; index < source_line_count; ++index) {
        source_line_t *line = &source_lines[index];
        char buffer[MAX_LINE], temporary[MAX_LINE];
        char *tokens[MAX_TOKENS], *colon;
        int count;
        if (!copy_text(buffer, sizeof(buffer), line->text))
            fail_line(line->line_number, "source line is too long");
        trim(buffer);
        colon = strchr(buffer, ':');
        if (colon) {
            char *remainder;
            *colon = '\0'; trim(buffer);
            obj_define_symbol(buffer, obj_current_section,
                              obj_sections[obj_current_section].size,
                              line->line_number);
            remainder = colon + 1; trim(remainder);
            if (is_blank(remainder)) continue;
            memmove(buffer, remainder, strlen(remainder) + 1);
        }
        if (!copy_text(temporary, sizeof(temporary), buffer))
            fail_line(line->line_number, "source line is too long");
        count = tokenize(temporary, tokens);
        if (!count) continue;
        if (strcmp(tokens[0], ".section") == 0) {
            if (count != 2) fail_line(line->line_number, "usage: .section NAME");
            obj_current_section = obj_section_from_name(tokens[1], line->line_number);
            continue;
        }
        if (strcmp(tokens[0], ".global") == 0) {
            if (count != 2) fail_line(line->line_number, "usage: .global NAME");
            obj_mark_global(tokens[1], line->line_number); continue;
        }
        if (strcmp(tokens[0], ".extern") == 0) {
            if (count != 2) fail_line(line->line_number, "usage: .extern NAME");
            obj_mark_extern(tokens[1], line->line_number); continue;
        }
        if (strcmp(tokens[0], ".align") == 0) {
            uint32_t alignment;
            if (count != 2 || !obj_parse_numeric(tokens[1], &alignment))
                fail_line(line->line_number, "usage: .align POWER_OF_TWO");
            obj_sections[obj_current_section].size = obj_align_value(
                obj_sections[obj_current_section].size, alignment, line->line_number);
            if (alignment > obj_sections[obj_current_section].alignment)
                obj_sections[obj_current_section].alignment = alignment;
            continue;
        }
        if (strcmp(tokens[0], ".org") == 0)
            fail_line(line->line_number, ".org is not valid with -f obj");
        if (strcmp(tokens[0], ".equ") == 0) {
            uint32_t value, si;
            if (count != 3 || !obj_parse_numeric(tokens[2], &value))
                fail_line(line->line_number, "object .equ requires a numeric value");
            si = obj_get_symbol(tokens[1], line->line_number);
            if (obj_symbols[si].defined) fail_line(line->line_number, "duplicate symbol");
            obj_symbols[si].defined = 1;
            obj_symbols[si].section_index = 0xffffffffu;
            obj_symbols[si].value = value;
            continue;
        }
        if (strcmp(tokens[0], ".byte") == 0) {
            if (count < 2) fail_line(line->line_number, "usage: .byte VALUE [, VALUE ...]");
            obj_sections[obj_current_section].size += (uint32_t)(count - 1); continue;
        }
        if (strcmp(tokens[0], ".word") == 0) {
            if (count != 2) fail_line(line->line_number, "usage: .word VALUE");
            obj_sections[obj_current_section].size += 4u; continue;
        }
        if (strcmp(tokens[0], ".ascii") == 0) {
            obj_sections[obj_current_section].size += obj_ascii_size(buffer, line->line_number); continue;
        }
        if (tokens[0][0] == '.') fail_line(line->line_number, "unknown directive");
        obj_sections[obj_current_section].size += instruction_size(buffer, line->line_number);
    }
    for (index = 1; index < (int)obj_symbol_count; ++index) {
        obj_symbol_t *s = &obj_symbols[index];
        if (!s->defined && !s->declared_extern)
            fail_message("object contains undeclared undefined symbol");
        if (s->declared_extern && s->defined)
            s->declared_extern = 0;
    }
    /* Rewind sizes for second-pass emission while keeping capacities absent. */
    for (index = 1; index <= 3; ++index) obj_sections[index].size = 0;
}

static void obj_emit_ascii_line(const char *line, int line_number)
{
    const char *first = strchr(line, '"');
    const char *last = first ? strrchr(first + 1, '"') : NULL;
    const char *p;
    if (!first || !last || last <= first) fail_line(line_number, "bad .ascii string");
    for (p = first + 1; p < last; ++p) {
        if (*p == '\\' && p + 1 < last) {
            ++p;
            if (*p == 'n') obj_emit_byte(obj_current_section, '\n');
            else if (*p == 'r') obj_emit_byte(obj_current_section, '\r');
            else if (*p == 't') obj_emit_byte(obj_current_section, '\t');
            else obj_emit_byte(obj_current_section, (uint8_t)*p);
        } else obj_emit_byte(obj_current_section, (uint8_t)*p);
    }
}

static void obj_emit_instruction_line(char *tokens[], int count, int line_number)
{
    const char *op=tokens[0];
#define OREQ(n,msg) do { if(count!=(n)) fail_line(line_number,(msg)); } while(0)
#define O0(code) obj_emit_u32(obj_current_section, encode_instruction((code),0,0,0))
#define OR(code,a) obj_emit_u32(obj_current_section, encode_instruction((code),(uint8_t)parse_register((a),line_number),0,0))
#define OA(code,a) obj_emit_u32(obj_current_section, encode_instruction((code),0,(uint8_t)parse_register((a),line_number),0))
#define ORR(code,d,a) obj_emit_u32(obj_current_section, encode_instruction((code),(uint8_t)parse_register((d),line_number),(uint8_t)parse_register((a),line_number),0))
#define ORRR(code,d,a,b) obj_emit_u32(obj_current_section, encode_instruction((code),(uint8_t)parse_register((d),line_number),(uint8_t)parse_register((a),line_number),(uint8_t)parse_register((b),line_number)))
    if(!strcmp(op,"halt")){OREQ(1,"usage: halt");O0(OP_HALT);}
    else if(!strcmp(op,"nop")){OREQ(1,"usage: nop");O0(OP_NOP);}
    else if(!strcmp(op,"iret")){OREQ(1,"usage: iret");O0(OP_IRET);}
    else if(!strcmp(op,"svc")){OREQ(1,"usage: svc");O0(OP_SVC);}
    else if(!strcmp(op,"ret")){OREQ(1,"usage: ret");O0(OP_RET);}
    else if(!strcmp(op,"cpuid")){OREQ(2,"usage: cpuid rd");OR(OP_CPUID,tokens[1]);}
    else if(!strcmp(op,"mrs")){OREQ(3,"usage: mrs rd, special");obj_emit_u32(obj_current_section,encode_instruction(OP_MRS,(uint8_t)parse_register(tokens[1],line_number),(uint8_t)parse_special_register(tokens[2],line_number),0));}
    else if(!strcmp(op,"msr")){OREQ(3,"usage: msr special, ra");obj_emit_u32(obj_current_section,encode_instruction(OP_MSR,(uint8_t)parse_special_register(tokens[1],line_number),(uint8_t)parse_register(tokens[2],line_number),0));}
    else if(!strcmp(op,"push")){OREQ(2,"usage: push ra");OA(OP_PUSH,tokens[1]);}
    else if(!strcmp(op,"pop")){OREQ(2,"usage: pop rd");OR(OP_POP,tokens[1]);}
    else if(!strcmp(op,"mov")){OREQ(3,"usage: mov rd, ra");ORR(OP_MOV,tokens[1],tokens[2]);}
    else if(!strcmp(op,"ldwo")||!strcmp(op,"stwo")||!strcmp(op,"adds")||!strcmp(op,"subs")){
        uint8_t code=!strcmp(op,"ldwo")?OP_LDWO:!strcmp(op,"stwo")?OP_STWO:!strcmp(op,"adds")?OP_ADDS:OP_SUBS;
        uint32_t imm;
        OREQ(4,"usage: ldwo/stwo/adds/subs rd, ra, signed_imm12");
        if(tokens[3][0]=='-') {
            char *end; long v=strtol(tokens[3],&end,0);
            if(end==tokens[3]||*end||v < -2048L)fail_line(line_number,"signed immediate must fit -2048..2047");
            imm=(uint32_t)v;
        } else if(!obj_parse_numeric(tokens[3],&imm))fail_line(line_number,"signed immediate must be numeric");
        if(!(imm<=2047u||imm>=0xfffff800u))fail_line(line_number,"signed immediate must fit -2048..2047");
        obj_emit_u32(obj_current_section,encode_instruction(code,
            (uint8_t)parse_register(tokens[1],line_number),
            (uint8_t)parse_register(tokens[2],line_number),0)|(imm&0xfffu));
    }
    else if(!strcmp(op,"seq")||!strcmp(op,"sne")||!strcmp(op,"slt")||!strcmp(op,"sltu")||!strcmp(op,"sle")||!strcmp(op,"sleu")){
        uint8_t code=!strcmp(op,"seq")?OP_SEQ:!strcmp(op,"sne")?OP_SNE:!strcmp(op,"slt")?OP_SLT:!strcmp(op,"sltu")?OP_SLTU:!strcmp(op,"sle")?OP_SLE:OP_SLEU;
        OREQ(4,"usage: comparison rd, ra, rb");ORRR(code,tokens[1],tokens[2],tokens[3]);
    }
    else if(!strcmp(op,"ldb")){OREQ(3,"usage: ldb rd, [ra]");ORR(OP_LDB,tokens[1],tokens[2]);}
    else if(!strcmp(op,"ldh")){OREQ(3,"usage: ldh rd, [ra]");ORR(OP_LDH,tokens[1],tokens[2]);}
    else if(!strcmp(op,"ldw")){OREQ(3,"usage: ldw rd, [ra]");ORR(OP_LDW,tokens[1],tokens[2]);}
    else if(!strcmp(op,"stb")||!strcmp(op,"sth")||!strcmp(op,"stw")){
        uint8_t code=!strcmp(op,"stb")?OP_STB:(!strcmp(op,"sth")?OP_STH:OP_STW);
        OREQ(3,"usage: stX rb, [ra]");
        obj_emit_u32(obj_current_section,encode_instruction(code,0,(uint8_t)parse_register(tokens[2],line_number),(uint8_t)parse_register(tokens[1],line_number)));
    }
    else if(!strcmp(op,"add")||!strcmp(op,"sub")||!strcmp(op,"mul")||!strcmp(op,"mulu")||!strcmp(op,"div")||!strcmp(op,"divu")||!strcmp(op,"and")||!strcmp(op,"or")||!strcmp(op,"xor")||!strcmp(op,"shl")||!strcmp(op,"shr")||!strcmp(op,"sar")){
        uint8_t code=!strcmp(op,"add")?OP_ADD:!strcmp(op,"sub")?OP_SUB:!strcmp(op,"mul")?OP_MUL:!strcmp(op,"mulu")?OP_MULU:!strcmp(op,"div")?OP_DIV:!strcmp(op,"divu")?OP_DIVU:!strcmp(op,"and")?OP_AND:!strcmp(op,"or")?OP_OR:!strcmp(op,"xor")?OP_XOR:!strcmp(op,"shl")?OP_SHL:!strcmp(op,"shr")?OP_SHR:OP_SAR;
        OREQ(4,"usage: operation rd, ra, rb"); ORRR(code,tokens[1],tokens[2],tokens[3]);
    }
    else if(!strcmp(op,"not")){OREQ(3,"usage: not rd, ra");ORR(OP_NOT,tokens[1],tokens[2]);}
    else if(!strcmp(op,"cmp")){OREQ(3,"usage: cmp ra, rb");obj_emit_u32(obj_current_section,encode_instruction(OP_CMP,0,(uint8_t)parse_register(tokens[1],line_number),(uint8_t)parse_register(tokens[2],line_number)));}
    else if(!strcmp(op,"movi")){OREQ(3,"usage: movi rd, imm32");OR(OP_MOVI,tokens[1]);obj_emit_value_or_reloc(tokens[2],OBJ_RELOC_ADDR32,line_number);}
    else if(!strcmp(op,"trap")){OREQ(2,"usage: trap vector");O0(OP_TRAP);obj_emit_value_or_reloc(tokens[1],OBJ_RELOC_ABS32,line_number);}
    else if(!strcmp(op,"addi")||!strcmp(op,"subi")){OREQ(4,"usage: addi/subi rd, ra, imm32");ORR(!strcmp(op,"addi")?OP_ADDI:OP_SUBI,tokens[1],tokens[2]);obj_emit_value_or_reloc(tokens[3],OBJ_RELOC_ABS32,line_number);}
    else if(!strcmp(op,"cmpi")){OREQ(3,"usage: cmpi ra, imm32");OA(OP_CMPI,tokens[1]);obj_emit_value_or_reloc(tokens[2],OBJ_RELOC_ABS32,line_number);}
    else if(!strcmp(op,"jmp")){OREQ(2,"usage: jmp target");O0(OP_JMP);obj_emit_value_or_reloc(tokens[1],OBJ_RELOC_TARGET32,line_number);}
    else if(!strcmp(op,"jz")||!strcmp(op,"jnz")){OREQ(3,"usage: jz/jnz ra, target");OA(!strcmp(op,"jz")?OP_JZ:OP_JNZ,tokens[1]);obj_emit_value_or_reloc(tokens[2],OBJ_RELOC_TARGET32,line_number);}
    else if(!strcmp(op,"call")){OREQ(2,"usage: call target");O0(OP_CALL);obj_emit_value_or_reloc(tokens[1],OBJ_RELOC_TARGET32,line_number);}
    else fail_line(line_number,"unknown instruction");
#undef OREQ
#undef O0
#undef OR
#undef OA
#undef ORR
#undef ORRR
}

static void obj_second_pass(void)
{
    int index;
    obj_current_section=OBJ_SEC_TEXT;
    for(index=0;index<source_line_count;++index){
        source_line_t *line=&source_lines[index]; char buffer[MAX_LINE],temp[MAX_LINE];
        char *tokens[MAX_TOKENS],*colon; int count;
        copy_text(buffer,sizeof(buffer),line->text); trim(buffer);
        colon=strchr(buffer,':');
        if(colon){char *r=colon+1;trim(r);if(is_blank(r))continue;memmove(buffer,r,strlen(r)+1);}
        copy_text(temp,sizeof(temp),buffer); count=tokenize(temp,tokens); if(!count)continue;
        if(!strcmp(tokens[0],".section")){obj_current_section=obj_section_from_name(tokens[1],line->line_number);continue;}
        if(!strcmp(tokens[0],".global")||!strcmp(tokens[0],".extern")||!strcmp(tokens[0],".equ"))continue;
        if(!strcmp(tokens[0],".align")){uint32_t a,v;obj_parse_numeric(tokens[1],&a);v=obj_align_value(obj_sections[obj_current_section].size,a,line->line_number);while(obj_sections[obj_current_section].size<v)obj_emit_byte(obj_current_section,0);continue;}
        if(!strcmp(tokens[0],".byte")){int i;for(i=1;i<count;++i){uint32_t v;if(!obj_parse_numeric(tokens[i],&v)||v>255u)fail_line(line->line_number,".byte value must be between 0 and 255");obj_emit_byte(obj_current_section,(uint8_t)v);}continue;}
        if(!strcmp(tokens[0],".word")){obj_emit_value_or_reloc(tokens[1],OBJ_RELOC_ABS32,line->line_number);continue;}
        if(!strcmp(tokens[0],".ascii")){obj_emit_ascii_line(buffer,line->line_number);continue;}
        if(tokens[0][0]=='.')fail_line(line->line_number,"unknown directive");
        obj_emit_instruction_line(tokens,count,line->line_number);
    }
}

static uint32_t obj_add_string(char *table, uint32_t *size, uint32_t capacity,
                               const char *text)
{
    uint32_t offset=*size; size_t n=strlen(text)+1;
    if((uint64_t)*size+n>capacity) fail_message("object string table overflow");
    memcpy(table+*size,text,n); *size+=(uint32_t)n; return offset;
}

static void write_object_file(FILE *output)
{
    char *strings; uint32_t string_size=1,string_capacity=262144;
    uint32_t section_name[4]={0},*symbol_name; uint32_t i;
    uint32_t section_count=4,symbol_count=obj_symbol_count;
    uint32_t section_table_offset=48;
    uint32_t symbol_table_offset=section_table_offset+section_count*32u;
    uint32_t relocation_table_offset=symbol_table_offset+symbol_count*24u;
    uint32_t string_table_offset=relocation_table_offset+obj_reloc_count*20u;
    uint32_t data_offset;
    strings=(char*)calloc(1,string_capacity); symbol_name=(uint32_t*)calloc(symbol_count,sizeof(uint32_t));
    if(!strings||!symbol_name)fail_message("out of memory writing object");
    for(i=1;i<=3;++i)section_name[i]=obj_add_string(strings,&string_size,string_capacity,obj_sections[i].name);
    for(i=1;i<symbol_count;++i)symbol_name[i]=obj_add_string(strings,&string_size,string_capacity,obj_symbols[i].name);
    data_offset=string_table_offset+string_size;
    data_offset=(data_offset+3u)&~3u;

    fwrite("T32OBJ\0\0",1,8,output); obj_write_u16(output,1); obj_write_u16(output,0);
    obj_write_u32(output,1); obj_write_u32(output,section_count); obj_write_u32(output,symbol_count); obj_write_u32(output,obj_reloc_count);
    obj_write_u32(output,section_table_offset); obj_write_u32(output,symbol_table_offset); obj_write_u32(output,relocation_table_offset); obj_write_u32(output,string_table_offset); obj_write_u32(output,string_size);
    for(i=0;i<section_count;++i){obj_section_t *sec=&obj_sections[i];uint32_t off=0;if(i&&sec->type==1){off=data_offset;data_offset+=sec->size;data_offset=(data_offset+3u)&~3u;}obj_write_u32(output,section_name[i]);obj_write_u32(output,sec->type);obj_write_u32(output,sec->flags);obj_write_u32(output,sec->alignment);obj_write_u32(output,sec->size);obj_write_u32(output,off);obj_write_u32(output,0);obj_write_u32(output,0);}
    for(i=0;i<symbol_count;++i){obj_symbol_t *sym=&obj_symbols[i];obj_write_u32(output,symbol_name[i]);obj_write_u32(output,sym->defined?sym->section_index:0);obj_write_u32(output,sym->value);obj_write_u32(output,sym->size);fputc(sym->binding,output);fputc(sym->type,output);obj_write_u16(output,0);obj_write_u32(output,0);}
    for(i=0;i<obj_reloc_count;++i){obj_reloc_t *r=&obj_relocs[i];obj_write_u32(output,r->section_index);obj_write_u32(output,r->offset);obj_write_u32(output,r->symbol_index);obj_write_u32(output,r->type);obj_write_u32(output,(uint32_t)r->addend);}
    fwrite(strings,1,string_size,output); while((uint32_t)ftell(output)&3u)fputc(0,output);
    for(i=1;i<=3;++i){obj_section_t *sec=&obj_sections[i];if(sec->type==1&&sec->size){fwrite(sec->bytes,1,sec->size,output);while((uint32_t)ftell(output)&3u)fputc(0,output);}}
    free(symbol_name);free(strings);
}

static output_format_t parse_format(const char *text)
{
    if (strcmp(text, "bin") == 0)
        return FORMAT_BIN;
    if (strcmp(text, "obj") == 0)
        return FORMAT_OBJ;

    fprintf(stderr, "%s: unsupported output format: %s\n", T32_PRODUCT, text);
    fprintf(stderr, "%s: supported formats: bin, obj\n", T32_PRODUCT);
    exit(EXIT_FAILURE);
}

static const char *format_name(output_format_t format)
{
    switch (format) {
    case FORMAT_BIN:
        return "bin";
    case FORMAT_OBJ:
        return "obj";
    default:
        return "unknown";
    }
}

static int parse_options(int argc, char **argv, options_t *options)
{
    const char *positionals[2] = {NULL, NULL};
    int positional_count = 0;
    int index;

    memset(options, 0, sizeof(*options));
    options->format = FORMAT_BIN;

    for (index = 1; index < argc; ++index) {
        const char *argument = argv[index];

        if (strcmp(argument, "-h") == 0 ||
            strcmp(argument, "--help") == 0) {
            print_usage(stdout, argv[0]);
            exit(EXIT_SUCCESS);
        } else if (strcmp(argument, "--version") == 0) {
            printf("%s %s\n", T32_PRODUCT, T32_VERSION_STRING);
            exit(EXIT_SUCCESS);
        } else if (strcmp(argument, "-v") == 0 ||
                   strcmp(argument, "--verbose") == 0) {
            options->verbose = 1;
        } else if (strcmp(argument, "-f") == 0 ||
                   strcmp(argument, "--format") == 0) {
            if (++index >= argc) {
                fprintf(stderr, "t32-asm: missing argument for %s\n", argument);
                return 0;
            }

            options->format = parse_format(argv[index]);
        } else if (strcmp(argument, "-o") == 0 ||
                   strcmp(argument, "--output") == 0) {
            if (++index >= argc) {
                fprintf(stderr, "t32-asm: missing argument for %s\n", argument);
                return 0;
            }

            options->output_path = argv[index];
        } else if (argument[0] == '-') {
            fprintf(stderr, "t32-asm: unknown option: %s\n", argument);
            return 0;
        } else {
            if (positional_count >= 2) {
                fprintf(stderr, "t32-asm: too many positional arguments\n");
                return 0;
            }

            positionals[positional_count++] = argument;
        }
    }

    if (positional_count == 2 && !options->output_path) {
        options->input_path = positionals[0];
        options->output_path = positionals[1];
    } else if (positional_count == 1 && options->output_path) {
        options->input_path = positionals[0];
    } else {
        fprintf(stderr, "t32-asm: input and output files are required\n");
        return 0;
    }

    return 1;
}

static int load_source(const char *path)
{
    FILE *input;
    char buffer[MAX_LINE];
    int line_number = 0;

    input = fopen(path, "r");
    if (!input) {
        perror(path);
        return 0;
    }

    while (fgets(buffer, sizeof(buffer), input)) {
        ++line_number;

        if (!strchr(buffer, '\n') && !feof(input)) {
            fclose(input);
            fprintf(
                stderr,
                "error:%d: source line exceeds %d bytes\n",
                line_number,
                MAX_LINE - 1
            );
            return 0;
        }

        strip_comment(buffer);
        trim(buffer);

        if (is_blank(buffer))
            continue;

        if (source_line_count >= MAX_LINES) {
            fclose(input);
            fprintf(stderr, "t32-asm: too many source lines\n");
            return 0;
        }

        if (!copy_text(
                source_lines[source_line_count].text,
                sizeof(source_lines[source_line_count].text),
                buffer)) {
            fclose(input);
            fprintf(
                stderr,
                "error:%d: source line is too long\n",
                line_number
            );
            return 0;
        }

        source_lines[source_line_count].line_number = line_number;
        ++source_line_count;
    }

    if (ferror(input)) {
        perror(path);
        fclose(input);
        return 0;
    }

    fclose(input);
    return 1;
}

static int write_output(const options_t *options)
{
    FILE *output;

    output = fopen(options->output_path, "wb");
    if (!output) {
        perror(options->output_path);
        return 0;
    }

    switch (options->format) {
    case FORMAT_BIN:
        second_pass_binary(output);
        break;
    case FORMAT_OBJ:
        obj_second_pass();
        write_object_file(output);
        break;

    default:
        fclose(output);
        fail_message("internal error: unknown output format");
    }

    if (fclose(output) != 0) {
        perror(options->output_path);
        return 0;
    }

    return 1;
}

int main(int argc, char **argv)
{
    options_t options;

    if (!parse_options(argc, argv, &options)) {
        print_usage(stderr, argv[0]);
        return EXIT_FAILURE;
    }

    reset_assembler_state();

    if (!load_source(options.input_path))
        return EXIT_FAILURE;

    if (options.format == FORMAT_BIN)
        first_pass();
    else
        obj_first_pass();

    if (options.verbose) {
        fprintf(
            stderr,
            "input:  %s\n"
            "output: %s\n"
            "format: %s\n",
            options.input_path,
            options.output_path,
            format_name(options.format)
        );
    }

    if (!write_output(&options))
        return EXIT_FAILURE;

    printf(
        "assembled %s -> %s\n",
        options.input_path,
        options.output_path
    );

    return EXIT_SUCCESS;
}
