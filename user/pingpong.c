// user/pingpong.c
#include "kernel/types.h"
#include "user.h"

int
main(int argc, char *argv[])
{
    int p1[2], p2[2];
    char buf;
    if (pipe(p1) < 0 || pipe(p2) < 0) {
        printf("pingpong: pipe creation failed\n");
        exit(0);
    }

    int pid = fork();
    if (pid < 0) {
        printf("pingpong: fork failed\n");
        exit(0);
    }

    if (pid == 0) {
        close(p1[1]);   
        close(p2[0]);
        if (read(p1[0], &buf, 1) != 1) {
            printf("pingpong (child): read error\n");
            exit(0);
        }
        printf("%d: received ping\n", getpid());
        if (write(p2[1], &buf, 1) != 1) {
            printf("pingpong (child): write error\n");
            exit(0);
        }

        exit(0);
    } else {
        close(p1[0]); 
        close(p2[1]); 
        buf = 'x';
        if (write(p1[1], &buf, 1) != 1) {
            printf("pingpong (parent): write error\n");
            exit(0);
        }
        if (read(p2[0], &buf, 1) != 1) {
            printf("pingpong (parent): read error\n");
            exit(0);
        }
        printf("%d: received pong\n", getpid());

        exit(0);
    }
}
