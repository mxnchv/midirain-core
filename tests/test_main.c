#include <stdio.h>

#include "check.h"

int g_checks, g_failures;

void test_tables(void);
void test_engine(void);
void test_parity(void);
void test_grid(void);
void test_voices(void);
void test_instance(void);
void test_ui(void);
void test_draw(void);

int main(void) {
    test_tables();
    test_engine();
    test_parity();
    test_grid();
    test_voices();
    test_instance();
    test_ui();
    test_draw();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
