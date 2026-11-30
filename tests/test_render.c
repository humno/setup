#include "context.h"
#include "fake_runner.h"
#include "file_tree.h"
#include "platform.h"
#include "render.h"
#include "settings_fixture.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

typedef struct render_case {
    settings_fixture fixture;
    command_runner runner;
    humno_context context;
    humno_settings_plan plan;
    error_list errors;
    bool opened;
    bool planned;
} render_case;

static void open_case(render_case *test_case, const char *name, const char *device, humno_os os) {
    memset(test_case, 0, sizeof *test_case);
    settings_fixture_create(&test_case->fixture, name);
    if (os == HUMNO_OS_WINDOWS) {
        settings_fixture_windows_environment(&test_case->fixture);
    }
    test_case->runner = fake_runner_create(stderr);
    error_list_init(&test_case->errors);
    humno_config config = settings_fixture_config(&test_case->fixture, device, os);
    test_case->opened = humno_context_open_with(&test_case->context, config, &test_case->runner, stdout,
                                                &test_case->errors);
    test_case->planned = false;
}

static void plan_case(render_case *test_case) {
    test_case->planned = humno_render_plan(&test_case->context, &test_case->plan, &test_case->errors);
}

static void close_case(render_case *test_case) {
    humno_render_plan_free(&test_case->plan);
    humno_context_close(&test_case->context);
    fake_runner_free(&test_case->runner);
    error_list_free(&test_case->errors);
    settings_fixture_free(&test_case->fixture);
    settings_fixture_restore_environment();
}

static const humno_setting_file *planned_file(const humno_settings_plan *plan, const char *app, const char *path) {
    for (size_t index = 0; index < plan->file_count; index++) {
        if (strcmp(plan->files[index].app, app) == 0 && strcmp(plan->files[index].path, path) == 0) {
            return &plan->files[index];
        }
    }
    return NULL;
}

static const humno_settings_app *planned_app(const humno_settings_plan *plan, const char *id) {
    for (size_t index = 0; index < plan->app_count; index++) {
        if (strcmp(plan->apps[index].id, id) == 0) {
            return &plan->apps[index];
        }
    }
    return NULL;
}

static char *in_home(const render_case *test_case, const char *relative) {
    return text_format("%s/%s", test_case->fixture.home, relative);
}

static bool notes_mention(const string_list *notes, const char *fragment) {
    for (size_t index = 0; index < notes->count; index++) {
        if (strstr(notes->items[index], fragment) != NULL) {
            return true;
        }
    }
    return false;
}

static void expect_name(int *utest_result, const char *target, bool encrypted, const char *expected) {
    char *name = humno_render_source_name(target, encrypted, encrypted, false);
    if (strcmp(name, expected) != 0) {
        UTEST_PRINTF("%s: expected %s, got %s\n", target, expected, name);
        *utest_result = UTEST_TEST_FAILURE;
    }
    free(name);
}

UTEST(render, a_name_escapes_every_component) {
    expect_name(utest_result, ".config/Code/User/settings.json", false,
                "dot_config/literal_Code/literal_User/literal_settings.json.literal");
    expect_name(utest_result, "AppData/Roaming/Code/User/settings.json", false,
                "literal_AppData/literal_Roaming/literal_Code/literal_User/literal_settings.json.literal");
    expect_name(utest_result, "dot_x/private_y.tmpl", false, "literal_dot_x/literal_private_y.tmpl.literal");
    expect_name(utest_result, ".gitconfig", false, "dot_gitconfig.literal");
}

UTEST(render, an_encrypted_name_is_private_and_age) {
    expect_name(utest_result, ".config/git/credentials", true,
                "dot_config/literal_git/encrypted_private_literal_credentials.literal.age");
    expect_name(utest_result, ".netrc", true, "encrypted_private_dot_netrc.literal.age");
}

UTEST(render, an_encrypted_name_not_owner_only_keeps_the_file_s_mode) {
    char *name = humno_render_source_name(".netrc", true, false, false);
    ASSERT_STREQ("encrypted_dot_netrc.literal.age", name);
    free(name);
}

UTEST(render, linux_takes_the_linux_location_under_home) {
    render_case test_case;
    open_case(&test_case, "render-linux-location", "pc", HUMNO_OS_LINUX);
    ASSERT_TRUE(test_case.opened);
    char *problem = NULL;
    const catalog_entry *code = catalog_find(&test_case.context.available.apps, "visual-studio-code");
    char *location = humno_render_location(&test_case.context.config, &test_case.context.expected, code, &problem);
    char *expected = in_home(&test_case, ".config/Code/User");
    ASSERT_STREQ(expected, location);
    ASSERT_TRUE(problem == NULL);
    free(expected);
    free(location);
    close_case(&test_case);
}

UTEST(render, linux_takes_the_flatpak_location_of_an_app_installed_only_as_a_flatpak) {
    render_case test_case;
    open_case(&test_case, "render-flatpak-location", "pc", HUMNO_OS_LINUX);
    char *problem = NULL;
    const catalog_entry *obsidian = catalog_find(&test_case.context.available.apps, "obsidian");
    char *location = humno_render_location(&test_case.context.config, &test_case.context.expected, obsidian, &problem);
    char *expected = in_home(&test_case, ".var/app/md.obsidian.Obsidian/config/obsidian");
    ASSERT_STREQ(expected, location);
    free(expected);
    free(location);
    close_case(&test_case);
}

UTEST(render, windows_expands_the_folders_from_the_environment) {
    render_case test_case;
    open_case(&test_case, "render-windows-location", "winbox", HUMNO_OS_WINDOWS);
    ASSERT_TRUE(test_case.opened);
    char *problem = NULL;
    const catalog_entry *code = catalog_find(&test_case.context.available.apps, "visual-studio-code");
    char *location = humno_render_location(&test_case.context.config, &test_case.context.expected, code, &problem);
    char *expected = in_home(&test_case, "AppData/Roaming/Code/User");
    ASSERT_STREQ(expected, location);
    free(location);
    free(expected);
    const catalog_entry *git = catalog_find(&test_case.context.available.apps, "git");
    location = humno_render_location(&test_case.context.config, &test_case.context.expected, git, &problem);
    expected = in_home(&test_case, ".config/git");
    ASSERT_STREQ(expected, location);
    free(location);
    free(expected);
    close_case(&test_case);
}

UTEST(render, windows_normalises_backslashes_in_the_environment) {
    render_case test_case;
    open_case(&test_case, "render-windows-backslash", "winbox", HUMNO_OS_WINDOWS);
    char *roaming = text_format("%s\\AppData\\Roaming", test_case.fixture.home);
    platform_set_environment("APPDATA", roaming);
    char *problem = NULL;
    const catalog_entry *code = catalog_find(&test_case.context.available.apps, "visual-studio-code");
    char *location = humno_render_location(&test_case.context.config, &test_case.context.expected, code, &problem);
    char *expected = in_home(&test_case, "AppData/Roaming/Code/User");
    ASSERT_STREQ(expected, location);
    free(location);
    free(expected);
    free(roaming);
    close_case(&test_case);
}

UTEST(render, a_location_outside_home_is_a_problem) {
    render_case test_case;
    open_case(&test_case, "render-outside-home", "winbox", HUMNO_OS_WINDOWS);
    platform_set_environment("LOCALAPPDATA", "/elsewhere/Local");
    char *problem = NULL;
    const catalog_entry *tool = catalog_find(&test_case.context.available.apps, "cache-tool");
    char *location = humno_render_location(&test_case.context.config, &test_case.context.expected, tool, &problem);
    ASSERT_TRUE(location == NULL);
    ASSERT_TRUE(problem != NULL);
    ASSERT_TRUE(strstr(problem, "not inside the home folder") != NULL);
    free(problem);
    close_case(&test_case);
}

UTEST(render, an_unset_variable_is_a_problem) {
    render_case test_case;
    open_case(&test_case, "render-unset-variable", "winbox", HUMNO_OS_WINDOWS);
    platform_set_environment("LOCALAPPDATA", "");
    char *problem = NULL;
    const catalog_entry *tool = catalog_find(&test_case.context.available.apps, "cache-tool");
    char *location = humno_render_location(&test_case.context.config, &test_case.context.expected, tool, &problem);
    ASSERT_TRUE(location == NULL);
    ASSERT_TRUE(strstr(problem, "LOCALAPPDATA") != NULL);
    free(problem);
    close_case(&test_case);
}

UTEST(render, macos_takes_the_macos_location_and_an_app_without_one_has_none) {
    render_case test_case;
    open_case(&test_case, "render-macos-location", "winbox", HUMNO_OS_MACOS);
    char *problem = NULL;
    const catalog_entry *code = catalog_find(&test_case.context.available.apps, "visual-studio-code");
    char *location = humno_render_location(&test_case.context.config, &test_case.context.expected, code, &problem);
    char *expected = in_home(&test_case, "Library/Application Support/Code/User");
    ASSERT_STREQ(expected, location);
    free(location);
    free(expected);
    const catalog_entry *tool = catalog_find(&test_case.context.available.apps, "cache-tool");
    location = humno_render_location(&test_case.context.config, &test_case.context.expected, tool, &problem);
    ASSERT_TRUE(location == NULL);
    ASSERT_TRUE(problem == NULL);
    close_case(&test_case);
}

UTEST(render, removal_matches_a_path_or_a_folder_above_it) {
    humno_overlay overlay;
    humno_overlay_init(&overlay);
    string_list_add(&overlay.settings_remove, "git/config");
    string_list_add(&overlay.settings_remove, "visual-studio-code/snippets/");
    ASSERT_TRUE(humno_render_is_removed(&overlay, "git", "config"));
    ASSERT_FALSE(humno_render_is_removed(&overlay, "git", "config.d/x"));
    ASSERT_TRUE(humno_render_is_removed(&overlay, "visual-studio-code", "snippets/rust.json"));
    ASSERT_FALSE(humno_render_is_removed(&overlay, "visual-studio-code", "snippets.json"));
    ASSERT_FALSE(humno_render_is_removed(&overlay, "jetbrains-toolbox", "config"));
    humno_overlay_free(&overlay);
}

UTEST(render, the_plan_takes_every_stored_setting_of_the_device_s_apps) {
    render_case test_case;
    open_case(&test_case, "render-plan", "pc", HUMNO_OS_LINUX);
    plan_case(&test_case);
    ASSERT_TRUE(test_case.planned);
    ASSERT_EQ((size_t)0, test_case.errors.count);
    const humno_settings_plan *plan = &test_case.plan;
    ASSERT_EQ((size_t)4, plan->app_count);
    ASSERT_TRUE(planned_app(plan, "spotify") == NULL);
    ASSERT_EQ((size_t)7, plan->file_count);
    const humno_setting_file *credentials = planned_file(plan, "git", "credentials");
    ASSERT_TRUE(credentials != NULL);
    ASSERT_TRUE(credentials->encrypted);
    ASSERT_STREQ(".config/git/credentials", credentials->target);
    ASSERT_TRUE(text_ends_with(credentials->store_path, "settings/git/credentials.age"));
    char *live = in_home(&test_case, ".config/git/credentials");
    ASSERT_STREQ(live, credentials->live_path);
    free(live);
    ASSERT_TRUE(planned_file(plan, "git", "config") != NULL);
    ASSERT_FALSE(planned_file(plan, "git", "config")->encrypted);
    ASSERT_TRUE(planned_file(plan, "git", "extra.conf") != NULL);
    ASSERT_TRUE(planned_file(plan, "visual-studio-code", "settings.json") != NULL);
    ASSERT_TRUE(planned_file(plan, "visual-studio-code", "snippets/rust.json") != NULL);
    ASSERT_TRUE(planned_file(plan, "visual-studio-code", "snippets/old/c.json") == NULL);
    ASSERT_TRUE(planned_file(plan, "jetbrains-toolbox", "IntelliJIdea2025.2/options/editor.xml") != NULL);
    ASSERT_TRUE(planned_file(plan, "jetbrains-toolbox", "IntelliJIdea2025.2/options/removed.xml") == NULL);
    ASSERT_STREQ(".var/app/md.obsidian.Obsidian/config/obsidian/obsidian.json",
                 planned_file(plan, "obsidian", "obsidian.json")->target);
    ASSERT_TRUE(humno_render_plan_stores(plan, "git", "extra.conf"));
    ASSERT_FALSE(humno_render_plan_stores(plan, "git", "missing"));
    close_case(&test_case);
}

UTEST(render, the_plan_on_windows_takes_only_the_windows_apps) {
    render_case test_case;
    open_case(&test_case, "render-plan-windows", "winbox", HUMNO_OS_WINDOWS);
    plan_case(&test_case);
    ASSERT_TRUE(test_case.planned);
    ASSERT_EQ((size_t)3, test_case.plan.app_count);
    ASSERT_STREQ("AppData/Roaming/Code/User/settings.json",
                 planned_file(&test_case.plan, "visual-studio-code", "settings.json")->target);
    ASSERT_STREQ("AppData/Local/CacheTool/prefs.ini", planned_file(&test_case.plan, "cache-tool", "prefs.ini")->target);
    close_case(&test_case);
}

UTEST(render, the_plan_notes_an_app_whose_location_is_outside_home) {
    render_case test_case;
    open_case(&test_case, "render-plan-outside", "winbox", HUMNO_OS_WINDOWS);
    platform_set_environment("LOCALAPPDATA", "/elsewhere/Local");
    plan_case(&test_case);
    ASSERT_TRUE(test_case.planned);
    ASSERT_TRUE(planned_app(&test_case.plan, "cache-tool") == NULL);
    ASSERT_TRUE(notes_mention(&test_case.plan.notes, "cache-tool"));
    close_case(&test_case);
}

UTEST(render, a_plain_file_stored_for_an_encrypted_path_is_an_error) {
    render_case test_case;
    open_case(&test_case, "render-plain-for-encrypted", "pc", HUMNO_OS_LINUX);
    settings_fixture_write(test_case.fixture.data, "settings/git/credentials", "secret\n");
    plan_case(&test_case);
    ASSERT_FALSE(test_case.planned);
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "settings/git/credentials"));
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "encrypted"));
    close_case(&test_case);
}

UTEST(render, ciphertext_stored_for_a_plain_path_is_an_error) {
    render_case test_case;
    open_case(&test_case, "render-encrypted-for-plain", "pc", HUMNO_OS_LINUX);
    settings_fixture_write(test_case.fixture.data, "settings/visual-studio-code/keybindings.json.age", "x\n");
    plan_case(&test_case);
    ASSERT_FALSE(test_case.planned);
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "keybindings.json.age"));
    close_case(&test_case);
}

UTEST(render, a_stored_file_that_is_no_setting_is_noted_and_left_out) {
    render_case test_case;
    open_case(&test_case, "render-not-a-setting", "pc", HUMNO_OS_LINUX);
    settings_fixture_write(test_case.fixture.data, "settings/jetbrains-toolbox/IntelliJIdea2025.2/plugins/a.jar", "x");
    plan_case(&test_case);
    ASSERT_TRUE(test_case.planned);
    ASSERT_TRUE(planned_file(&test_case.plan, "jetbrains-toolbox", "IntelliJIdea2025.2/plugins/a.jar") == NULL);
    ASSERT_TRUE(notes_mention(&test_case.plan.notes, "jetbrains-toolbox"));
    close_case(&test_case);
}

UTEST(render, the_configuration_uses_built_in_age_and_every_recipient) {
    string_list recipients;
    string_list_init(&recipients);
    string_list_add(&recipients, "age1laptop");
    string_list_add(&recipients, "age1pc");
    char *text = humno_render_chezmoi_config("/state/age.key", &recipients);
    ASSERT_STREQ("encryption = \"age\"\n"
                 "useBuiltinAge = \"true\"\n"
                 "\n"
                 "[age]\n"
                 "identity = \"/state/age.key\"\n"
                 "recipients = [\"age1laptop\", \"age1pc\"]\n",
                 text);
    free(text);
    text = humno_render_chezmoi_config(NULL, &recipients);
    ASSERT_TRUE(strstr(text, "identity") == NULL);
    free(text);
    string_list_free(&recipients);
}

UTEST(render, the_render_writes_each_file_under_its_source_name_and_indexes_it) {
    render_case test_case;
    open_case(&test_case, "render-create", "pc", HUMNO_OS_LINUX);
    settings_fixture_write(test_case.fixture.state, "age.key", "# test identity\n");
    plan_case(&test_case);
    humno_render render;
    ASSERT_TRUE(humno_render_create(&test_case.context.config, &test_case.plan, &render, &test_case.errors));
    ASSERT_EQ((size_t)7, render.file_count);
    ASSERT_EQ((size_t)0, render.encrypted_left_out);
    ASSERT_TRUE(settings_fixture_exists(render.source, "dot_config/literal_Code/literal_User/literal_settings.json.literal"));
    ASSERT_TRUE(settings_fixture_exists(render.source,
                                        "dot_config/literal_git/encrypted_private_literal_credentials.literal.age"));
    const humno_setting_file *found = humno_render_find(&render, ".config/git/extra.conf");
    ASSERT_TRUE(found != NULL);
    ASSERT_STREQ("extra.conf", found->path);
    ASSERT_TRUE(humno_render_find(&render, ".config/git/nothing") == NULL);
    char *configuration = settings_fixture_read(render.directory, "chezmoi.toml");
    ASSERT_TRUE(strstr(configuration, "age.key") != NULL);
    ASSERT_TRUE(strstr(configuration, "\"age1laptop\", \"age1pc\"") != NULL);
    free(configuration);
    char *directory = text_duplicate(render.directory);
    humno_render_destroy(&render);
    ASSERT_FALSE(platform_is_directory(directory));
    free(directory);
    close_case(&test_case);
}

UTEST(render, without_a_key_the_encrypted_files_are_left_out) {
    render_case test_case;
    open_case(&test_case, "render-without-key", "pc", HUMNO_OS_LINUX);
    plan_case(&test_case);
    humno_render render;
    ASSERT_TRUE(humno_render_create(&test_case.context.config, &test_case.plan, &render, &test_case.errors));
    ASSERT_EQ((size_t)6, render.file_count);
    ASSERT_EQ((size_t)1, render.encrypted_left_out);
    ASSERT_FALSE(render.has_identity);
    ASSERT_TRUE(humno_render_find(&render, ".config/git/credentials") == NULL);
    humno_render_destroy(&render);
    close_case(&test_case);
}

UTEST(render, chezmoi_runs_with_the_command_first_and_the_render_s_flags) {
    render_case test_case;
    open_case(&test_case, "render-command-line", "pc", HUMNO_OS_LINUX);
    humno_render render;
    ASSERT_TRUE(humno_render_create(&test_case.context.config, NULL, &render, &test_case.errors));
    const char *const command[] = { "status", "--include", "files", NULL };
    char *output = NULL;
    ASSERT_TRUE(humno_render_chezmoi(&test_case.runner, &test_case.context.config, &render, NULL, command, &output,
                                     &test_case.errors));
    free(output);
    char *expected = text_format("chezmoi status --include files --config %s --source %s --destination %s "
                                 "--persistent-state %s --cache %s --no-tty --color=false",
                                 render.config_path, render.source, test_case.fixture.home, render.state_path,
                                 render.cache);
    ASSERT_TRUE(fake_runner_ran(&test_case.runner, expected));
    free(expected);
    humno_render_destroy(&render);
    close_case(&test_case);
}

UTEST(render, a_failing_chezmoi_is_an_error_without_any_identity_line) {
    render_case test_case;
    open_case(&test_case, "render-command-fails", "pc", HUMNO_OS_LINUX);
    humno_render render;
    humno_render_create(&test_case.context.config, NULL, &render, &test_case.errors);
    fake_runner_answer(&test_case.runner, "chezmoi decrypt", 1, "AGE-SECRET-KEY-1ABC\nchezmoi: no identity matched\n");
    const char *const command[] = { "decrypt", "x.age", NULL };
    ASSERT_FALSE(humno_render_chezmoi(&test_case.runner, &test_case.context.config, &render, NULL, command, NULL,
                                      &test_case.errors));
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "no identity matched"));
    ASSERT_FALSE(error_list_mentions(&test_case.errors, "AGE-SECRET-KEY"));
    humno_render_destroy(&render);
    close_case(&test_case);
}

UTEST(render, status_reads_the_second_column) {
    string_list modified;
    string_list absent;
    string_list_init(&modified);
    string_list_init(&absent);
    humno_render_parse_status(" M .config/Code/User/settings.json\n"
                              "MM .config/git/config\r\n"
                              "DA .config/git/credentials\n"
                              " A AppData/Roaming/Code/User/settings.json\n"
                              "chezmoi: warning: something\n"
                              "\n",
                              &modified, &absent);
    ASSERT_EQ((size_t)2, modified.count);
    ASSERT_STREQ(".config/Code/User/settings.json", modified.items[0]);
    ASSERT_STREQ(".config/git/config", modified.items[1]);
    ASSERT_EQ((size_t)2, absent.count);
    ASSERT_STREQ(".config/git/credentials", absent.items[0]);
    ASSERT_STREQ("AppData/Roaming/Code/User/settings.json", absent.items[1]);
    string_list_free(&modified);
    string_list_free(&absent);
}

UTEST(render, the_walk_lists_dot_files_and_does_not_follow_a_linked_folder) {
    char *root = path_join(HUMNO_TEST_WORK, "render-walk");
    humno_render_remove_tree(root);
    settings_fixture_write(root, "a.txt", "a");
    settings_fixture_write(root, ".hidden/b.txt", "b");
    settings_fixture_write(root, "deep/er/c.txt", "c");
#ifndef _WIN32
    char *outside = path_join(HUMNO_TEST_WORK, "render-walk-outside");
    humno_render_remove_tree(outside);
    settings_fixture_write(outside, "d.txt", "d");
#endif
    string_list paths;
    string_list_init(&paths);
    error_list errors;
    error_list_init(&errors);
#ifndef _WIN32
    char *link = path_join(root, "linked");
    ASSERT_TRUE(platform_make_symlink(outside, link, &errors));
    free(link);
#endif
    ASSERT_TRUE(humno_render_walk(root, &paths, &errors));
    ASSERT_EQ((size_t)3, paths.count);
    ASSERT_STREQ(".hidden/b.txt", paths.items[0]);
    ASSERT_STREQ("a.txt", paths.items[1]);
    ASSERT_STREQ("deep/er/c.txt", paths.items[2]);
    humno_render_remove_tree(root);
    ASSERT_FALSE(platform_is_directory(root));
#ifndef _WIN32
    ASSERT_TRUE(settings_fixture_exists(outside, "d.txt"));
    humno_render_remove_tree(outside);
    free(outside);
#endif
    string_list_free(&paths);
    error_list_free(&errors);
    free(root);
}

UTEST(render, a_template_keeps_the_literal_name_and_adds_tmpl) {
    char *name = humno_render_source_name(".claude/settings.json", false, false, true);
    ASSERT_STREQ("dot_claude/literal_settings.json.literal.tmpl", name);
    free(name);
}

UTEST(render, a_stored_tmpl_is_a_template_of_the_path_without_it) {
    render_case test_case;
    open_case(&test_case, "render-template", "pc", HUMNO_OS_LINUX);
    settings_fixture_write(test_case.fixture.data, "settings/visual-studio-code/keybindings.json.tmpl",
                           "{{ if eq .chezmoi.os \"windows\" }}[1]{{ else }}[]{{ end }}\n");
    plan_case(&test_case);
    ASSERT_TRUE(test_case.planned);
    const humno_setting_file *file = planned_file(&test_case.plan, "visual-studio-code", "keybindings.json");
    ASSERT_TRUE(file != NULL);
    EXPECT_TRUE(file->template_file);
    EXPECT_TRUE(text_ends_with(file->store_path, "keybindings.json.tmpl"));
    humno_render render;
    ASSERT_TRUE(humno_render_create(&test_case.context.config, &test_case.plan, &render, &test_case.errors));
    EXPECT_TRUE(settings_fixture_exists(render.source,
                                        "dot_config/literal_Code/literal_User/literal_keybindings.json.literal.tmpl"));
    humno_render_destroy(&render);
    close_case(&test_case);
}

UTEST(render, a_template_for_an_encrypted_path_is_an_error) {
    render_case test_case;
    open_case(&test_case, "render-template-secret", "pc", HUMNO_OS_LINUX);
    settings_fixture_write(test_case.fixture.data, "settings/git/credentials.tmpl", "secret\n");
    plan_case(&test_case);
    ASSERT_FALSE(test_case.planned);
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "a secret is not templated"));
    close_case(&test_case);
}
