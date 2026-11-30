#include "context.h"
#include "fake_runner.h"
#include "key.h"
#include "overlay.h"
#include "platform.h"
#include "settings_fixture.h"
#include "support.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

typedef struct key_case {
    settings_fixture fixture;
    command_runner runner;
    humno_config config;
    error_list errors;
    FILE *output;
} key_case;

static void open_case(key_case *test_case, const char *name, const char *device) {
    settings_fixture_create(&test_case->fixture, name);
    test_case->runner = fake_runner_create(stderr);
    fake_runner_answer(&test_case->runner, "chezmoi age-keygen --output", 0, "AGE-SECRET-KEY-1NEVERSHOWN\n");
    fake_runner_answer(&test_case->runner, "chezmoi age-keygen --convert", 0, "age1newdevice\n");
    test_case->config = settings_fixture_config(&test_case->fixture, device, HUMNO_OS_LINUX);
    error_list_init(&test_case->errors);
    test_case->output = platform_temporary_file();
}

static bool init_case(key_case *test_case) {
    return humno_key_init(&test_case->config, &test_case->runner, test_case->output, &test_case->errors);
}

static void close_case(key_case *test_case) {
    humno_config_free(&test_case->config);
    fake_runner_free(&test_case->runner);
    error_list_free(&test_case->errors);
    fclose(test_case->output);
    settings_fixture_free(&test_case->fixture);
}

static char *overlay_recipient(const key_case *test_case, const char *device) {
    char *relative = text_format("devices/%s.toml", device);
    char *path = path_join(test_case->fixture.data, relative);
    humno_overlay overlay;
    error_list errors;
    error_list_init(&errors);
    humno_overlay_load(path, &overlay, &errors);
    char *recipient = overlay.age_recipient == NULL ? text_duplicate("(none)") : text_duplicate(overlay.age_recipient);
    humno_overlay_free(&overlay);
    error_list_free(&errors);
    free(path);
    free(relative);
    return recipient;
}

UTEST(key, init_creates_the_identity_and_writes_its_recipient) {
    key_case test_case;
    open_case(&test_case, "key-init", "newbox");
    settings_fixture_write(test_case.fixture.state, "age.key", "");
    char *key_path = path_join(test_case.fixture.state, "age.key");
    remove(key_path);
    ASSERT_TRUE(init_case(&test_case));
    char *keygen = text_format("chezmoi age-keygen --output %s --config ", key_path);
    ASSERT_EQ((size_t)1, fake_runner_count(&test_case.runner, keygen));
    char *convert = text_format("chezmoi age-keygen --convert %s --config ", key_path);
    ASSERT_EQ((size_t)1, fake_runner_count(&test_case.runner, convert));
    char *recipient = overlay_recipient(&test_case, "newbox");
    ASSERT_STREQ("age1newdevice", recipient);
    ASSERT_TRUE(settings_fixture_exists(test_case.fixture.state, "setup.toml"));
    char *output = support_stream_text(test_case.output);
    ASSERT_TRUE(strstr(output, "newbox.toml") != NULL);
    ASSERT_TRUE(strstr(output, "commit") != NULL);
    ASSERT_TRUE(strstr(output, "AGE-SECRET-KEY") == NULL);
    free(output);
    free(recipient);
    free(convert);
    free(keygen);
    free(key_path);
    close_case(&test_case);
}

UTEST(key, init_keeps_an_existing_identity_and_the_rest_of_the_overlay) {
    key_case test_case;
    open_case(&test_case, "key-init-existing", "pc");
    settings_fixture_write(test_case.fixture.state, "age.key", "# identity\n");
    ASSERT_TRUE(init_case(&test_case));
    ASSERT_EQ((size_t)0, fake_runner_count(&test_case.runner, "chezmoi age-keygen --output"));
    char *recipient = overlay_recipient(&test_case, "pc");
    ASSERT_STREQ("age1newdevice", recipient);
    free(recipient);
    char *overlay = settings_fixture_read(test_case.fixture.data, "devices/pc.toml");
    ASSERT_TRUE(strstr(overlay, "setup = \"workstation\"") != NULL);
    ASSERT_TRUE(strstr(overlay, "git/extra.conf") != NULL);
    free(overlay);
    close_case(&test_case);
}

UTEST(key, init_refuses_what_is_no_recipient) {
    key_case test_case;
    open_case(&test_case, "key-init-garbage", "pc");
    settings_fixture_write(test_case.fixture.state, "age.key", "# identity\n");
    fake_runner_answer(&test_case.runner, "chezmoi age-keygen --convert", 0, "something else\n");
    ASSERT_FALSE(init_case(&test_case));
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "no age recipient"));
    char *recipient = overlay_recipient(&test_case, "pc");
    ASSERT_STREQ("age1pc", recipient);
    free(recipient);
    close_case(&test_case);
}

UTEST(key, init_fails_when_chezmoi_fails) {
    key_case test_case;
    open_case(&test_case, "key-init-fails", "newbox");
    fake_runner_answer(&test_case.runner, "chezmoi age-keygen --output", 1, "chezmoi: cannot write\n");
    ASSERT_FALSE(init_case(&test_case));
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "cannot write"));
    ASSERT_EQ((size_t)0, fake_runner_count(&test_case.runner, "chezmoi age-keygen --convert"));
    close_case(&test_case);
}

typedef struct rekey_case {
    key_case base;
    humno_context context;
    bool opened;
} rekey_case;

static void open_rekey(rekey_case *test_case, const char *name) {
    open_case(&test_case->base, name, "pc");
    humno_config config = settings_fixture_config(&test_case->base.fixture, "pc", HUMNO_OS_LINUX);
    test_case->opened = humno_context_open_with(&test_case->context, config, &test_case->base.runner,
                                                test_case->base.output, &test_case->base.errors);
}

static void close_rekey(rekey_case *test_case) {
    humno_context_close(&test_case->context);
    close_case(&test_case->base);
}

UTEST(key, rekey_decrypts_and_encrypts_every_stored_secret_in_place) {
    rekey_case test_case;
    open_rekey(&test_case, "key-rekey");
    ASSERT_TRUE(test_case.opened);
    settings_fixture_write(test_case.base.fixture.state, "age.key", "# identity\n");
    settings_fixture_write(test_case.base.fixture.data, "settings/spotify/token.age", "x\n");
    ASSERT_TRUE(humno_key_rekey(&test_case.context, &test_case.base.errors));
    const command_runner *runner = &test_case.base.runner;
    ASSERT_EQ((size_t)2, fake_runner_count(runner, "chezmoi decrypt --output "));
    ASSERT_EQ((size_t)2, fake_runner_count(runner, "chezmoi encrypt --output "));
    char *sealed = path_join(test_case.base.fixture.data, "settings/git/credentials.age");
    const string_list *commands = fake_runner_commands(runner);
    bool decrypted_then_encrypted = false;
    for (size_t index = 0; index + 1 < commands->count; index++) {
        char *encrypt = text_format("chezmoi encrypt --output %s ", sealed);
        decrypted_then_encrypted = decrypted_then_encrypted ||
                                   (strstr(commands->items[index], "chezmoi decrypt") != NULL &&
                                    strstr(commands->items[index], sealed) != NULL &&
                                    strncmp(commands->items[index + 1], encrypt, strlen(encrypt)) == 0);
        free(encrypt);
    }
    ASSERT_TRUE(decrypted_then_encrypted);
    free(sealed);
    char *output = support_stream_text(test_case.base.output);
    ASSERT_TRUE(strstr(output, "2 secrets") != NULL);
    free(output);
    close_rekey(&test_case);
}

UTEST(key, rekey_needs_this_device_s_identity) {
    rekey_case test_case;
    open_rekey(&test_case, "key-rekey-no-key");
    ASSERT_FALSE(humno_key_rekey(&test_case.context, &test_case.base.errors));
    ASSERT_TRUE(error_list_mentions(&test_case.base.errors, "humno-setup init"));
    ASSERT_EQ((size_t)0, fake_runner_count(&test_case.base.runner, "chezmoi"));
    close_rekey(&test_case);
}

UTEST(key, rekey_needs_a_recipient) {
    rekey_case test_case;
    open_rekey(&test_case, "key-rekey-no-recipient");
    settings_fixture_write(test_case.base.fixture.state, "age.key", "# identity\n");
    settings_fixture_write(test_case.base.fixture.data, "devices/pc.toml", "setup = \"workstation\"\n");
    settings_fixture_write(test_case.base.fixture.data, "devices/laptop.toml", "setup = \"workstation\"\n");
    ASSERT_FALSE(humno_key_rekey(&test_case.context, &test_case.base.errors));
    ASSERT_TRUE(error_list_mentions(&test_case.base.errors, "age_recipient"));
    close_rekey(&test_case);
}
