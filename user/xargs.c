// user/xargs.c

#include "kernel/types.h"
#include "user.h"
#include "kernel/param.h"    

#define MAXLINE 512

int
main(int argc, char *argv[])
{
    if (argc < 2) {
        printf("Usage: xargs command [args...]\n");
        exit(0);
    }

    char line[MAXLINE];
    int len = 0;
    char c;
    while (read(0, &c, 1) == 1) {
        if (c != '\n') {
            if (len < MAXLINE-1) {
                line[len++] = c;
            }
        } else {
            line[len] = '\0';
            char *xargv[MAXARG];
            int n = 0;
            for (int i = 1; i < argc && n < MAXARG-1; i++) {
                xargv[n++] = argv[i];
            }
            if (n < MAXARG-1) {
                xargv[n++] = line;
            }
            xargv[n] = 0;
            int pid;
            if ((pid = fork()) < 0) {
                printf("xargs: fork failed\n");
                exit(0);
            }
            if (pid == 0) {
                exec(xargv[0], xargv);
                printf("xargs: exec %s failed\n", xargv[0]);
                exit(0);
            } else {
                wait(0);
            }
            len = 0;
        }
    }
    if (len > 0) {
        line[len] = '\0';
        char *xargv[MAXARG];
        int n = 0;
        for (int i = 1; i < argc && n < MAXARG-1; i++) {
            xargv[n++] = argv[i];
        }
        if (n < MAXARG-1) {
            xargv[n++] = line;
        }
        xargv[n] = 0;

        int pid;
        if ((pid = fork()) < 0) {
            printf("xargs: fork failed\n");
            exit(0);
        }
        if (pid == 0) {
            exec(xargv[0], xargv);
            printf("xargs: exec %s failed\n", xargv[0]);
            exit(0);
        } else {
            wait(0);
        }
    }

    exit(0);
}
