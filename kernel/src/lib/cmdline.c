#include "lib/cmdline.h"

static bool is_space(char c)
{
    return c == ' ' || c == '\t';
}

bool cmdline_get(const char *cmdline, const char *key, const char **value,
                 size_t *value_len)
{
    const char *p = cmdline;

    while (*p != '\0') {
        while (is_space(*p)) {
            p++;
        }
        const char *word = p;
        while (*p != '\0' && !is_space(*p)) {
            p++;
        }
        size_t i = 0;
        while (key[i] != '\0' && word + i < p && word[i] == key[i]) {
            i++;
        }
        if (key[i] != '\0') {
            continue;
        }
        if (word + i == p) {
            if (value != NULL) {
                *value = p;
                *value_len = 0;
            }
            return true;
        }
        if (word[i] == '=') {
            if (value != NULL) {
                *value = word + i + 1;
                *value_len = (size_t)(p - (word + i + 1));
            }
            return true;
        }
    }
    return false;
}
