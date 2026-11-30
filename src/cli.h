#ifndef HUMNO_SETUP_CLI_H
#define HUMNO_SETUP_CLI_H

#include "command_runner.h"

#include <stdio.h>

int humno_cli_run(int argument_count, const char *const *arguments, FILE *output, FILE *error_output,
                  command_runner *runner);
const char *humno_cli_usage(void);

#endif
