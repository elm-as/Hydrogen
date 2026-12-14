#ifndef HYDROGEN_PANIC_H
#define HYDROGEN_PANIC_H

/* Stop the kernel with a message. Prints "HYDROGEN_PANIC" (stable marker for
 * the test harness), the message, the call site and a frame-pointer
 * backtrace on serial and, when available, on the framebuffer. */
__attribute__((noreturn, format(printf, 3, 4)))
void panic_at(const char *file, int line, const char *fmt, ...);

#define panic(...) panic_at(__FILE__, __LINE__, __VA_ARGS__)

/* Kernel assertions are always on: a wrong kernel must stop, not continue. */
#define ASSERT(cond)                                              \
    do {                                                          \
        if (!(cond)) {                                            \
            panic_at(__FILE__, __LINE__, "assertion failed: %s", #cond); \
        }                                                         \
    } while (0)

#endif
