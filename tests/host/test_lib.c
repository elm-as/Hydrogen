/* Host-side unit tests for kernel library code that has no hardware
 * dependency (lib/format.c, lib/cmdline.c). Built for the host with the host
 * C library; this file never runs on Hydrogen. */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lib/cmdline.h"
#include "lib/format.h"

static int failures;
static int checks;

#define CHECK_STR(expected, ...)                                             \
    do {                                                                     \
        char buf_[128];                                                      \
        format_buf(buf_, sizeof buf_, __VA_ARGS__);                          \
        checks++;                                                            \
        if (strcmp(buf_, (expected)) != 0) {                                 \
            failures++;                                                      \
            printf("FAIL %s:%d: got \"%s\", want \"%s\"\n", __FILE__,        \
                   __LINE__, buf_, (expected));                              \
        }                                                                    \
    } while (0)

#define CHECK(cond)                                                          \
    do {                                                                     \
        checks++;                                                            \
        if (!(cond)) {                                                       \
            failures++;                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                    \
    } while (0)

static void test_format(void)
{
    CHECK_STR("plain", "plain");
    CHECK_STR("100%", "100%%");
    CHECK_STR("x=42", "x=%d", 42);
    CHECK_STR("-7", "%d", -7);
    CHECK_STR("-9223372036854775808", "%lld", (long long)INT64_MIN);
    CHECK_STR("18446744073709551615", "%llu", (unsigned long long)UINT64_MAX);
    CHECK_STR("ff FF", "%x %X", 255u, 255u);
    CHECK_STR("00ff", "%04x", 255u);
    CHECK_STR("  12", "%4d", 12);
    CHECK_STR("12  |", "%-4d|", 12);
    CHECK_STR("-0012", "%05d", -12);
    CHECK_STR("  -12", "%5d", -12);
    CHECK_STR("abc", "%s", "abc");
    CHECK_STR("(null)", "%s", (char *)NULL);
    CHECK_STR("  ab", "%4s", "ab");
    CHECK_STR("c", "%c", 'c');
    CHECK_STR("0x00000000deadbeef", "%p", (void *)(uintptr_t)0xdeadbeef);
    CHECK_STR("4096", "%zu", (size_t)4096);
    CHECK_STR("0", "%u", 0u);
    /* Unknown conversion stays visible (deliberately invalid formats). */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat"
#pragma clang diagnostic ignored "-Wformat-invalid-specifier"
    CHECK_STR("%q", "%q");
    CHECK_STR("end %", "end %");
#pragma clang diagnostic pop

    /* Truncation: always terminated, returns the full length. */
    char small[4];
    size_t n = format_buf(small, sizeof small, "%s", "abcdef");
    CHECK(n == 6);
    CHECK(strcmp(small, "abc") == 0);
}

static void test_cmdline(void)
{
    const char *v;
    size_t n;

    CHECK(!cmdline_get("", "hydrogen.test", &v, &n));
    CHECK(cmdline_get("hydrogen.test=panic", "hydrogen.test", &v, &n));
    CHECK(n == 5 && memcmp(v, "panic", 5) == 0);
    CHECK(cmdline_get("a=1  hydrogen.test=assert b", "hydrogen.test", &v, &n));
    CHECK(n == 6 && memcmp(v, "assert", 6) == 0);
    CHECK(cmdline_get("quiet", "quiet", &v, &n) && n == 0);
    /* A key is a whole word, not a prefix. */
    CHECK(!cmdline_get("hydrogen.testing=1", "hydrogen.test", &v, &n));
    CHECK(!cmdline_get("xhydrogen.test=1", "hydrogen.test", &v, &n));
    CHECK(!cmdline_get("hydrogen", "hydrogen.test", &v, &n));
    CHECK(cmdline_get("k=", "k", &v, &n) && n == 0);
    CHECK(cmdline_get("k", "k", NULL, NULL));
}

int main(void)
{
    test_format();
    test_cmdline();
    printf("host tests: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
