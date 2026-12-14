#ifndef HYLIBC_ASSERT_H
#define HYLIBC_ASSERT_H

void __hylibc_assert_fail(const char *expr, const char *file, int line);

#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#define assert(e) ((e) ? (void)0 : __hylibc_assert_fail(#e, __FILE__, __LINE__))
#endif

#endif
