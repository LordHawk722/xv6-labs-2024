// user/find.c

#include "kernel/types.h"
#include "kernel/stat.h"
#include "user.h"
#include "kernel/fcntl.h"
#include "kernel/fs.h"

#define MAXPATH 512

void find(char *path, char *target)
{
    char buf[MAXPATH];
    int fd;
    struct dirent de;
    struct stat st;
    if (stat(path, &st) < 0) {
        printf("find: cannot stat %s\n", path);
        return;
    }
    if (st.type == T_FILE) {
        char *p = path + strlen(path) - 1;
        while (p >= path && *p != '/')
            p--;
        p++;
        if (strcmp(p, target) == 0) {
            printf("%s\n", path);
        }
    }
    else if (st.type == T_DIR) {
        if ((fd = open(path, O_RDONLY)) < 0) {
            printf("find: cannot open %s\n", path);
            return;
        }
        int len = strlen(path);
        if (len + 1 + DIRSIZ + 1 > MAXPATH) {
            close(fd);
            return;
        }
        strcpy(buf, path);
        buf[len] = '/';
        buf[len+1] = 0;
        char *q = buf + len + 1;
        while (read(fd, &de, sizeof(de)) == sizeof(de)) {
            if (de.inum == 0)
                continue;
            char name[DIRSIZ+1];
            memmove(name, de.name, DIRSIZ);
            name[DIRSIZ] = 0;
            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
                continue;
            strcpy(q, name);
            find(buf, target);
        }
        close(fd);
    }
}

int
main(int argc, char *argv[])
{
    if (argc != 3) {
        printf("Usage: find <path> <name>\n");
        exit(0);
    }
    find(argv[1], argv[2]);
    exit(0);
}
