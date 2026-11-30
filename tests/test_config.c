#include "config.h"
#include "file_tree.h"
#include "platform.h"
#include "support.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

static void write_setup_file(const char *directory, const char *text) {
    char *path = path_join(directory, "setup.toml");
    error_list errors;
    error_list_init(&errors);
    file_write_text(path, text, &errors);
    error_list_free(&errors);
    free(path);
}

UTEST(config, setup_toml_gives_every_value) {
    support_clear_environment();
    char *state = support_work_directory("config-file");
    write_setup_file(state, "device = \"laptop\"\ndata = \"/srv/data\"\ncatalog = \"/srv/catalog\"\n"
                            "chezmoi = \"/opt/chezmoi\"\n");
    platform_set_environment("HUMNO_STATE", state);
    humno_config config;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_config_load(&config, &errors));
    ASSERT_EQ((size_t)0, errors.count);
    ASSERT_STREQ("laptop", config.device);
    ASSERT_STREQ("/srv/data", config.data_directory);
    ASSERT_STREQ("/srv/catalog", config.catalog_directory);
    ASSERT_STREQ("/opt/chezmoi", config.chezmoi);
    ASSERT_STREQ(state, config.state_directory);
    ASSERT_STREQ("/", config.system_root);
    ASSERT_TRUE(config.home_directory != NULL);
    ASSERT_EQ(humno_config_current_os(), config.os);
    humno_config_free(&config);
    error_list_free(&errors);
    support_clear_environment();
    free(state);
}

UTEST(config, the_environment_overrides_setup_toml) {
    support_clear_environment();
    char *state = support_work_directory("config-override");
    write_setup_file(state, "device = \"laptop\"\ndata = \"/srv/data\"\ncatalog = \"/srv/catalog\"\n");
    platform_set_environment("HUMNO_STATE", state);
    platform_set_environment("HUMNO_DEVICE", "desktop");
    platform_set_environment("HUMNO_CATALOG", "/other/catalog");
    platform_set_environment("HUMNO_CHEZMOI", "/usr/local/bin/chezmoi");
    humno_config config;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_config_load(&config, &errors));
    ASSERT_STREQ("desktop", config.device);
    ASSERT_STREQ("/srv/data", config.data_directory);
    ASSERT_STREQ("/other/catalog", config.catalog_directory);
    ASSERT_STREQ("/usr/local/bin/chezmoi", config.chezmoi);
    humno_config_free(&config);
    error_list_free(&errors);
    support_clear_environment();
    free(state);
}

UTEST(config, the_environment_alone_is_enough_and_chezmoi_defaults_to_the_path) {
    support_clear_environment();
    char *state = support_work_directory("config-environment");
    platform_set_environment("HUMNO_STATE", state);
    platform_set_environment("HUMNO_DEVICE", "laptop");
    platform_set_environment("HUMNO_DATA", "/srv/data");
    platform_set_environment("HUMNO_CATALOG", "/srv/catalog");
    humno_config config;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_config_load(&config, &errors));
    ASSERT_STREQ("chezmoi", config.chezmoi);
    humno_config_free(&config);
    error_list_free(&errors);
    support_clear_environment();
    free(state);
}

UTEST(config, an_unknown_data_folder_is_named_with_its_variable) {
    support_clear_environment();
    char *state = support_work_directory("config-missing");
    platform_set_environment("HUMNO_STATE", state);
    platform_set_environment("HUMNO_DEVICE", "laptop");
    platform_set_environment("HUMNO_CATALOG", "/srv/catalog");
    humno_config config;
    error_list errors;
    error_list_init(&errors);
    ASSERT_FALSE(humno_config_load(&config, &errors));
    ASSERT_TRUE(error_list_mentions(&errors, "HUMNO_DATA"));
    ASSERT_FALSE(error_list_mentions(&errors, "HUMNO_DEVICE"));
    humno_config_free(&config);
    error_list_free(&errors);
    support_clear_environment();
    free(state);
}

UTEST(config, a_device_must_be_an_identifier) {
    support_clear_environment();
    char *state = support_work_directory("config-device");
    platform_set_environment("HUMNO_STATE", state);
    platform_set_environment("HUMNO_DEVICE", "My Laptop");
    platform_set_environment("HUMNO_DATA", "/srv/data");
    platform_set_environment("HUMNO_CATALOG", "/srv/catalog");
    humno_config config;
    error_list errors;
    error_list_init(&errors);
    ASSERT_FALSE(humno_config_load(&config, &errors));
    ASSERT_TRUE(error_list_mentions(&errors, "'My Laptop' is not a device name"));
    humno_config_free(&config);
    error_list_free(&errors);
    support_clear_environment();
    free(state);
}

UTEST(config, an_unknown_key_in_setup_toml_is_refused) {
    support_clear_environment();
    char *state = support_work_directory("config-unknown");
    write_setup_file(state, "device = \"laptop\"\ndata = \"/d\"\ncatalog = \"/c\"\ndevcie = \"x\"\n");
    platform_set_environment("HUMNO_STATE", state);
    humno_config config;
    error_list errors;
    error_list_init(&errors);
    ASSERT_FALSE(humno_config_load(&config, &errors));
    ASSERT_TRUE(error_list_mentions(&errors, "unknown key"));
    humno_config_free(&config);
    error_list_free(&errors);
    support_clear_environment();
    free(state);
}

UTEST(config, save_writes_what_load_reads_back) {
    support_clear_environment();
    char *base = support_work_directory("config-save");
    char *state = path_join(base, "nested/state");
    char *setup_file = path_join(state, "setup.toml");
    remove(setup_file);
    humno_config config;
    support_fixture_config(&config, "laptop", humno_config_current_os());
    free(config.state_directory);
    config.state_directory = text_duplicate(state);
    free(config.data_directory);
    config.data_directory = text_duplicate("C:\\data \"x\"");
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_config_save(&config, &errors));
    humno_config_free(&config);
    char *text = NULL;
    ASSERT_TRUE(file_read_all(setup_file, &text, &errors));
    ASSERT_TRUE(strstr(text, "data = \"C:\\\\data \\\"x\\\"\"\n") != NULL);
    platform_set_environment("HUMNO_STATE", state);
    ASSERT_TRUE(humno_config_load(&config, &errors));
    ASSERT_STREQ("laptop", config.device);
    ASSERT_STREQ("C:\\data \"x\"", config.data_directory);
    ASSERT_STREQ(FIXTURE_CATALOG, config.catalog_directory);
    humno_config_free(&config);
    error_list_free(&errors);
    support_clear_environment();
    free(text);
    free(setup_file);
    free(state);
    free(base);
}

UTEST(config, the_paths_live_in_the_data_repo_and_the_state_folder) {
    humno_config config;
    support_fixture_config(&config, "laptop", HUMNO_OS_LINUX);
    char *overlay = humno_config_overlay_path(&config);
    char *overlays = humno_config_overlays_directory(&config);
    char *store = humno_config_store_directory(&config);
    char *key = humno_config_key_path(&config);
    char *chezmoi_state = humno_config_chezmoi_state_path(&config);
    ASSERT_STREQ(FIXTURE_DATA "/devices/laptop.toml", overlay);
    ASSERT_STREQ(FIXTURE_DATA "/devices", overlays);
    ASSERT_STREQ(FIXTURE_DATA "/settings", store);
    ASSERT_STREQ(HUMNO_TEST_WORK "/age.key", key);
    ASSERT_STREQ(HUMNO_TEST_WORK "/chezmoi.boltdb", chezmoi_state);
    free(overlay);
    free(overlays);
    free(store);
    free(key);
    free(chezmoi_state);
    humno_config_free(&config);
}

UTEST(config, without_humno_state_the_platform_folder_is_used) {
    support_clear_environment();
    char *base = support_work_directory("config-default");
#ifdef _WIN32
    const char *variable = "LOCALAPPDATA";
#else
    const char *variable = "XDG_STATE_HOME";
#endif
    char *saved = getenv(variable) == NULL ? NULL : text_duplicate(getenv(variable));
    platform_set_environment(variable, base);
    humno_config config;
    error_list errors;
    error_list_init(&errors);
    humno_config_load(&config, &errors);
    char *expected = path_join(base, "humno");
    ASSERT_STREQ(expected, config.state_directory);
    platform_set_environment(variable, saved == NULL ? "" : saved);
    humno_config_free(&config);
    error_list_free(&errors);
    free(expected);
    free(saved);
    free(base);
}
