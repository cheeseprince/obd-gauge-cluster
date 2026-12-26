// check.h — tiny host-test harness (same spirit as caltrain's plain asserts).
// CHECK(cond), CHECK_NEAR(a, b, tol) and CHECK_STR(a, b) count failures;
// TEST_MAIN_END() prints a summary and makes main() return non-zero on any failure.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>

static int g_fail = 0, g_pass = 0;

#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

#define CHECK_NEAR(a, b, tol) do { double _a = (a), _b = (b); \
    if (std::fabs(_a - _b) <= (tol)) ++g_pass; else { ++g_fail; \
    std::printf("FAIL %s:%d  %s = %.6f, want %.6f (tol %g)\n", __FILE__, __LINE__, #a, _a, _b, (double)(tol)); } } while (0)

#define CHECK_STR(a, b) do { const char* _a = (a); const char* _b = (b); \
    if (std::strcmp(_a, _b) == 0) ++g_pass; else { ++g_fail; \
    std::printf("FAIL %s:%d  %s = \"%s\", want \"%s\"\n", __FILE__, __LINE__, #a, _a, _b); } } while (0)

#define TEST_MAIN_END() do { std::printf("%s: %d passed, %d failed\n", __FILE__, g_pass, g_fail); \
    return g_fail ? 1 : 0; } while (0)
