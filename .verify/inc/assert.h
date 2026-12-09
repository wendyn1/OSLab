#ifndef ASSERT_H
#define ASSERT_H
#include <stdio.h>
#include <stdlib.h>
#define assert(x) do { if (!(x)) { printf("ASSERT FAIL %s:%d %s\n", __FILE__, __LINE__, #x); exit(2); } } while (0)
#endif
