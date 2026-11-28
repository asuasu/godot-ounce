#include <sys/prctl.h>

int prctl(int option, ...)
{
    return option == PR_SET_NAME ? 0 : -1;
}
