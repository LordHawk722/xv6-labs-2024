// user/sleep.c
#include "kernel/types.h"
#include "user.h"

int
main(int argc, char *argv[])
{
    if (argc != 2) {
        printf("Usage: sleep TICKS\n");
        exit(0);
    }
    int ticks = atoi(argv[1]);
    if (ticks < 0) {
        printf("sleep: invalid number of ticks: %s\n", argv[1]);
        exit(0);
    }
    sleep(ticks);
    exit(0);
}
