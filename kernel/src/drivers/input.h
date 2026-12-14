#ifndef HYDROGEN_DRIVERS_INPUT_H
#define HYDROGEN_DRIVERS_INPUT_H

#include <stdbool.h>
#include <stddef.h>

#include <hydrogen/syscall.h>

/* Events are queued only while a process owns the screen (pid != 0). */
void input_set_owner(int pid);
int input_owner(void);
void input_push(const struct hy_input_event *ev);
size_t input_pending(void);
size_t input_pop(struct hy_input_event *out, size_t max);

/* Start the PS/2 mouse (needs the I/O APIC). */
void mouse_init(void);

#endif
