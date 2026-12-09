/*
 * Death test: NOVA_ASSERT must print a diagnostic and abort. Run through
 * run_death_test.cmake / run_death_test.py, which require abnormal
 * termination and the expected diagnostic in the output.
 */
#include <novadev/errors.h>

#include <stdio.h>

#include "nt_nodialog.h"

int main(int argc, char **argv)
{
    int value = argc; /* not a constant: prevents the compiler folding the check */
    (void)argv;
    nt_disable_crash_dialogs();
    NOVA_ASSERT(value == 1);          /* passes */
    NOVA_ASSERT(value == 12345);      /* fails: aborts */
    fprintf(stdout, "NOT REACHED\n");
    return 0;
}
