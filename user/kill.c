#include "user.h"

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: kill pid...\n");
        return 1;
    }
    for (int i = 1; i < argc; i++)
        if (kill(atoi(argv[i])) < 0)
            printf("kill: no process %s\n", argv[i]);
    return 0;
}
