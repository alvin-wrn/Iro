/* The whole test framework. */
#ifndef IRO_TEST_H
#define IRO_TEST_H

#include <stdio.h>

static int checks, bad;
#define CHECK(x) (checks++, (x) ? (void)0 : (void)(bad++, printf("%s:%d: %s\n", __FILE__, __LINE__, #x)))
#define REPORT(name) (printf("%-8s %d checks, %d wrong\n", name, checks, bad), bad != 0)

#endif
