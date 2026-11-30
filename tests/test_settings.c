#include "checks.h"
#include "context.h"
#include "fake_runner.h"
#include "file_tree.h"
#include "platform.h"
#include "render.h"
#include "report.h"
#include "settings_fixture.h"
#include "support.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

static const char *const CODE = ".config/Code/User";
static const char *const JETBRAINS = ".config/JetBrains";

typedef struct settings_case {
    settings_fixture fixture;
    command_runner runner;
    humno_context context;
    humno_report report;
    error_list errors;
    FILE *output;
    bool opened;
} settings_case;

static void write_in(const settings_case *test_case, const char *folder, const char *relative, const char *text) {
    char *path = text_format("%s/%s", folder, relative);
    settings_fixture_write(test_case->fixture.home, path, text);
    free(path);
}

static void write_live_files(settings_case *test_case) {
    write_in(test_case, CODE, "settings.json", "{ \"editor.fontSize\": 16 }\n");
    write_in(test_case, CODE, "keybindings.json", "[]\n");
    write_in(test_case, CODE, "workspaceStorage/a/state.json", "{}\n");
    write_in(test_case, CODE, "snippets/rust.json", "{}\n");
    write_in(test_case, CODE, "snippets/go.json", "{}\n");
    write_in(test_case, JETBRAINS, "IntelliJIdea2025.2/options/editor.xml", "<application/>\n");
    write_in(test_case, JETBRAINS, "IntelliJIdea2025.2/options/other.xml", "<other/>\n");
    write_in(test_case, JETBRAINS, "IntelliJIdea2025.2/keymaps/k.xml", "<keymap/>\n");
    write_in(test_case, JETBRAINS, "IntelliJIdea2025.2/plugins/p.jar", "jar");
    write_in(test_case, JETBRAINS, "IntelliJIdea2025.2/options/removed.xml", "<removed/>\n");
    write_in(test_case, JETBRAINS, "Rider2025.1/options/x.xml", "<x/>\n");
}

static void open_case(settings_case *test_case, const char *name) {
    settings_fixture_create(&test_case->fixture, name);
    write_live_files(test_case);
    test_case->runner = fake_runner_create(stderr);
    fake_runner_answer(&test_case->runner, "chezmoi status", 0,
                       " M .config/Code/User/settings.json\n A .config/git/config\n");
    error_list_init(&test_case->errors);
    humno_report_init(&test_case->report);
    test_case->output = platform_temporary_file();
    humno_config config = settings_fixture_config(&test_case->fixture, "pc", HUMNO_OS_LINUX);
    test_case->opened = humno_context_open_with(&test_case->context, config, &test_case->runner, test_case->output,
                                                &test_case->errors);
}

static bool check_case(settings_case *test_case) {
    return humno_settings_check(&test_case->context, &test_case->report, &test_case->errors);
}

static void close_case(settings_case *test_case) {
    humno_report_free(&test_case->report);
    humno_context_close(&test_case->context);
    fake_runner_free(&test_case->runner);
    error_list_free(&test_case->errors);
    fclose(test_case->output);
    settings_fixture_free(&test_case->fixture);
}

static const humno_item *item_of(const settings_case *test_case, const char *thing) {
    return humno_report_find(&test_case->report, thing);
}

static bool notes_mention(const humno_report *report, const char *fragment) {
    for (size_t index = 0; index < report->notes.count; index++) {
        if (strstr(report->notes.items[index], fragment) != NULL) {
            return true;
        }
    }
    return false;
}

static bool ran_containing(const command_runner *runner, const char *prefix, const char *fragment) {
    const string_list *commands = fake_runner_commands(runner);
    for (size_t index = 0; index < commands->count; index++) {
        const char *line = commands->items[index];
        if (strncmp(line, prefix, strlen(prefix)) == 0 && strstr(line, fragment) != NULL) {
            return true;
        }
    }
    return false;
}

static char *home_path(const settings_case *test_case, const char *folder, const char *relative) {
    return text_format("%s/%s/%s", test_case->fixture.home, folder, relative);
}

static bool keep_thing(settings_case *test_case, const char *thing) {
    const humno_item *item = item_of(test_case, thing);
    return item != NULL && humno_settings_keep(&test_case->context, item, &test_case->errors);
}

static bool drop_thing(settings_case *test_case, const char *thing) {
    const humno_item *item = item_of(test_case, thing);
    return item != NULL && humno_settings_drop(&test_case->context, item, &test_case->errors);
}

UTEST(settings, check_reports_modified_and_absent_from_chezmoi_s_second_column) {
    settings_case test_case;
    open_case(&test_case, "settings-check-status");
    ASSERT_TRUE(test_case.opened);
    ASSERT_TRUE(check_case(&test_case));
    ASSERT_EQ((size_t)0, test_case.errors.count);
    const humno_item *modified = item_of(&test_case, "setting:visual-studio-code/settings.json");
    ASSERT_TRUE(modified != NULL);
    ASSERT_EQ(HUMNO_STATE_MODIFIED, modified->state);
    const humno_item *absent = item_of(&test_case, "setting:git/config");
    ASSERT_TRUE(absent != NULL);
    ASSERT_EQ(HUMNO_STATE_ABSENT, absent->state);
    close_case(&test_case);
}

UTEST(settings, check_runs_status_on_a_throwaway_state) {
    settings_case test_case;
    open_case(&test_case, "settings-check-state");
    ASSERT_TRUE(check_case(&test_case));
    ASSERT_EQ((size_t)1, fake_runner_count(&test_case.runner, "chezmoi status --include files --config "));
    ASSERT_FALSE(ran_containing(&test_case.runner, "chezmoi status", "chezmoi.boltdb"));
    ASSERT_TRUE(ran_containing(&test_case.runner, "chezmoi status", "--persistent-state"));
    char *destination = text_format("--destination %s ", test_case.fixture.home);
    ASSERT_TRUE(ran_containing(&test_case.runner, "chezmoi status", destination));
    free(destination);
    close_case(&test_case);
}

UTEST(settings, check_groups_new_files_by_the_matched_pattern_instance) {
    settings_case test_case;
    open_case(&test_case, "settings-check-new");
    ASSERT_TRUE(check_case(&test_case));
    const humno_item *intellij = item_of(&test_case, "setting:jetbrains-toolbox/IntelliJIdea2025.2/");
    ASSERT_TRUE(intellij != NULL);
    ASSERT_EQ(HUMNO_STATE_NEW, intellij->state);
    ASSERT_STREQ("2 files", intellij->detail);
    const humno_item *rider = item_of(&test_case, "setting:jetbrains-toolbox/Rider2025.1/");
    ASSERT_TRUE(rider != NULL);
    ASSERT_STREQ("1 file", rider->detail);
    ASSERT_TRUE(item_of(&test_case, "setting:visual-studio-code/keybindings.json") != NULL);
    ASSERT_TRUE(item_of(&test_case, "setting:visual-studio-code/snippets/") != NULL);
    ASSERT_STREQ("1 file", item_of(&test_case, "setting:visual-studio-code/snippets/")->detail);
    ASSERT_EQ((size_t)6, test_case.report.count);
    close_case(&test_case);
}

UTEST(settings, check_leaves_out_local_files_and_what_the_overlay_removes) {
    settings_case test_case;
    open_case(&test_case, "settings-check-carve-out");
    ASSERT_TRUE(check_case(&test_case));
    for (size_t index = 0; index < test_case.report.count; index++) {
        ASSERT_TRUE(strstr(test_case.report.items[index].thing, "plugins") == NULL);
        ASSERT_TRUE(strstr(test_case.report.items[index].thing, "workspaceStorage") == NULL);
        ASSERT_TRUE(strstr(test_case.report.items[index].thing, "removed") == NULL);
    }
    close_case(&test_case);
}

UTEST(settings, check_without_a_key_notes_the_encrypted_settings_it_did_not_check) {
    settings_case test_case;
    open_case(&test_case, "settings-check-no-key");
    ASSERT_TRUE(check_case(&test_case));
    ASSERT_TRUE(notes_mention(&test_case.report, "1 encrypted setting"));
    ASSERT_TRUE(notes_mention(&test_case.report, "humno-setup init"));
    close_case(&test_case);
}

UTEST(settings, check_with_a_key_renders_the_encrypted_settings) {
    settings_case test_case;
    open_case(&test_case, "settings-check-key");
    settings_fixture_write(test_case.fixture.state, "age.key", "# test identity\n");
    ASSERT_TRUE(check_case(&test_case));
    ASSERT_FALSE(notes_mention(&test_case.report, "encrypted setting"));
    close_case(&test_case);
}

UTEST(settings, check_with_an_empty_store_does_not_run_chezmoi) {
    settings_case test_case;
    open_case(&test_case, "settings-check-empty");
    char *store = path_join(test_case.fixture.data, "settings");
    humno_render_remove_tree(store);
    free(store);
    ASSERT_TRUE(check_case(&test_case));
    ASSERT_EQ((size_t)0, fake_runner_count(&test_case.runner, "chezmoi"));
    ASSERT_TRUE(item_of(&test_case, "setting:visual-studio-code/settings.json") != NULL);
    ASSERT_EQ(HUMNO_STATE_NEW, item_of(&test_case, "setting:visual-studio-code/settings.json")->state);
    close_case(&test_case);
}

UTEST(settings, check_fails_when_chezmoi_fails) {
    settings_case test_case;
    open_case(&test_case, "settings-check-fails");
    fake_runner_answer(&test_case.runner, "chezmoi status", 1, "chezmoi: broken\n");
    ASSERT_FALSE(check_case(&test_case));
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "broken"));
    close_case(&test_case);
}

UTEST(settings, keep_copies_a_modified_file_into_the_store) {
    settings_case test_case;
    open_case(&test_case, "settings-keep-modified");
    check_case(&test_case);
    ASSERT_TRUE(keep_thing(&test_case, "setting:visual-studio-code/settings.json"));
    char *stored = settings_fixture_read(test_case.fixture.data, "settings/visual-studio-code/settings.json");
    ASSERT_STREQ("{ \"editor.fontSize\": 16 }\n", stored);
    free(stored);
    ASSERT_FALSE(test_case.context.overlay_changed);
    close_case(&test_case);
}

UTEST(settings, keep_refuses_a_modified_template_and_drop_applies_it) {
    settings_case test_case;
    open_case(&test_case, "settings-keep-template");
    char *plain = path_join(test_case.fixture.data, "settings/visual-studio-code/settings.json");
    remove(plain);
    free(plain);
    settings_fixture_write(test_case.fixture.data, "settings/visual-studio-code/settings.json.tmpl", "{}\n");
    check_case(&test_case);
    ASSERT_FALSE(keep_thing(&test_case, "setting:visual-studio-code/settings.json"));
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "is a template, which keep cannot write back"));
    char *stored = settings_fixture_read(test_case.fixture.data, "settings/visual-studio-code/settings.json.tmpl");
    ASSERT_STREQ("{}\n", stored);
    free(stored);
    ASSERT_TRUE(drop_thing(&test_case, "setting:visual-studio-code/settings.json"));
    ASSERT_TRUE(ran_containing(&test_case.runner, "chezmoi apply --force", "settings.json"));
    close_case(&test_case);
}

UTEST(settings, keep_copies_every_new_file_of_a_folder_and_nothing_local) {
    settings_case test_case;
    open_case(&test_case, "settings-keep-new");
    check_case(&test_case);
    ASSERT_TRUE(keep_thing(&test_case, "setting:jetbrains-toolbox/IntelliJIdea2025.2/"));
    const char *data = test_case.fixture.data;
    ASSERT_TRUE(settings_fixture_exists(data, "settings/jetbrains-toolbox/IntelliJIdea2025.2/options/other.xml"));
    ASSERT_TRUE(settings_fixture_exists(data, "settings/jetbrains-toolbox/IntelliJIdea2025.2/keymaps/k.xml"));
    ASSERT_FALSE(settings_fixture_exists(data, "settings/jetbrains-toolbox/IntelliJIdea2025.2/plugins/p.jar"));
    char *removed = settings_fixture_read(data, "settings/jetbrains-toolbox/IntelliJIdea2025.2/options/removed.xml");
    ASSERT_STREQ("<application/>\n", removed);
    free(removed);
    close_case(&test_case);
}

UTEST(settings, keep_of_an_absent_setting_removes_it_in_the_overlay) {
    settings_case test_case;
    open_case(&test_case, "settings-keep-absent");
    check_case(&test_case);
    ASSERT_TRUE(keep_thing(&test_case, "setting:git/config"));
    ASSERT_TRUE(string_list_contains(&test_case.context.overlay.settings_remove, "git/config"));
    ASSERT_TRUE(test_case.context.overlay_changed);
    ASSERT_TRUE(settings_fixture_exists(test_case.fixture.data, "settings/git/config"));
    close_case(&test_case);
}

UTEST(settings, keep_encrypts_a_new_secret_with_chezmoi) {
    settings_case test_case;
    open_case(&test_case, "settings-keep-secret");
    char *sealed = path_join(test_case.fixture.data, "settings/git/credentials.age");
    remove(sealed);
    write_in(&test_case, ".config/git", "credentials", "token\n");
    check_case(&test_case);
    const humno_item *item = item_of(&test_case, "setting:git/credentials");
    ASSERT_TRUE(item != NULL);
    ASSERT_EQ(HUMNO_STATE_NEW, item->state);
    ASSERT_TRUE(keep_thing(&test_case, "setting:git/credentials"));
    char *live = home_path(&test_case, ".config/git", "credentials");
    char *expected = text_format("chezmoi encrypt --output %s %s --config ", sealed, live);
    ASSERT_EQ((size_t)1, fake_runner_count(&test_case.runner, expected));
    free(expected);
    free(live);
    free(sealed);
    close_case(&test_case);
}

UTEST(settings, keep_of_a_secret_needs_a_recipient) {
    settings_case test_case;
    open_case(&test_case, "settings-keep-no-recipient");
    settings_fixture_write(test_case.fixture.data, "devices/pc.toml", "setup = \"workstation\"\n");
    settings_fixture_write(test_case.fixture.data, "devices/laptop.toml", "setup = \"workstation\"\n");
    char *sealed = path_join(test_case.fixture.data, "settings/git/credentials.age");
    remove(sealed);
    free(sealed);
    write_in(&test_case, ".config/git", "credentials", "token\n");
    check_case(&test_case);
    ASSERT_FALSE(keep_thing(&test_case, "setting:git/credentials"));
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "age_recipient"));
    ASSERT_EQ((size_t)0, fake_runner_count(&test_case.runner, "chezmoi encrypt"));
    close_case(&test_case);
}

UTEST(settings, drop_applies_the_stored_copy_with_the_device_s_state) {
    settings_case test_case;
    open_case(&test_case, "settings-drop-modified");
    check_case(&test_case);
    ASSERT_TRUE(drop_thing(&test_case, "setting:visual-studio-code/settings.json"));
    char *live = home_path(&test_case, CODE, "settings.json");
    char *expected = text_format("chezmoi apply --force %s --config ", live);
    ASSERT_EQ((size_t)1, fake_runner_count(&test_case.runner, expected));
    char *state = text_format("--persistent-state %s/chezmoi.boltdb ", test_case.fixture.state);
    ASSERT_TRUE(ran_containing(&test_case.runner, "chezmoi apply", state));
    free(state);
    free(expected);
    free(live);
    close_case(&test_case);
}

UTEST(settings, drop_of_an_absent_setting_applies_it) {
    settings_case test_case;
    open_case(&test_case, "settings-drop-absent");
    check_case(&test_case);
    ASSERT_TRUE(drop_thing(&test_case, "setting:git/config"));
    char *live = home_path(&test_case, ".config/git", "config");
    char *expected = text_format("chezmoi apply --force %s --config ", live);
    ASSERT_EQ((size_t)1, fake_runner_count(&test_case.runner, expected));
    free(expected);
    free(live);
    close_case(&test_case);
}

UTEST(settings, drop_of_a_new_folder_deletes_its_new_files_only) {
    settings_case test_case;
    open_case(&test_case, "settings-drop-new");
    check_case(&test_case);
    ASSERT_TRUE(drop_thing(&test_case, "setting:jetbrains-toolbox/IntelliJIdea2025.2/"));
    const char *home = test_case.fixture.home;
    ASSERT_FALSE(settings_fixture_exists(home, ".config/JetBrains/IntelliJIdea2025.2/options/other.xml"));
    ASSERT_FALSE(settings_fixture_exists(home, ".config/JetBrains/IntelliJIdea2025.2/keymaps/k.xml"));
    ASSERT_TRUE(settings_fixture_exists(home, ".config/JetBrains/IntelliJIdea2025.2/plugins/p.jar"));
    ASSERT_TRUE(settings_fixture_exists(home, ".config/JetBrains/IntelliJIdea2025.2/options/editor.xml"));
    ASSERT_TRUE(settings_fixture_exists(home, ".config/JetBrains/Rider2025.1/options/x.xml"));
    ASSERT_EQ((size_t)0, fake_runner_count(&test_case.runner, "chezmoi apply"));
    close_case(&test_case);
}

UTEST(settings, apply_writes_everything_rendered_with_the_device_s_state) {
    settings_case test_case;
    open_case(&test_case, "settings-apply");
    ASSERT_TRUE(humno_settings_apply(&test_case.context, &test_case.errors));
    ASSERT_EQ((size_t)1, fake_runner_count(&test_case.runner, "chezmoi apply --force --config "));
    char *state = text_format("--persistent-state %s/chezmoi.boltdb ", test_case.fixture.state);
    ASSERT_TRUE(ran_containing(&test_case.runner, "chezmoi apply", state));
    free(state);
    char *output = support_stream_text(test_case.output);
    ASSERT_TRUE(strstr(output, "6 settings") != NULL);
    ASSERT_TRUE(strstr(output, "1 encrypted setting") != NULL);
    free(output);
    close_case(&test_case);
}

UTEST(settings, apply_with_an_empty_store_runs_nothing) {
    settings_case test_case;
    open_case(&test_case, "settings-apply-empty");
    char *store = path_join(test_case.fixture.data, "settings");
    humno_render_remove_tree(store);
    free(store);
    ASSERT_TRUE(humno_settings_apply(&test_case.context, &test_case.errors));
    ASSERT_EQ((size_t)0, fake_runner_count(&test_case.runner, "chezmoi"));
    close_case(&test_case);
}
