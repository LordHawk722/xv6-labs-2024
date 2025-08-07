// user/primes.c

#include "kernel/types.h"
#include "user.h"

#define MAX 280
void primes(int) __attribute__((noreturn));
void primes(int rd)
{
    int p;
    if (read(rd, &p, sizeof(p)) != sizeof(p)) {
        exit(0);
    }
    printf("prime %d\n", p);
    int pfd[2];
    if (pipe(pfd) < 0) {
        printf("primes: pipe failed\n");
        exit(0);
    }

    int pid = fork();
    if (pid < 0) {
        printf("primes: fork failed\n");
        exit(0);
    }

    if (pid == 0) {
        close(pfd[1]);  
        close(rd);      
        primes(pfd[0]); 
    } else {
        close(pfd[0]); 
        int n;
        while (read(rd, &n, sizeof(n)) == sizeof(n)) {
            if (n % p != 0) {
                write(pfd[1], &n, sizeof(n));
            }
        }
        close(pfd[1]);
        wait(0);
        exit(0);
    }
}

int
main(int argc, char *argv[])
{
    int p0[2];
    if (pipe(p0) < 0) {
        printf("primes: pipe failed\n");
        exit(0);
    }

    int pid = fork();
    if (pid < 0) {
        printf("primes: fork failed\n");
        exit(0);
    }

    if (pid == 0) {
        close(p0[1]);    
        primes(p0[0]);    
    } else {
        close(p0[0]);    
        for (int i = 2; i <= MAX; i++) {
            write(p0[1], &i, sizeof(i));
        }
        close(p0[1]);     
        wait(0);
        exit(0);
    }
}
