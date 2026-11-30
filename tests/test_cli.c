#include "cli.h"
#include "exit_codes.h"
#include "fake_runner.h"
#include "platform.h"
#include "support.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

typedef struct cli_outcome {
    int exit_code;
    char *output;
    char *error_output;
} cli_outcome;

static cli_outcome run_cli(const char *const *arguments, int count) {
    FILE *output = platform_temporary_file();
    FILE *error_output = platform_temporary_file();
    command_runner runner = fake_runner_create(error_output);
    cli_outcome outcome;
    outcome.exit_code = humno_cli_run(count, arguments, output, error_output, &runner);
    outcome.output = support_stream_text(output);
    outcome.error_output = support_stream_text(error_output);
    fake_runner_free(&runner);
    fclose(output);
    fclose(error_output);
    return outcome;
}

static void free_outcome(cli_outcome *outcome) {
    free(outcome->output);
    free(outcome->error_output);
}

static void use_fixture_device(const char *device) {
    support_clear_environment();
    char *state = support_work_directory("cli-state");
    platform_set_environment("HUMNO_STATE", state);
    platform_set_environment("HUMNO_DEVICE", device);
    platform_set_environment("HUMNO_DATA", FIXTURE_DATA);
    platform_set_environment("HUMNO_CATALOG", FIXTURE_CATALOG);
    free(state);
}

UTEST(cli, without_a_command_prints_the_usage) {
    const char *const arguments[] = { "humno-setup" };
    cli_outcome outcome = run_cli(arguments, 1);
    ASSERT_EQ(HUMNO_EXIT_USAGE, outcome.exit_code);
    ASSERT_STREQ(humno_cli_usage(), outcome.error_output);
    ASSERT_STREQ("", outcome.output);
    free_outcome(&outcome);
}

UTEST(cli, version_prints_the_program_and_its_version) {
    const char *const arguments[] = { "humno-setup", "--version" };
    cli_outcome outcome = run_cli(arguments, 2);
    ASSERT_EQ(HUMNO_EXIT_OK, outcome.exit_code);
    ASSERT_STREQ("humno-setup " HUMNO_VERSION "\n", outcome.output);
    free_outcome(&outcome);
}

UTEST(cli, help_prints_the_usage_on_the_output) {
    const char *const arguments[] = { "humno-setup", "--help" };
    cli_outcome outcome = run_cli(arguments, 2);
    ASSERT_EQ(HUMNO_EXIT_OK, outcome.exit_code);
    ASSERT_STREQ(humno_cli_usage(), outcome.output);
    free_outcome(&outcome);
}

UTEST(cli, an_unknown_command_prints_the_usage) {
    const char *const arguments[] = { "humno-setup", "sync" };
    cli_outcome outcome = run_cli(arguments, 2);
    ASSERT_EQ(HUMNO_EXIT_USAGE, outcome.exit_code);
    ASSERT_STREQ(humno_cli_usage(), outcome.error_output);
    free_outcome(&outcome);
}

UTEST(cli, keep_without_a_thing_prints_the_usage) {
    const char *const arguments[] = { "humno-setup", "keep" };
    cli_outcome outcome = run_cli(arguments, 2);
    ASSERT_EQ(HUMNO_EXIT_USAGE, outcome.exit_code);
    free_outcome(&outcome);
}

UTEST(cli, keep_of_an_unknown_kind_of_thing_is_a_usage_error) {
    use_fixture_device("laptop");
    const char *const arguments[] = { "humno-setup", "keep", "gadget:toaster" };
    cli_outcome outcome = run_cli(arguments, 3);
    ASSERT_EQ(HUMNO_EXIT_USAGE, outcome.exit_code);
    ASSERT_TRUE(strstr(outcome.error_output, "'gadget:toaster' is no thing humno-setup knows") != NULL);
    free_outcome(&outcome);
    support_clear_environment();
}

UTEST(cli, a_context_command_without_a_device_is_an_environment_error) {
    use_fixture_device("laptop");
    platform_set_environment("HUMNO_DEVICE", "");
    const char *const arguments[] = { "humno-setup", "status" };
    cli_outcome outcome = run_cli(arguments, 2);
    ASSERT_EQ(HUMNO_EXIT_ENVIRONMENT, outcome.exit_code);
    ASSERT_TRUE(strstr(outcome.error_output, "HUMNO_DEVICE") != NULL);
    free_outcome(&outcome);
    support_clear_environment();
}

UTEST(cli, init_reads_its_options_by_their_flags) {
    use_fixture_device("laptop");
    const char *const arguments[] = { "humno-setup", "init",      "--device",  "laptop", "--data", FIXTURE_DATA,
                                      "--catalog",   FIXTURE_CATALOG, "--chezmoi", "chezmoi" };
    cli_outcome outcome = run_cli(arguments, 10);
    ASSERT_NE(HUMNO_EXIT_USAGE, outcome.exit_code);
    ASSERT_TRUE(strstr(outcome.error_output, "is not an option") == NULL);
    free_outcome(&outcome);
    support_clear_environment();
}

UTEST(cli, init_with_an_unknown_option_is_a_usage_error) {
    const char *const arguments[] = { "humno-setup", "init", "--colour", "blue" };
    cli_outcome outcome = run_cli(arguments, 4);
    ASSERT_EQ(HUMNO_EXIT_USAGE, outcome.exit_code);
    ASSERT_TRUE(strstr(outcome.error_output, "'--colour' is not an option") != NULL);
    free_outcome(&outcome);
}
