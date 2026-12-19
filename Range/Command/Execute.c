/* Command Range's one piece of C beyond the compiler: `range run` becomes
 * the program it built. Range cannot hand C a list of words yet, so the
 * program is given the words `range` itself was started with, from position
 * `from` on, read from the system as Range's argument(at:) reads them. */
#include <crt_externs.h>
#include <stdio.h>
#include <unistd.h>

int execute(const char *program, long from)
{
    int count = *_NSGetArgc();
    char **words = *_NSGetArgv();
    if (from < 1 || from > count) from = count;
    /* The program's own name first, then the words after `from`. */
    char *arguments[count - from + 2];
    arguments[0] = (char *)program;
    for (int i = (int)from; i < count; ++i) arguments[i - from + 1] = words[i];
    arguments[count - from + 1] = NULL;
    execv(program,arguments);
    perror(program);
    return 127;
}
