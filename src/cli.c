#include "cli.h"

#include "checks.h"
#include "context.h"
#include "exit_codes.h"
#include "key.h"
#include "options.h"
#include "report.h"

#include <stdlib.h>
#include <string.h>

typedef bool (*check_function)(humno_context *context, humno_report *report, error_list *errors);
typedef bool (*item_function)(humno_context *context, const humno_item *item, error_list *errors);

typedef struct check_part {
    const char *const *prefixes;
    check_function check;
    item_function keep;
    item_function drop;
} check_part;

static const char *const PACKAGE_PREFIXES[] = { "app:", "package:", "flatpak:", "winget:", NULL };
static const char *const SERVICE_PREFIXES[] = { "service:", "user-service:", NULL };
static const char *const FILE_PREFIXES[] = { "file:", NULL };
static const char *const SETTING_PREFIXES[] = { "setting:", NULL };
static const char *const CARRIED_PREFIXES[] = { "portable:", "backup:", NULL };
static const char *const SESSION_PREFIXES[] = { "session:", NULL };

static const check_part PARTS[] = {
    { PACKAGE_PREFIXES, humno_packages_check, humno_packages_keep, humno_packages_drop },
    { SERVICE_PREFIXES, humno_services_check, humno_services_keep, humno_services_drop },
    { FILE_PREFIXES, humno_system_files_check, humno_system_files_keep, humno_system_files_drop },
    { SETTING_PREFIXES, humno_settings_check, humno_settings_keep, humno_settings_drop },
    { CARRIED_PREFIXES, humno_carried_check, humno_carried_keep, humno_carried_drop },
    { SESSION_PREFIXES, humno_sessions_check, humno_sessions_keep, humno_sessions_drop },
};

const char *humno_cli_usage(void) {
    return "usage: humno-setup <command>\n"
           "\n"
           "    init --device NAME --data DIR --catalog DIR [--chezmoi PATH] [--layout FILE]\n"
           "                      remember this device, create its age key, write its recipient into its overlay\n"
           "    status            what differs between this machine and its overlay\n"
           "    keep <thing>      write the machine's state into the overlay or the settings store\n"
           "    drop <thing>      put the machine back to what the overlay and the store say\n"
           "    apply             write every stored setting onto this machine and link every carried path\n"
           "    rekey             encrypt every stored secret to every device's recipient\n";
}

static int finish(FILE *error_output, error_list *errors, int exit_code) {
    error_list_print(errors, error_output);
    error_list_free(errors);
    return exit_code;
}

static bool build_report(humno_context *context, humno_report *report, error_list *errors) {
    bool complete = true;
    for (size_t index = 0; index < COUNT_OF(PARTS); index++) {
        complete = PARTS[index].check(context, report, errors) && complete;
    }
    return complete;
}

static const check_part *part_of(const char *thing) {
    for (size_t index = 0; index < COUNT_OF(PARTS); index++) {
        for (const char *const *prefix = PARTS[index].prefixes; *prefix != NULL; prefix++) {
            if (strncmp(thing, *prefix, strlen(*prefix)) == 0) {
                return &PARTS[index];
            }
        }
    }
    return NULL;
}

static int command_status(humno_context *context, FILE *output, error_list *errors) {
    humno_report report;
    humno_report_init(&report);
    bool complete = build_report(context, &report, errors);
    humno_report_print(&report, output);
    humno_report_free(&report);
    return complete ? HUMNO_EXIT_OK : HUMNO_EXIT_ENVIRONMENT;
}

static bool save_overlay(humno_context *context, FILE *output, error_list *errors) {
    if (!context->overlay_changed) {
        return true;
    }
    char *path = humno_config_overlay_path(&context->config);
    bool saved = humno_overlay_save(path, &context->overlay, errors);
    if (saved) {
        fprintf(output, "wrote %s; commit it in %s with git\n", path, context->config.data_directory);
    }
    free(path);
    return saved;
}

static int command_item(humno_context *context, const char *thing, bool keep, FILE *output, error_list *errors) {
    const check_part *part = part_of(thing);
    if (part == NULL) {
        error_push(errors, NULL, 0, "'%s' is no thing humno-setup knows: status prints them", thing);
        return HUMNO_EXIT_USAGE;
    }
    humno_report report;
    humno_report_init(&report);
    if (!part->check(context, &report, errors)) {
        humno_report_free(&report);
        return HUMNO_EXIT_ENVIRONMENT;
    }
    const humno_item *item = humno_report_find(&report, thing);
    int exit_code = HUMNO_EXIT_OK;
    if (item == NULL) {
        error_push(errors, NULL, 0, "'%s' is no difference on this machine: status lists them", thing);
        exit_code = HUMNO_EXIT_INVALID;
    } else if (!(keep ? part->keep : part->drop)(context, item, errors) || !save_overlay(context, output, errors)) {
        exit_code = HUMNO_EXIT_INVALID;
    } else {
        fprintf(output, "%s %s\n", keep ? "kept" : "dropped", thing);
    }
    humno_report_free(&report);
    return exit_code;
}

static int command_init(const char *const *words, size_t count, FILE *output, FILE *error_output,
                        command_runner *runner) {
    named_option options[] = { { "--device", NULL }, { "--data", NULL }, { "--catalog", NULL },
                               { "--chezmoi", NULL }, { "--layout", NULL } };
    const char *problem = NULL;
    if (!options_read(words, count, options, COUNT_OF(options), &problem)) {
        fprintf(error_output, "init: '%s' is not an option with a value\n%s", problem, humno_cli_usage());
        return HUMNO_EXIT_USAGE;
    }
    error_list errors;
    error_list_init(&errors);
    humno_config config;
    humno_config_load(&config, &errors);
    error_list_free(&errors);
    error_list_init(&errors);
    char **fields[] = { &config.device, &config.data_directory, &config.catalog_directory, &config.chezmoi,
                        &config.layout_path };
    for (size_t index = 0; index < COUNT_OF(options); index++) {
        if (options[index].value != NULL) {
            free(*fields[index]);
            *fields[index] = text_duplicate(options[index].value);
        }
    }
    bool initialised = humno_key_init(&config, runner, output, &errors);
    humno_config_free(&config);
    return finish(error_output, &errors, initialised ? HUMNO_EXIT_OK : HUMNO_EXIT_ENVIRONMENT);
}

static int run_in_context(const char *command, const char *thing, FILE *output, FILE *error_output,
                          command_runner *runner) {
    error_list errors;
    error_list_init(&errors);
    humno_context context;
    if (!humno_context_open(&context, runner, output, &errors)) {
        humno_context_close(&context);
        return finish(error_output, &errors, HUMNO_EXIT_ENVIRONMENT);
    }
    int exit_code = HUMNO_EXIT_OK;
    if (strcmp(command, "status") == 0) {
        exit_code = command_status(&context, output, &errors);
    } else if (strcmp(command, "keep") == 0 || strcmp(command, "drop") == 0) {
        exit_code = command_item(&context, thing, strcmp(command, "keep") == 0, output, &errors);
    } else if (strcmp(command, "apply") == 0) {
        bool applied = humno_settings_apply(&context, &errors) && humno_carried_apply(&context, &errors) &&
                       humno_sessions_apply(&context, &errors);
        exit_code = applied ? HUMNO_EXIT_OK : HUMNO_EXIT_INVALID;
    } else {
        exit_code = humno_key_rekey(&context, &errors) ? HUMNO_EXIT_OK : HUMNO_EXIT_INVALID;
    }
    humno_context_close(&context);
    return finish(error_output, &errors, exit_code);
}

static bool takes_thing(const char *command) {
    return strcmp(command, "keep") == 0 || strcmp(command, "drop") == 0;
}

static bool is_context_command(const char *command) {
    return takes_thing(command) || strcmp(command, "status") == 0 || strcmp(command, "apply") == 0 ||
           strcmp(command, "rekey") == 0;
}

int humno_cli_run(int argument_count, const char *const *arguments, FILE *output, FILE *error_output,
                  command_runner *runner) {
    if (argument_count < 2) {
        fputs(humno_cli_usage(), error_output);
        return HUMNO_EXIT_USAGE;
    }
    const char *command = arguments[1];
    if (strcmp(command, "--version") == 0) {
        fprintf(output, "humno-setup %s\n", HUMNO_VERSION);
        return HUMNO_EXIT_OK;
    }
    if (strcmp(command, "--help") == 0) {
        fputs(humno_cli_usage(), output);
        return HUMNO_EXIT_OK;
    }
    if (strcmp(command, "init") == 0) {
        return command_init(arguments + 2, (size_t)(argument_count - 2), output, error_output, runner);
    }
    int expected_count = takes_thing(command) ? 3 : 2;
    if (!is_context_command(command) || argument_count != expected_count) {
        fputs(humno_cli_usage(), error_output);
        return HUMNO_EXIT_USAGE;
    }
    return run_in_context(command, takes_thing(command) ? arguments[2] : NULL, output, error_output, runner);
}
