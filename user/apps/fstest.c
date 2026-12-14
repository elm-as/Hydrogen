/* H4 acceptance program (ADR 0009): lists, reads and writes files through
 * the file system calls, checks every error path it can reach, and keeps
 * a boot counter on /data to show that files persist across reboots. */
#include "hy.h"
#include "lib/string.h"

static int failures;

static void expect(const char *what, long got, long want)
{
    if (got != want) {
        hy_printf("[fstest] FAIL %s: got %ld, want %ld\n", what, got, want);
        failures++;
    }
}

static void list(const char *path)
{
    long fd = hy_open(path, HY_O_RDONLY);
    if (fd < 0) {
        hy_printf("[fstest] FAIL open %s: %ld\n", path, fd);
        failures++;
        return;
    }
    char line[200];
    size_t n = 0;
    struct hy_dirent d;
    while (hy_readdir((int)fd, &d, sizeof d) == 1) {
        size_t len = hy_strlen(d.name);
        if (n + len + 2 >= sizeof line) {
            break;
        }
        memcpy(line + n, d.name, len);
        n += len;
        if (d.type == HY_TYPE_DIR) {
            line[n++] = '/';
        }
        line[n++] = ' ';
    }
    line[n] = '\0';
    hy_printf("[fstest] ls %s: %s\n", path, line);
    expect("close dir", hy_close((int)fd), 0);
}

static long read_all(const char *path, char *buf, size_t size)
{
    long fd = hy_open(path, HY_O_RDONLY);
    if (fd < 0) {
        return fd;
    }
    long total = 0, r;
    while ((r = hy_read((int)fd, buf + total, size - 1 - (size_t)total)) > 0) {
        total += r;
    }
    hy_close((int)fd);
    buf[total] = '\0';
    return r < 0 ? r : total;
}

static void initramfs_checks(void)
{
    list("/");
    list("/bin");
    char motd[256];
    long n = read_all("/etc/motd", motd, sizeof motd);
    if (n > 0) {
        hy_printf("[fstest] /etc/motd: %s", motd);
    } else {
        expect("read /etc/motd", n, 1);
    }

    struct hy_stat st;
    expect("stat /bin/fstest", hy_stat("/bin/fstest", &st), 0);
    expect("stat /bin/fstest type", st.type, HY_TYPE_FILE);
    expect("stat /bin type", (hy_stat("/bin", &st), st.type), HY_TYPE_DIR);

    expect("ENOENT", hy_open("/nope", HY_O_RDONLY), -HY_ENOENT);
    expect("ENOTDIR", hy_open("/etc/motd/x", HY_O_RDONLY), -HY_ENOTDIR);
    expect("EISDIR", hy_open("/bin", HY_O_WRONLY), -HY_EISDIR);
    expect("EROFS create", hy_open("/etc/new", HY_O_WRONLY | HY_O_CREAT), -HY_EROFS);
    expect("EROFS write open", hy_open("/etc/motd", HY_O_RDWR), -HY_EROFS);
    expect("EROFS mkdir", hy_mkdir("/etc/dir"), -HY_EROFS);
    expect("EINVAL relative", hy_open("etc/motd", HY_O_RDONLY), -HY_EINVAL);
    expect("EFAULT path", hy_open((const char *)0xffffffff80000000ull, HY_O_RDONLY), -HY_EFAULT);
    expect("EBADF read", hy_read(9, motd, 4), -HY_EBADF);
    expect("EBADF close", hy_close(42), -HY_EBADF);

    long fd = hy_open("/etc/motd", HY_O_RDONLY);
    expect("EFAULT read buffer", hy_read((int)fd, (void *)0xffffffff80000000ull, 4), -HY_EFAULT);
    expect("seek end", hy_seek((int)fd, 0, HY_SEEK_END), n);
    expect("read at end", hy_read((int)fd, motd, 4), 0);
    expect("seek set", hy_seek((int)fd, 8, HY_SEEK_SET), 8);
    expect("read after seek", hy_read((int)fd, motd, 8), 8);
    expect("seek negative", hy_seek((int)fd, -100, HY_SEEK_CUR), -HY_EINVAL);
    expect("write to read-only fd", hy_write((int)fd, "x", 1), -HY_EBADF);
    hy_close((int)fd);

    long fds[16];
    int opened = 0;
    long r;
    while ((r = hy_open("/etc/motd", HY_O_RDONLY)) >= 0 && opened < 16) {
        fds[opened++] = r;
    }
    expect("EMFILE", r, -HY_EMFILE);
    expect("13 fds available (3..15)", opened, 13);
    for (int i = 0; i < opened; i++) {
        hy_close((int)fds[i]);
    }
}

static void put_number(char *buf, long v)
{
    char tmp[24];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v > 0);
    for (int i = 0; i < n; i++) {
        buf[i] = tmp[n - 1 - i];
    }
    buf[n] = '\0';
}

static void disk_checks(void)
{
    struct hy_stat st;
    if (hy_stat("/data", &st) != 0) {
        expect("stat /data", -1, 0);
        return;
    }

    /* Boot counter: persists across reboots on the same disk image. */
    long r = hy_mkdir("/data/hydrogen");
    if (r == -HY_EROFS) {
        /* No FAT32 disk: /data is the empty directory of the initramfs. */
        hy_printf("[fstest] /data is not mounted (read-only), disk checks skipped\n");
        return;
    }
    if (r != 0 && r != -HY_EEXIST) {
        expect("mkdir /data/hydrogen", r, 0);
    }
    char buf[64];
    long boots = 0;
    if (read_all("/data/hydrogen/boot count.txt", buf, sizeof buf) > 0) {
        for (char *p = buf; *p >= '0' && *p <= '9'; p++) {
            boots = boots * 10 + (*p - '0');
        }
    }
    boots++;
    long fd = hy_open("/data/hydrogen/boot count.txt", HY_O_WRONLY | HY_O_CREAT | HY_O_TRUNC);
    put_number(buf, boots);
    expect("write boot count", hy_write((int)fd, buf, hy_strlen(buf)), (long)hy_strlen(buf));
    hy_close((int)fd);
    hy_printf("[fstest] boot %ld on this disk\n", boots);

    expect("mkdir existing", hy_mkdir("/data/hydrogen"), -HY_EEXIST);
    expect("mkdir work", hy_mkdir("/data/hydrogen/work"), 0);

    /* 20000 bytes written in pieces, read back, overwritten, appended. */
    static char data[20000], back[20100];
    for (int i = 0; i < 20000; i++) {
        data[i] = (char)('a' + (i * 7) % 26);
    }
    fd = hy_open("/data/hydrogen/work/data.bin", HY_O_RDWR | HY_O_CREAT);
    expect("create data.bin", fd >= 3, 1);
    expect("write 1", hy_write((int)fd, data, 12345), 12345);
    expect("write 2", hy_write((int)fd, data + 12345, 20000 - 12345), 20000 - 12345);
    expect("seek start", hy_seek((int)fd, 0, HY_SEEK_SET), 0);
    expect("read back", hy_read((int)fd, back, sizeof back), 20000);
    expect("content", memcmp(back, data, 20000), 0);
    expect("seek 100", hy_seek((int)fd, 100, HY_SEEK_SET), 100);
    expect("overwrite", hy_write((int)fd, "HYDROGEN", 8), 8);
    hy_close((int)fd);

    fd = hy_open("/data/hydrogen/work/data.bin", HY_O_WRONLY | HY_O_APPEND);
    expect("append", hy_write((int)fd, "TAIL", 4), 4);
    expect("read from write-only fd", hy_read((int)fd, back, 4), -HY_EBADF);
    hy_close((int)fd);
    expect("stat size", (hy_stat("/data/hydrogen/work/data.bin", &st), (long)st.size), 20004);
    expect("reread", read_all("/data/hydrogen/work/data.bin", back, sizeof back), 20004);
    expect("overwritten part", memcmp(back + 100, "HYDROGEN", 8), 0);
    expect("appended part", memcmp(back + 20000, "TAIL", 4), 0);
    expect("untouched part", memcmp(back, data, 100), 0);

    expect("create second", hy_close((int)hy_open("/data/hydrogen/work/Second File.txt",
                                                    HY_O_WRONLY | HY_O_CREAT)), 0);
    list("/data/hydrogen/work");
    expect("unlink non-empty dir", hy_unlink("/data/hydrogen/work"), -HY_EEXIST);
    expect("unlink data.bin", hy_unlink("/data/hydrogen/work/data.bin"), 0);
    expect("unlink second", hy_unlink("/data/hydrogen/work/second file.txt"), 0);
    expect("unlink missing", hy_unlink("/data/hydrogen/work/data.bin"), -HY_ENOENT);
    expect("rmdir work", hy_unlink("/data/hydrogen/work"), 0);
    expect("unlink mount point", hy_unlink("/data"), -HY_EPERM);
    expect("unlink on initramfs", hy_unlink("/etc/motd"), -HY_EROFS);
    list("/data/hydrogen");
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    initramfs_checks();
    disk_checks();
    if (failures != 0) {
        hy_printf("[fstest] %d check(s) failed\n", failures);
        return 1;
    }
    hy_printf("[fstest] all checks passed\n");
    return 0;
}
