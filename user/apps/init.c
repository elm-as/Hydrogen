/* init (pid 1, ADR 0010): starts the programs of /etc/boot.list, waits
 * for them, then runs the shell and restarts it whenever it exits. It
 * also collects orphans, which the kernel hands over to it. */
#include "hy.h"

static char list[2048];

/* Wait for every child, logging each exit. */
static void wait_all(void)
{
    int status;
    long pid;
    while ((pid = hy_wait(-1, &status)) > 0) {
        hy_printf("[init] pid %ld exited with status %d\n", pid, status);
    }
}

static void run_boot_list(void)
{
    long fd = hy_open("/etc/boot.list", HY_O_RDONLY);
    if (fd < 0) {
        hy_printf("[init] no /etc/boot.list (%ld)\n", fd);
        return;
    }
    long n = hy_read((int)fd, list, sizeof list - 1);
    hy_close((int)fd);
    if (n <= 0) {
        return;
    }
    list[n] = '\0';
    for (char *line = list; *line != '\0';) {
        char *end = line;
        while (*end != '\0' && *end != '\n') {
            end++;
        }
        char next = *end;
        *end = '\0';
        if (line[0] == '/') {
            const char *argv[2] = { line, 0 };
            long pid = hy_spawn(line, argv);
            if (pid < 0) {
                hy_printf("[init] cannot start %s: error %ld\n", line, -pid);
            }
        }
        line = next == '\0' ? end : end + 1;
    }
    wait_all();
    hy_printf("[init] boot programs finished\n");
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    /* Let the kernel record memory use before anything starts. */
    hy_sleep_ms(50);
    run_boot_list();
    for (;;) {
        hy_sleep_ms(100); /* also lets the kernel check for leaks */
        const char *sh_argv[2] = { "/bin/sh", 0 };
        long pid = hy_spawn("/bin/sh", sh_argv);
        if (pid < 0) {
            hy_printf("[init] cannot start /bin/sh: error %ld\n", -pid);
            hy_sleep_ms(1000);
            continue;
        }
        wait_all();
        hy_printf("[init] shell exited, starting a new one\n");
    }
}
