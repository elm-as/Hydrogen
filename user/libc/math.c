/* hylibc: the few math functions ported programs need. Accurate to a
 * few units in the last place over the ranges they use, not more. */
#include <math.h>
#include <stdint.h>

double fabs(double x) { return x < 0 ? -x : x; }

double sqrt(double x)
{
    double r;
    __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x));
    return r;
}

double floor(double x)
{
    if (x >= 9.0e15 || x <= -9.0e15 || x != x) {
        return x;
    }
    double t = (double)(int64_t)x;
    return t > x ? t - 1.0 : t;
}

double ceil(double x) { return -floor(-x); }

double fmod(double x, double y)
{
    if (y == 0.0) {
        return NAN;
    }
    double q = x / y;
    q = q < 0 ? ceil(q) : floor(q);
    return x - q * y;
}

/* sin and cos on [-pi/4, pi/4] by Taylor series. */
static double sin_small(double x)
{
    double x2 = x * x, term = x, sum = x;
    for (int k = 1; k < 10; k++) {
        term *= -x2 / ((2 * k) * (2 * k + 1));
        sum += term;
    }
    return sum;
}

static double cos_small(double x)
{
    double x2 = x * x, term = 1.0, sum = 1.0;
    for (int k = 1; k < 10; k++) {
        term *= -x2 / ((2 * k - 1) * (2 * k));
        sum += term;
    }
    return sum;
}

/* x = q * pi/2 + r with r in [-pi/4, pi/4]. */
static double reduce(double x, int *q)
{
    double n = floor(x / (M_PI / 2) + 0.5);
    *q = (int)((int64_t)n & 3);
    return x - n * (M_PI / 2);
}

double sin(double x)
{
    int q;
    double r = reduce(x, &q);
    switch (q) {
    case 0: return sin_small(r);
    case 1: return cos_small(r);
    case 2: return -sin_small(r);
    default: return -cos_small(r);
    }
}

double cos(double x)
{
    int q;
    double r = reduce(x, &q);
    switch (q) {
    case 0: return cos_small(r);
    case 1: return -sin_small(r);
    case 2: return -cos_small(r);
    default: return sin_small(r);
    }
}

double tan(double x) { return sin(x) / cos(x); }

/* atan: reduce to |x| <= tan(pi/12) with the addition formulas. */
double atan(double x)
{
    int neg = x < 0;
    if (neg) {
        x = -x;
    }
    int inv = x > 1.0;
    if (inv) {
        x = 1.0 / x;
    }
    double base = 0.0;
    const double t15 = 0.26794919243112270; /* tan(pi/12) */
    if (x > t15) {
        base = M_PI / 6;
        const double t30 = 0.57735026918962576;
        x = (x - t30) / (1.0 + x * t30);
    }
    double x2 = x * x, term = x, sum = x;
    for (int k = 1; k < 14; k++) {
        term *= -x2;
        sum += term / (2 * k + 1);
    }
    double r = base + sum;
    if (inv) {
        r = M_PI / 2 - r;
    }
    return neg ? -r : r;
}

double atan2(double y, double x)
{
    if (x > 0) {
        return atan(y / x);
    }
    if (x < 0) {
        return atan(y / x) + (y >= 0 ? M_PI : -M_PI);
    }
    return y > 0 ? M_PI / 2 : y < 0 ? -M_PI / 2 : 0.0;
}

double exp(double x)
{
    /* e^x = 2^k * e^r, |r| <= ln2/2 */
    const double ln2 = 0.69314718055994531;
    double k = floor(x / ln2 + 0.5);
    double r = x - k * ln2, term = 1.0, sum = 1.0;
    for (int i = 1; i < 20; i++) {
        term *= r / i;
        sum += term;
    }
    int ki = (int)k;
    while (ki > 0) {
        sum *= 2.0;
        ki--;
    }
    while (ki < 0) {
        sum *= 0.5;
        ki++;
    }
    return sum;
}

double log(double x)
{
    if (x <= 0) {
        return x == 0 ? -HUGE_VAL : NAN;
    }
    const double ln2 = 0.69314718055994531;
    int k = 0;
    while (x > 2.0) {
        x *= 0.5;
        k++;
    }
    while (x < 1.0) {
        x *= 2.0;
        k--;
    }
    /* ln x = 2 atanh((x-1)/(x+1)) */
    double s = (x - 1) / (x + 1), s2 = s * s, term = s, sum = 0.0;
    for (int i = 0; i < 30; i++) {
        sum += term / (2 * i + 1);
        term *= s2;
    }
    return 2 * sum + k * ln2;
}

double pow(double x, double y)
{
    if (y == 0) {
        return 1.0;
    }
    if (y == floor(y) && fabs(y) < 1e9) {
        long n = (long)y;
        double r = 1.0, b = x;
        for (long e = n < 0 ? -n : n; e > 0; e >>= 1) {
            if (e & 1) {
                r *= b;
            }
            b *= b;
        }
        return n < 0 ? 1.0 / r : r;
    }
    return exp(y * log(x));
}
