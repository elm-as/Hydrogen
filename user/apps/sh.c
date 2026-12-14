/* Hydrogen shell (ADR 0010): reads a line, splits it into words, runs
 * builtins (help, echo, exit) or /bin/<name> through spawn and wait. No
 * pipes, redirection or working directory yet: paths are absolute. */
#include "hy.h"

#define MAX_ARGS 16

static void help(void)
{
    hy_puts("Commandes : help, echo, exit (internes)\n"
            "            ls [chemin], cat fichier, mkdir dossier, rm chemin,\n"
            "            write fichier mots..., uname\n"
            "Les chemins sont absolus : /bin, /etc, /data (disque FAT32).\n");
}

static int split(char *line, const char **argv)
{
    int argc = 0;
    char *p = line;
    while (*p != '\0' && argc < MAX_ARGS) {
        while (*p == ' ' || *p == '\t' || *p == '\n') {
            *p++ = '\0';
        }
        if (*p == '\0') {
            break;
        }
        argv[argc++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n') {
            p++;
        }
    }
    argv[argc] = 0;
    return argc;
}

static void run(const char **argv)
{
    char path[128];
    const char *name = argv[0];
    if (name[0] == '/') {
        size_t n = hy_strlen(name);
        if (n >= sizeof path) {
            hy_puts("sh: path too long\n");
            return;
        }
        for (size_t i = 0; i <= n; i++) {
            path[i] = name[i];
        }
    } else {
        const char *prefix = "/bin/";
        size_t k = 0;
        for (; prefix[k] != '\0'; k++) {
            path[k] = prefix[k];
        }
        for (size_t i = 0; name[i] != '\0' && k + 1 < sizeof path; i++) {
            path[k++] = name[i];
        }
        path[k] = '\0';
    }
    long pid = hy_spawn(path, argv);
    if (pid == -HY_ENOENT) {
        hy_printf("sh: not found: %s\n", name);
        return;
    }
    if (pid < 0) {
        hy_printf("sh: cannot run %s: error %ld\n", name, -pid);
        return;
    }
    int status = 0;
    hy_wait(pid, &status);
    if (status != 0) {
        hy_printf("sh: %s exited with status %d\n", name, status);
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    static char line[256];
    const char *args[MAX_ARGS + 1];
    hy_puts("\nHydrogen shell. Tapez help pour la liste des commandes.\n");
    for (;;) {
        hy_puts("hydrogen$ ");
        long n = hy_read(0, line, sizeof line - 1);
        if (n == 0) {
            hy_exit(0); /* input closed (e.g. the terminal window went away) */
        }
        if (n < 0) {
            continue;
        }
        line[n] = '\0';
        int count = split(line, args);
        if (count == 0) {
            continue;
        }
        if (hy_streq(args[0], "exit")) {
            return 0;
        } else if (hy_streq(args[0], "help")) {
            help();
        } else if (hy_streq(args[0], "echo")) {
            for (int i = 1; i < count; i++) {
                hy_printf(i + 1 < count ? "%s " : "%s", args[i]);
            }
            hy_puts("\n");
        } else {
            run(args);
        }
    }
}
