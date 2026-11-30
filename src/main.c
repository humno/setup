#include "cli.h"

#include <stdio.h>

int main(int argument_count, char **arguments) {
    command_runner runner = command_runner_real(stderr);
    return humno_cli_run(argument_count, (const char *const *)arguments, stdout, stderr, &runner);
}
