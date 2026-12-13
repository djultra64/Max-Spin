/* The single executor service: nothing before installation, the first
 * installation wins. Own work: djultra64. */
#include "nv2a_executor_service.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { ++failures; \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); } } while (0)

static int first_runs, second_runs;
static void first(void) { ++first_runs; }
static void second(void) { ++second_runs; }

int main(void)
{
    nv2a_executor_service_run();                 /* nothing installed */
    CHECK(!nv2a_executor_service_install(NULL));
    CHECK(nv2a_executor_service_install(first));
    CHECK(nv2a_executor_service_install(first));
    CHECK(!nv2a_executor_service_install(second));
    nv2a_executor_service_run();
    nv2a_executor_service_run();
    CHECK(first_runs == 2 && second_runs == 0);
    if (failures) return EXIT_FAILURE;
    puts("PASS: executor service installation and dispatch");
    return EXIT_SUCCESS;
}
