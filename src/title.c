#include "envdiag.h"

#include <stdlib.h>
#include <string.h>

void print_program_title(FILE *out)
{
    fprintf(out, "envdiag %s - %s\n", ENVDIAG_VERSION, ENVDIAG_MADE_BY);
}

void print_command_title(FILE *out, const char *command)
{
    char *title = NULL;
    size_t len;
    size_t i;

    if (command == NULL || command[0] == '\0')
        command = "envdiag";

    xasprintf(&title, "envdiag %s - %s", command, ENVDIAG_MADE_BY);
    len = strlen(title);

    fprintf(out, "%s\n", title);
    for (i = 0; i < len; i++)
        fputc('=', out);
    fprintf(out, "\n\n");

    free(title);
}
