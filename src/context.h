#ifndef HUMNO_SETUP_CONTEXT_H
#define HUMNO_SETUP_CONTEXT_H

#include "catalog.h"
#include "command_runner.h"
#include "config.h"
#include "expected.h"
#include "overlay.h"

#include <stdbool.h>

/** Everything one command works with; every external program runs through `runner`, so tests can fake it. */
typedef struct humno_context {
    humno_config config;
    catalog available;
    humno_overlay overlay;
    humno_expected expected;
    command_runner *runner;
    FILE *output;
    bool administrator;
    bool overlay_changed;
} humno_context;

/** Loads the configuration, the catalog with the data repo's entries, the overlay and the expected set. */
bool humno_context_open(humno_context *context, command_runner *runner, FILE *output, error_list *errors);

/** For tests: opens from a configuration filled by the caller, which the context then owns. */
bool humno_context_open_with(humno_context *context, humno_config config, command_runner *runner, FILE *output,
                             error_list *errors);
void humno_context_close(humno_context *context);

/** Runs a command that changes the system, through sudo when this process is not already privileged. */
int humno_context_run_privileged(humno_context *context, const char *const *arguments, error_list *errors);

#endif
