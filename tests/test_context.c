#include "context.h"
#include "fake_runner.h"
#include "platform.h"
#include "support.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>

UTEST(context, opens_from_a_filled_configuration) {
    humno_config config;
    support_fixture_config(&config, "laptop", HUMNO_OS_LINUX);
    FILE *log = platform_temporary_file();
    command_runner runner = fake_runner_create(log);
    humno_context context;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_context_open_with(&context, config, &runner, stdout, &errors));
    ASSERT_STREQ("workstation", context.overlay.setup);
    ASSERT_TRUE(catalog_find(&context.available.apps, "steam") != NULL);
    ASSERT_TRUE(string_list_contains(&context.expected.packages, "steam"));
    ASSERT_FALSE(context.overlay_changed);
    humno_context_close(&context);
    fake_runner_free(&runner);
    fclose(log);
    error_list_free(&errors);
}

UTEST(context, closing_a_context_that_failed_to_open_is_safe) {
    humno_config config;
    support_fixture_config(&config, "laptop", HUMNO_OS_LINUX);
    free(config.catalog_directory);
    config.catalog_directory = text_duplicate(HUMNO_TEST_FIXTURES "/no-catalog");
    humno_context context;
    error_list errors;
    error_list_init(&errors);
    ASSERT_FALSE(humno_context_open_with(&context, config, NULL, stdout, &errors));
    humno_context_close(&context);
    error_list_free(&errors);
}

UTEST(context, a_privileged_command_goes_through_sudo_unless_already_administrator) {
    humno_config config;
    support_fixture_config(&config, "laptop", HUMNO_OS_LINUX);
    FILE *log = platform_temporary_file();
    command_runner runner = fake_runner_create(log);
    humno_context context;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_context_open_with(&context, config, &runner, stdout, &errors));
    const char *const arguments[] = { "pacman", "-S", "steam", NULL };
    context.administrator = false;
    ASSERT_EQ(0, humno_context_run_privileged(&context, arguments, &errors));
    ASSERT_TRUE(fake_runner_ran(&runner, "sudo pacman -S steam"));
    context.administrator = true;
    ASSERT_EQ(0, humno_context_run_privileged(&context, arguments, &errors));
    ASSERT_TRUE(fake_runner_ran(&runner, "pacman -S steam"));
    ASSERT_EQ((size_t)1, fake_runner_count(&runner, "sudo "));
    humno_context_close(&context);
    fake_runner_free(&runner);
    fclose(log);
    error_list_free(&errors);
}

UTEST(context, windows_never_prefixes_sudo) {
    humno_config config;
    support_fixture_config(&config, "laptop", HUMNO_OS_WINDOWS);
    FILE *log = platform_temporary_file();
    command_runner runner = fake_runner_create(log);
    humno_context context;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_context_open_with(&context, config, &runner, stdout, &errors));
    context.administrator = false;
    const char *const arguments[] = { "winget", "install", "Valve.Steam", NULL };
    ASSERT_EQ(0, humno_context_run_privileged(&context, arguments, &errors));
    ASSERT_TRUE(fake_runner_ran(&runner, "winget install Valve.Steam"));
    ASSERT_EQ((size_t)0, fake_runner_count(&runner, "sudo "));
    humno_context_close(&context);
    fake_runner_free(&runner);
    fclose(log);
    error_list_free(&errors);
}
