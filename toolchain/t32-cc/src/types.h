#ifndef T32_CC_TYPES_H
#define T32_CC_TYPES_H

#include <stddef.h>
#include <stdint.h>

typedef uint32_t type_id;
#define TYPE_INVALID ((type_id)0)

typedef enum {
    TYPE_VOID, TYPE_CHAR, TYPE_INT, TYPE_ENUM, TYPE_STRUCT,
    TYPE_UNION, TYPE_POINTER, TYPE_ARRAY, TYPE_FUNCTION
} type_kind;

typedef enum {
    TYPE_OK = 0, TYPE_ERR_INVALID, TYPE_ERR_INCOMPLETE,
    TYPE_ERR_REDEFINITION, TYPE_ERR_OVERFLOW, TYPE_ERR_RECURSIVE,
    TYPE_ERR_MEMORY
} type_status;

typedef struct type_table type_table;

type_table *type_table_create(void);
void type_table_destroy(type_table *table);
type_id type_builtin(const type_table *table, type_kind kind);
type_kind type_kind_of(const type_table *table, type_id id);
int type_is_complete(const type_table *table, type_id id);
type_status type_layout(const type_table *table, type_id id,
                        size_t *size, size_t *alignment);
type_id type_pointer(type_table *table, type_id referent);
type_id type_array(type_table *table, type_id element, size_t length);
type_id type_array_incomplete(type_table *table, type_id element);
type_id type_function(type_table *table, type_id result,
                      const type_id *params, size_t count, int variadic);
type_id type_tag(type_table *table, type_kind kind, const char *name);
type_status type_define_tag(type_table *table, type_id id,
                            const char *const *names,
                            const type_id *members, size_t count);
type_status type_member(const type_table *table, type_id id,
                        size_t index, const char **name, type_id *member_type,
                        size_t *offset);
size_t type_member_count(const type_table *table, type_id id);
type_id type_referent(const type_table *table, type_id id);
type_id type_element(const type_table *table, type_id id);
size_t type_array_length(const type_table *table, type_id id);
type_status type_last_error(const type_table *table);
#endif
