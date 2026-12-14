#ifndef HYDROGEN_KMAIN_H
#define HYDROGEN_KMAIN_H

#include <stdbool.h>

/* True if the kernel command line holds hydrogen.test=<name>. Used by the
 * failure-path tests to select a fault to provoke. */
bool kernel_test_requested(const char *name);

#endif
