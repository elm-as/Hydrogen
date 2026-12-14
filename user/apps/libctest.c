/* hylibc checks, run at boot (ADR 0013): formatting, scanning, strings,
 * numbers, sorting, math, malloc and files. Prints one line per failure
 * and a summary that test-user checks. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int checks, failures;

static void expect(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("[libctest] FAIL %s\n", what);
    }
}

static void expect_str(const char *got, const char *want, const char *what)
{
    checks++;
    if (strcmp(got, want) != 0) {
        failures++;
        printf("[libctest] FAIL %s: got \"%s\", expected \"%s\"\n", what, got, want);
    }
}

static int cmp_int(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

static void test_format(void)
{
    char b[128];
    snprintf(b, sizeof b, "%d|%5d|%-5d|%05d|%i", -42, 42, 42, 42, 7);
    expect_str(b, "-42|   42|42   |00042|7", "integers");
    snprintf(b, sizeof b, "%x|%X|%08x|%#x|%o|%u", 255, 255, 0xbeef, 16, 8, 4000000000u);
    expect_str(b, "ff|FF|0000beef|0x10|10|4000000000", "hex, octal, unsigned");
    snprintf(b, sizeof b, "%s|%8s|%-4s|%.3s|%c|%%", "doom", "map", "e1", "freedoom", 'z');
    expect_str(b, "doom|     map|e1  |fre|z|%", "strings and chars");
    snprintf(b, sizeof b, "%02i:%.2d|%ld|%lu", 5, 7, -1234567890123L, 18446744073709551615UL);
    expect_str(b, "05:07|-1234567890123|18446744073709551615", "longs and precision");
    snprintf(b, sizeof b, "%.2f|%f|%.0f", 3.14159, -0.5, 2.5);
    expect_str(b, "3.14|-0.500000|3", "floating point");
    int n = snprintf(b, 6, "%s", "truncated");
    expect(n == 9 && strcmp(b, "trunc") == 0, "snprintf truncates and returns the full length");
}

static void test_scan(void)
{
    int a = 0, b = 0, c = 0;
    expect(sscanf(" 0x1F", " 0x%x", &a) == 1 && a == 31, "sscanf hex");
    expect(sscanf("017", "%i", &b) == 1 && b == 15, "sscanf %i octal");
    expect(sscanf("-12 abc", "%d", &c) == 1 && c == -12, "sscanf decimal");
    char word[16];
    expect(sscanf("name doom", "name %15s", word) == 1 && strcmp(word, "doom") == 0, "sscanf word");
    expect(sscanf("", "%d", &a) == EOF, "sscanf empty input gives EOF");
}

static void test_strings(void)
{
    char b[32] = "Hydro";
    strcat(b, "gen");
    expect_str(b, "Hydrogen", "strcat");
    expect(strlen(b) == 8 && strncmp(b, "Hydra", 4) == 0 && strcmp(b, "Hydrogen") == 0, "strlen, strcmp");
    expect(strcasecmp("DOOM", "doom") == 0 && strncasecmp("E1M1", "e1m9", 3) == 0, "strcasecmp");
    expect(strchr(b, 'r') == b + 3 && strrchr("a/b/c", '/') != NULL && strstr(b, "gen") == b + 5, "strchr, strstr");
    char *d = strdup("copy");
    expect(d != NULL && strcmp(d, "copy") == 0, "strdup");
    free(d);
    memset(b, 'x', 5);
    memmove(b + 1, b, 4);
    expect(memcmp(b, "xxxxx", 5) == 0, "memset, memmove");
    expect(toupper('q') == 'Q' && isdigit('7') && isspace('\t') && !isalpha('3'), "ctype");
}

static void test_numbers(void)
{
    expect(atoi("  -77") == -77 && strtol("ff", NULL, 16) == 255 && strtol("0x10", NULL, 0) == 16, "atoi, strtol");
    int v[] = { 9, 3, 7, 1, 8, 2, 6, 4, 5, 0, 11, 10 };
    qsort(v, 12, sizeof v[0], cmp_int);
    int sorted = 1;
    for (int i = 0; i < 12; i++) {
        sorted &= v[i] == i;
    }
    expect(sorted, "qsort");
    expect(fabs(tan(0.5) - 0.54630248984379) < 1e-12, "tan");
    expect(fabs(atan(2.0) - 1.10714871779409) < 1e-12, "atan");
    expect(fabs(sqrt(2.0) - 1.41421356237310) < 1e-12 && floor(-1.5) == -2.0, "sqrt, floor");
}

static void test_malloc(void)
{
    /* Many sizes, freed in a mixed order, then one big block. */
    static void *p[400];
    int ok = 1;
    for (int i = 0; i < 400; i++) {
        size_t n = (size_t)(i * 37 % 3000 + 1);
        p[i] = malloc(n);
        ok &= p[i] != NULL && ((unsigned long)p[i] & 15) == 0;
        if (p[i] != NULL) {
            memset(p[i], i & 0xff, n);
        }
    }
    for (int i = 0; i < 400; i += 2) {
        free(p[i]);
    }
    for (int i = 1; i < 400; i += 2) {
        unsigned char *q = p[i];
        ok &= q[0] == (i & 0xff) && q[(i * 37 % 3000)] == (i & 0xff);
        free(q);
    }
    expect(ok, "malloc: alignment, contents, mixed frees");
    char *big = malloc(6 << 20);
    expect(big != NULL, "malloc 6 MiB");
    if (big != NULL) {
        big[0] = 1;
        big[(6 << 20) - 1] = 2;
        free(big);
    }
    char *r = malloc(10);
    strcpy(r, "realloc");
    r = realloc(r, 5000);
    expect(r != NULL && strcmp(r, "realloc") == 0, "realloc keeps the contents");
    free(r);
    int *z = calloc(100, sizeof *z);
    int zero = z != NULL;
    for (int i = 0; zero && i < 100; i++) {
        zero = z[i] == 0;
    }
    expect(zero, "calloc zeroes");
    free(z);
}

static void test_files(void)
{
    FILE *f = fopen("/etc/boot.list", "r");
    char line[64];
    expect(f != NULL && fgets(line, sizeof line, f) != NULL && strcmp(line, "/bin/ping\n") == 0, "fopen, fgets");
    if (f != NULL) {
        expect(fseek(f, 0, SEEK_END) == 0 && ftell(f) > 10, "fseek, ftell");
        fseek(f, 5, SEEK_SET);
        char c4[5] = { 0 };
        expect(fread(c4, 1, 4, f) == 4 && strcmp(c4, "ping") == 0, "fread after fseek");
        fclose(f);
    }
    expect(fopen("/nope/none", "r") == NULL, "fopen of a missing file fails");
    expect(chdir("/etc") == 0 && fopen("boot.list", "r") != NULL, "relative path after chdir");
    char cwd[32];
    expect(getcwd(cwd, sizeof cwd) != NULL && strcmp(cwd, "/etc") == 0, "getcwd");
}

int main(void)
{
    test_format();
    test_scan();
    test_strings();
    test_numbers();
    test_malloc();
    test_files();
    printf("[libctest] %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
