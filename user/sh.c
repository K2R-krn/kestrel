// sh: a small Unix shell. Each command runs as  fork() -> exec() -> wait(),
// exactly like bash. A trailing '&' runs it in the background.
#include "user.h"

#define MAXARGS 16

static int parse(char *line, char **argv, int *bg)
{
    int argc = 0;
    *bg = 0;
    char *s = line;
    while (*s && argc < MAXARGS) {
        while (*s == ' ' || *s == '\t' || *s == '\n') *s++ = 0;
        if (!*s) break;
        argv[argc++] = s;
        while (*s && *s != ' ' && *s != '\t' && *s != '\n') s++;
    }
    if (argc > 0 && strcmp(argv[argc - 1], "&") == 0) {
        *bg = 1;
        argc--;
    }
    argv[argc] = 0;
    return argc;
}

static void help(void)
{
    printf("Built-ins: help, exit.  Add '&' to run in the background.\n");
    printf("Ctrl-P prints the process table.  Programs:\n");
    progs();
}

int main(void)
{
    static char line[128];
    char *argv[MAXARGS + 1];

    printf("\nWelcome to Kestrel. Type 'help' to see the programs.\n");
    for (;;) {
        printf("kestrel$ ");
        gets(line, sizeof(line));
        if (line[0] == 0)              // Ctrl-D on an empty line
            exit(0);
        int bg;
        int argc = parse(line, argv, &bg);
        if (argc == 0)
            continue;
        if (strcmp(argv[0], "help") == 0) { help(); continue; }
        if (strcmp(argv[0], "exit") == 0) exit(0);

        int pid = fork();
        if (pid < 0) {
            printf("sh: fork failed\n");
            continue;
        }
        if (pid == 0) {
            exec(argv[0], argv);
            printf("sh: %s: no such program (try 'help')\n", argv[0]);
            exit(127);
        }
        if (bg) {
            printf("[%d]\n", pid);
            continue;
        }
        int status, w;
        while ((w = wait(&status)) >= 0) {
            if (w == pid) {
                if (status != 0)
                    printf("[pid %d exited with status %d]\n", w, status);
                break;
            }
            printf("[%d done, status %d]\n", w, status);   // a background job
        }
    }
}
