/* H5 acceptance program (ADR 0010): spawn and wait. Checks arguments,
 * exit statuses, getppid, ECHILD, waiting for a given pid, and leaves an
 * orphan behind for init to collect. */
#include "hy.h"

static int failures;

static void expect(const char *what, long got, long want)
{
    if (got != want) {
        hy_printf("[spawntest] FAIL %s: got %ld, want %ld\n", what, got, want);
        failures++;
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && hy_streq(argv[1], "child")) {
        /* Started by the parent below: its parent must be that process. */
        return hy_getppid() > 1 ? 0 : 1;
    }
    expect("argc", argc, 1);
    expect("argv[0]", hy_streq(argv[0], "/bin/spawntest"), 1);
    expect("getppid is init", hy_getppid(), 1);
    expect("ECHILD with no children", hy_wait(-1, 0), -HY_ECHILD);

    int status = -1;
    for (int i = 0; i < 50; i++) {
        const char *a[3] = { "/bin/true", "7", 0 };
        long pid = hy_spawn("/bin/true", a);
        if (pid <= 0) {
            expect("spawn true", pid, 1);
            break;
        }
        expect("wait pid", hy_wait(pid, &status), pid);
        expect("exit status 7", status, 7);
    }
    const char *c[3] = { "/bin/spawntest", "child", 0 };
    long pid = hy_spawn("/bin/spawntest", c);
    expect("wait any", hy_wait(-1, &status), pid);
    expect("child saw its parent", status, 0);

    expect("spawn missing", hy_spawn("/bin/nope", c), -HY_ENOENT);
    expect("spawn directory", hy_spawn("/bin", c), -HY_EISDIR);
    expect("spawn bad argv", hy_spawn("/bin/true", (const char *const *)0xffffffff80000000ull),
           -HY_EFAULT);
    expect("wait other pid", hy_wait(1, &status), -HY_ECHILD);

    /* An orphan: not waited for, so init must collect it. */
    const char *o[2] = { "/bin/true", 0 };
    hy_spawn("/bin/true", o);

    if (failures != 0) {
        return 1;
    }
    hy_printf("[spawntest] 50 spawn/wait cycles, statuses, ECHILD and argv checked\n");
    return 0;
}
