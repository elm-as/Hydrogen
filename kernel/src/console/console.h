#ifndef HYDROGEN_CONSOLE_CONSOLE_H
#define HYDROGEN_CONSOLE_CONSOLE_H

/* Kernel log output. Everything goes to COM1; once the framebuffer is up it
 * is mirrored there too. Serial stays the reference channel for tests. */
void kputs(const char *s);
void kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Like kprintf, but to the serial log only (not the screen). */
void klog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
