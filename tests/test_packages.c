#include "document.h"
#include "file_tree.h"
#include "machine_fixture.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

static void open_linux(machine_fixture *fixture) {
    machine_fixture_open(fixture, "laptop", HUMNO_OS_LINUX);
    machine_fixture_answer_file(fixture, "pacman -Qq", 0, "pacman-Qq.txt");
    machine_fixture_answer_file(fixture, "pacman -Qqe", 0, "pacman-Qqe.txt");
    machine_fixture_answer_file(fixture, "pacman -Qg", 0, "pacman-Qg.txt");
    machine_fixture_answer_file(fixture, "flatpak list --app --columns=application", 0, "flatpak-list.txt");
}

static bool check(machine_fixture *fixture) {
    return humno_packages_check(&fixture->context, &fixture->report, &fixture->errors);
}

UTEST(packages, reports_explicit_packages_the_overlay_does_not_expect) {
    machine_fixture fixture;
    open_linux(&fixture);
    ASSERT_TRUE(fixture.opened);
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("extra", machine_fixture_state_of(&fixture, "package:tree"));
    ASSERT_STREQ("(none)", machine_fixture_detail_of(&fixture, "package:tree"));
    ASSERT_STREQ("extra", machine_fixture_state_of(&fixture, "package:base"));
    ASSERT_STREQ("the catalog app spotify installs it", machine_fixture_detail_of(&fixture, "package:spotify"));
    ASSERT_STREQ("the catalog app firefox installs it", machine_fixture_detail_of(&fixture, "package:firefox"));
    const char *const expected[] = { "package:git", "package:docker", "package:steam", "package:neovim",
                                     "package:htop", "package:paru-bin" };
    for (size_t index = 0; index < COUNT_OF(expected); index++) {
        ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, expected[index]));
    }
    machine_fixture_close(&fixture);
}

UTEST(packages, the_members_of_an_expected_group_are_expected) {
    machine_fixture fixture;
    open_linux(&fixture);
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "package:gcc"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "package:make"));
    machine_fixture_close(&fixture);
}

UTEST(packages, reports_flatpaks_the_overlay_does_not_expect) {
    machine_fixture fixture;
    open_linux(&fixture);
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("extra", machine_fixture_state_of(&fixture, "flatpak:org.gimp.GIMP"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "flatpak:org.example.Tool"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "flatpak:com.example.Extra"));
    machine_fixture_close(&fixture);
}

UTEST(packages, reports_an_expected_app_none_of_whose_packages_is_installed) {
    machine_fixture fixture;
    open_linux(&fixture);
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("missing", machine_fixture_state_of(&fixture, "app:obsidian"));
    ASSERT_STREQ("none installed: md.obsidian.Obsidian", machine_fixture_detail_of(&fixture, "app:obsidian"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "app:git"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "app:docker"));
    ASSERT_EQ((size_t)7, fixture.report.count);
    machine_fixture_close(&fixture);
}

UTEST(packages, missing_managers_are_notes_and_judge_no_app) {
    machine_fixture fixture;
    open_linux(&fixture);
    fake_runner_answer(&fixture.runner, "pacman", 127, "sh: pacman: not found\n");
    fake_runner_answer(&fixture.runner, "flatpak", 127, "sh: flatpak: not found\n");
    ASSERT_TRUE(check(&fixture));
    ASSERT_EQ((size_t)0, fixture.report.count);
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "packages: pacman is not installed"));
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "packages: flatpak is not installed"));
    ASSERT_EQ((size_t)0, fixture.errors.count);
    machine_fixture_close(&fixture);
}

UTEST(packages, keep_takes_a_catalog_app_or_else_the_package) {
    machine_fixture fixture;
    open_linux(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_keep, "package:spotify"));
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_keep, "package:tree"));
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_keep, "flatpak:org.gimp.GIMP"));
    const humno_overlay *overlay = &fixture.context.overlay;
    ASSERT_TRUE(string_list_contains(&overlay->apps_add, "spotify"));
    ASSERT_TRUE(string_list_contains(&overlay->pacman, "tree"));
    ASSERT_TRUE(string_list_contains(&overlay->flatpak, "org.gimp.GIMP"));
    ASSERT_FALSE(string_list_contains(&overlay->pacman, "spotify"));
    ASSERT_TRUE(fixture.context.overlay_changed);
    machine_fixture_close(&fixture);
}

UTEST(packages, keep_of_a_removed_app_s_package_takes_the_removal_back) {
    machine_fixture fixture;
    open_linux(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_keep, "package:firefox"));
    ASSERT_FALSE(string_list_contains(&fixture.context.overlay.apps_remove, "firefox"));
    ASSERT_FALSE(string_list_contains(&fixture.context.overlay.apps_add, "firefox"));
    machine_fixture_close(&fixture);
}

UTEST(packages, keep_of_a_missing_app_removes_it) {
    machine_fixture fixture;
    open_linux(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_keep, "app:obsidian"));
    ASSERT_FALSE(string_list_contains(&fixture.context.overlay.apps_add, "obsidian"));
    ASSERT_TRUE(fixture.context.overlay_changed);
    machine_fixture_close(&fixture);
}

UTEST(packages, keep_of_a_missing_setup_app_adds_it_to_the_removals) {
    machine_fixture fixture;
    open_linux(&fixture);
    fake_runner_answer(&fixture.runner, "pacman -Qqe", 0, "git\n");
    fake_runner_answer(&fixture.runner, "pacman -Qq", 0, "git\n");
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_keep, "app:docker"));
    ASSERT_TRUE(string_list_contains(&fixture.context.overlay.apps_remove, "docker"));
    machine_fixture_close(&fixture);
}

UTEST(packages, drop_uninstalls_an_extra_package_and_flatpak) {
    machine_fixture fixture;
    open_linux(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_drop, "package:tree"));
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_drop, "flatpak:org.gimp.GIMP"));
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, "sudo pacman -Rns --noconfirm tree"));
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, "flatpak uninstall --noninteractive org.gimp.GIMP"));
    ASSERT_FALSE(fixture.context.overlay_changed);
    machine_fixture_close(&fixture);
}

UTEST(packages, drop_installs_a_missing_app) {
    machine_fixture fixture;
    open_linux(&fixture);
    fake_runner_answer(&fixture.runner, "pacman -Qqe", 0, "git\n");
    fake_runner_answer(&fixture.runner, "pacman -Qq", 0, "git\n");
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_drop, "app:docker"));
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_drop, "app:obsidian"));
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, "sudo pacman -S --needed --noconfirm docker"));
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, "flatpak install --noninteractive flathub md.obsidian.Obsidian"));
    machine_fixture_close(&fixture);
}

UTEST(packages, drop_refuses_an_app_from_the_aur_and_names_the_helper) {
    machine_fixture fixture;
    machine_fixture_open_data(&fixture, FIXTURE_MACHINE_DATA, "listener", HUMNO_OS_LINUX);
    ASSERT_TRUE(fixture.opened);
    fake_runner_answer(&fixture.runner, "pacman -Qqe", 0, "git\n");
    fake_runner_answer(&fixture.runner, "pacman -Qq", 0, "git\n");
    ASSERT_FALSE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_drop, "app:spotify"));
    ASSERT_TRUE(error_list_mentions(&fixture.errors, "spotify comes from the AUR"));
    ASSERT_TRUE(error_list_mentions(&fixture.errors, "with yay as your user"));
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "sudo pacman"));
    machine_fixture_close(&fixture);
}

UTEST(packages, a_failing_uninstall_is_an_error) {
    machine_fixture fixture;
    open_linux(&fixture);
    fake_runner_answer(&fixture.runner, "sudo pacman -Rns", 1, "error: target not found\n");
    ASSERT_FALSE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_drop, "package:tree"));
    ASSERT_TRUE(error_list_mentions(&fixture.errors, "pacman -Rns --noconfirm tree exited with 1"));
    machine_fixture_close(&fixture);
}

/** A runner that writes the export fixture where winget export was told to, then answers as the fake does. */
typedef struct export_runner_state {
    command_runner *fake;
    const char *export_name;
} export_runner_state;

static int export_capture(command_runner *self, const char *const *arguments, char **output, error_list *errors) {
    export_runner_state *state = self->state;
    if (strcmp(arguments[0], "winget") == 0 && strcmp(arguments[1], "export") == 0 && state->export_name != NULL) {
        char *source = path_join(FIXTURE_MACHINE, state->export_name);
        file_copy(source, arguments[3], errors);
        free(source);
    }
    return state->fake->capture(state->fake, arguments, output, errors);
}

static int export_run(command_runner *self, const char *const *arguments, error_list *errors) {
    char *output = NULL;
    int status = export_capture(self, arguments, &output, errors);
    free(output);
    return status;
}

static void open_windows(machine_fixture *fixture, command_runner *exporter, export_runner_state *state,
                         const char *export_name) {
    machine_fixture_open(fixture, "windows-pc", HUMNO_OS_WINDOWS);
    state->fake = &fixture->runner;
    state->export_name = export_name;
    exporter->run = export_run;
    exporter->capture = export_capture;
    exporter->log = fixture->log;
    exporter->state = state;
    fixture->context.runner = exporter;
}

UTEST(packages, windows_reports_extra_winget_ids_ignoring_case) {
    machine_fixture fixture;
    command_runner exporter;
    export_runner_state state;
    open_windows(&fixture, &exporter, &state, "winget-export.json");
    ASSERT_TRUE(fixture.opened);
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("extra", machine_fixture_state_of(&fixture, "winget:Microsoft.PowerToys"));
    ASSERT_STREQ("the catalog app git installs it", machine_fixture_detail_of(&fixture, "winget:Git.Git"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "winget:valve.steam"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "winget:Mozilla.Thunderbird"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "app:steam"));
    ASSERT_EQ((size_t)2, fixture.report.count);
    ASSERT_EQ((size_t)1, fake_runner_count(&fixture.runner, "winget export -o "));
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "pacman"));
    machine_fixture_close(&fixture);
}

UTEST(packages, windows_reports_a_missing_app_and_installs_it_on_drop) {
    machine_fixture fixture;
    command_runner exporter;
    export_runner_state state;
    open_windows(&fixture, &exporter, &state, "winget-export.json");
    fake_runner_answer(&fixture.runner, "winget export", 0, "");
    state.export_name = NULL;
    ASSERT_TRUE(check(&fixture));
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "winget export wrote nothing readable"));
    state.export_name = "winget-export-without-steam.json";
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_drop, "app:steam"));
    ASSERT_STREQ("none installed: Valve.Steam", machine_fixture_detail_of(&fixture, "app:steam"));
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, "winget install --id Valve.Steam --exact --silent "
                                                 "--accept-package-agreements --accept-source-agreements"));
    machine_fixture_close(&fixture);
}

UTEST(packages, windows_keep_and_drop_of_an_extra_winget_id) {
    machine_fixture fixture;
    command_runner exporter;
    export_runner_state state;
    open_windows(&fixture, &exporter, &state, "winget-export.json");
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_keep, "winget:Git.Git"));
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_keep, "winget:Microsoft.PowerToys"));
    ASSERT_TRUE(string_list_contains(&fixture.context.overlay.apps_add, "git"));
    ASSERT_TRUE(string_list_contains(&fixture.context.overlay.winget, "Microsoft.PowerToys"));
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_packages_check, humno_packages_drop, "winget:Microsoft.PowerToys"));
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, "winget uninstall --id Microsoft.PowerToys --exact --silent "
                                                 "--disable-interactivity"));
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "sudo "));
    machine_fixture_close(&fixture);
}

UTEST(packages, windows_without_winget_is_a_note) {
    machine_fixture fixture;
    command_runner exporter;
    export_runner_state state;
    open_windows(&fixture, &exporter, &state, NULL);
    fake_runner_answer(&fixture.runner, "winget", 9009, "'winget' is not recognized\n");
    ASSERT_TRUE(check(&fixture));
    ASSERT_EQ((size_t)0, fixture.report.count);
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "packages: winget is not installed"));
    machine_fixture_close(&fixture);
}
