/* uname: print the system name and version. */
#include "hy.h"

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    hy_puts("Hydrogen " HYDROGEN_VERSION " x86_64\n");
    return 0;
}
