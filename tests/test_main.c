#include <stdio.h>

#include "check.h"

int g_checks, g_failures;

void test_tables(void);

int main(void) {
    test_tables();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
