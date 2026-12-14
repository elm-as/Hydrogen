/* Hydrogen language, first version (ADR 0012): compiler to HVM bytecode
 * and the HVM interpreter. The same code runs on the build machine (host
 * tests) and inside Hydrogen (/bin/hy). It uses no C library: the
 * embedding program provides the three platform functions below. */
#ifndef HYDROGEN_LANG_HL_H
#define HYDROGEN_LANG_HL_H

#include <stddef.h>

struct hl_program;

/* Compile a source text. Returns 0 and sets *out, or -1 with a message
 * such as "ligne 4, colonne 9 : variable inconnue 'totl'" in err. */
int hl_compile(const char *src, size_t len, struct hl_program **out, char *err, size_t errlen);

/* Run a compiled program. Returns 0, or 1 after a runtime error with a
 * message such as "erreur ligne 12 : division par zero" in err. */
int hl_run(struct hl_program *p, char *err, size_t errlen);

/* Provided by the embedding program. */
void *hl_alloc(size_t size);                 /* zeroed memory, NULL when exhausted */
void hl_output(const char *s, size_t len);    /* program output */
long hl_input_line(char *buf, size_t max);   /* one line, < 0 at end of input */

#endif
