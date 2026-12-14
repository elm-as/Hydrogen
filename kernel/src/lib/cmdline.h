#ifndef HYDROGEN_LIB_CMDLINE_H
#define HYDROGEN_LIB_CMDLINE_H

#include <stdbool.h>
#include <stddef.h>

/* Look up `key` in a space-separated command line. Matches a whole word
 * "key" (empty value) or "key=value". On a match, if `value` is non-NULL,
 * *value points at the value inside cmdline and *value_len is its length
 * (the value ends at a space, a tab or the end of the string). */
bool cmdline_get(const char *cmdline, const char *key, const char **value,
                 size_t *value_len);

#endif
