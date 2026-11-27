#ifndef T32_PREPROCESS_H
#define T32_PREPROCESS_H

#include <stddef.h>

#define T32_PP_MAX_OPTIONS 64

typedef struct {
    const char *include_dirs[T32_PP_MAX_OPTIONS];
    size_t include_count;
    const char *defines[T32_PP_MAX_OPTIONS];
    size_t define_count;
    const char *undefines[T32_PP_MAX_OPTIONS];
    size_t undefine_count;
} t32_pp_options_t;

typedef struct {
    char *path;
    size_t line;
} t32_pp_location_t;

/* Output line index is zero-based; entries are owned by the caller. */
int t32_preprocess_mapped(const char *path, const t32_pp_options_t *options,
                          char **output, size_t *length,
                          t32_pp_location_t **locations, size_t *line_count);
void t32_preprocess_free_locations(t32_pp_location_t *locations, size_t count);

/* On success the caller owns *output and releases it with free(). */
int t32_preprocess(const char *path, const t32_pp_options_t *options,
                   char **output, size_t *length);

#endif
