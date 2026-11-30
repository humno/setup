#include "context.h"

#include "text.h"

#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <unistd.h>
#endif

/** @implNote Windows reports false: winget asks for elevation through UAC itself. */
static bool process_is_administrator(void) {
#ifdef _WIN32
    return false;
#else
    return geteuid() == 0;
#endif
}

static void context_reset(humno_context *context, command_runner *runner, FILE *output) {
    memset(context, 0, sizeof *context);
    humno_overlay_init(&context->overlay);
    humno_expected_init(&context->expected);
    context->runner = runner;
    context->output = output;
    context->administrator = process_is_administrator();
}

static bool open_from_config(humno_context *context, error_list *errors) {
    const humno_config *config = &context->config;
    if (!catalog_load(config->catalog_directory, config->data_directory, &context->available, errors)) {
        return false;
    }
    char *overlay_path = humno_config_overlay_path(config);
    bool loaded = humno_overlay_load(overlay_path, &context->overlay, errors);
    free(overlay_path);
    return loaded && humno_expected_build(config, &context->available, &context->overlay, &context->expected, errors);
}

bool humno_context_open(humno_context *context, command_runner *runner, FILE *output, error_list *errors) {
    context_reset(context, runner, output);
    if (!humno_config_load(&context->config, errors)) {
        return false;
    }
    return open_from_config(context, errors);
}

bool humno_context_open_with(humno_context *context, humno_config config, command_runner *runner, FILE *output,
                             error_list *errors) {
    context_reset(context, runner, output);
    context->config = config;
    return open_from_config(context, errors);
}

void humno_context_close(humno_context *context) {
    humno_config_free(&context->config);
    catalog_free(&context->available);
    humno_overlay_free(&context->overlay);
    humno_expected_free(&context->expected);
}

static bool needs_sudo(const humno_context *context) {
    return context->config.os == HUMNO_OS_LINUX && !context->administrator;
}

int humno_context_run_privileged(humno_context *context, const char *const *arguments, error_list *errors) {
    if (!needs_sudo(context)) {
        return runner_run(context->runner, arguments, errors);
    }
    size_t count = 0;
    while (arguments[count] != NULL) {
        count++;
    }
    const char **prefixed = memory_allocate((count + 2) * sizeof *prefixed);
    prefixed[0] = "sudo";
    memcpy(prefixed + 1, arguments, (count + 1) * sizeof *prefixed);
    int status = runner_run(context->runner, prefixed, errors);
    free(prefixed);
    return status;
}
