/* FPU/SSE state test (ADR 0013). Run as "fputest a" and "fputest b" at
 * the same time: each computes the same floating-point series twice,
 * yielding to the other between steps, with its own rounding mode, and
 * checks that the results are bit for bit the same both times and that
 * a fresh process starts with the default MXCSR and x87 control word. */

#include "hy.h"

static unsigned read_mxcsr(void)
{
    unsigned v;
    __asm__ volatile("stmxcsr %0" : "=m"(v));
    return v;
}

static void write_mxcsr(unsigned v)
{
    __asm__ volatile("ldmxcsr %0" : : "m"(v));
}

static unsigned short read_fcw(void)
{
    unsigned short v;
    __asm__ volatile("fnstcw %0" : "=m"(v));
    return v;
}

/* Sum of 1/k^2 with a yield every 500 terms, kept in an SSE register
 * across the yields; x87 work on the side. */
static double series(int terms, long double *x87)
{
    volatile double acc = 0.0;
    long double l = 1.0L;
    for (int k = 1; k <= terms; k++) {
        double d = (double)k;
        acc += 1.0 / (d * d);
        l = l * 1.0000001L;
        if (k % 500 == 0) {
            hy_yield();
        }
    }
    *x87 = l;
    return acc;
}

static uint64_t bits(double d)
{
    union { double d; uint64_t u; } c = { d };
    return c.u;
}

static int both(void)
{
    const char *a[] = { "/bin/fputest", "a", NULL };
    const char *b[] = { "/bin/fputest", "b", NULL };
    long pa = hy_spawn(a[0], a), pb = hy_spawn(b[0], b);
    int sa = -1, sb = -1;
    if (pa > 0) {
        hy_wait(pa, &sa);
    }
    if (pb > 0) {
        hy_wait(pb, &sb);
    }
    hy_printf("[fputest] %s\n", sa == 0 && sb == 0 ? "both processes kept their FPU state" : "FAILED");
    return sa == 0 && sb == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return both();
    }
    const char *who = argv[1];
    unsigned mx = read_mxcsr();
    unsigned short cw = read_fcw();
    int ok = 1;
    if (mx != 0x1F80 || cw != 0x037F) {
        hy_printf("[fputest %s] bad initial state: mxcsr %x, fcw %x\n", who, mx, (unsigned)cw);
        ok = 0;
    }
    /* "b" rounds toward zero, "a" to nearest: a lost MXCSR shows. */
    unsigned mode = who[0] == 'b' ? 0x7F80 : 0x1F80;
    write_mxcsr(mode);
    long double l1, l2;
    double r1 = series(20000, &l1);
    double r2 = series(20000, &l2);
    if (bits(r1) != bits(r2) || l1 != l2) {
        hy_printf("[fputest %s] results differ between runs\n", who);
        ok = 0;
    }
    if ((read_mxcsr() & ~0x3Fu) != mode) { /* ignore the sticky exception flags */
        hy_printf("[fputest %s] MXCSR changed under us: %x\n", who, read_mxcsr());
        ok = 0;
    }
    /* Known values: the two rounding modes give different last bits. */
    uint64_t want = who[0] == 'b' ? 0x3FFA5171F4E2F097ull : 0x3FFA5171F4E31786ull;
    if (bits(r1) != want) {
        hy_printf("[fputest %s] sum bits %lx, expected %lx\n", who, (unsigned long)bits(r1), (unsigned long)want);
        ok = 0;
    }
    hy_printf("[fputest %s] %s\n", who, ok ? "FPU state preserved" : "FAILED");
    return ok ? 0 : 1;
}
