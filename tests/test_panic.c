/*
 * Death test: NOVA_ASSERT must print a diagnostic and abort. CTest checks the
 * output with PASS_REGULAR_EXPRESSION, so a non-aborting run fails the test.
 */
#include <novadev/errors.h>

#include <stdio.h>

int main(int argc, char **argv)
{
    int value = argc; /* not a constant: prevents the compiler folding the check */
    (void)argv;
    NOVA_ASSERT(value == 1);          /* passes */
    NOVA_ASSERT(value == 12345);      /* fails: aborts */
    fprintf(stdout, "NOT REACHED\n");
    return 0;
}
