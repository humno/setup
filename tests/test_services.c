#include "machine_fixture.h"
#include "utest.h"

static const char *const SYSTEM_LIST = "systemctl list-unit-files --state=enabled --no-legend --no-pager";
static const char *const USER_LIST = "systemctl --user list-unit-files --state=enabled --no-legend --no-pager";

static void open_with_units(machine_fixture *fixture) {
    machine_fixture_open(fixture, "laptop", HUMNO_OS_LINUX);
    machine_fixture_answer_file(fixture, SYSTEM_LIST, 0, "systemctl-system.txt");
    machine_fixture_answer_file(fixture, USER_LIST, 0, "systemctl-user.txt");
}

UTEST(services, reports_units_neither_a_preset_nor_the_overlay_enabled) {
    machine_fixture fixture;
    open_with_units(&fixture);
    ASSERT_TRUE(fixture.opened);
    ASSERT_TRUE(humno_services_check(&fixture.context, &fixture.report, &fixture.errors));
    ASSERT_STREQ("enabled", machine_fixture_state_of(&fixture, "service:bluetooth.service"));
    ASSERT_STREQ("preset disabled", machine_fixture_detail_of(&fixture, "service:bluetooth.service"));
    ASSERT_STREQ("enabled", machine_fixture_state_of(&fixture, "service:systemd-networkd.service"));
    ASSERT_STREQ("enabled", machine_fixture_state_of(&fixture, "user-service:kdeconnect.service"));
    ASSERT_EQ((size_t)3, fixture.report.count);
    machine_fixture_close(&fixture);
}

UTEST(services, as_root_leaves_user_units_out_with_a_note) {
    machine_fixture fixture;
    open_with_units(&fixture);
    fixture.context.administrator = true;
    ASSERT_TRUE(humno_services_check(&fixture.context, &fixture.report, &fixture.errors));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "user-service:kdeconnect.service"));
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "systemctl --user"));
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "user services"));
    machine_fixture_close(&fixture);
}

UTEST(services, a_failing_user_manager_is_a_note) {
    machine_fixture fixture;
    open_with_units(&fixture);
    fake_runner_answer(&fixture.runner, USER_LIST, 1, "Failed to connect to bus: No medium found\n");
    ASSERT_TRUE(humno_services_check(&fixture.context, &fixture.report, &fixture.errors));
    ASSERT_STREQ("enabled", machine_fixture_state_of(&fixture, "service:bluetooth.service"));
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "user services: systemctl exited with 1"));
    ASSERT_EQ((size_t)0, fixture.errors.count);
    machine_fixture_close(&fixture);
}

UTEST(services, no_enabled_unit_is_no_failure) {
    machine_fixture fixture;
    open_with_units(&fixture);
    fake_runner_answer(&fixture.runner, USER_LIST, 1, "");
    ASSERT_TRUE(humno_services_check(&fixture.context, &fixture.report, &fixture.errors));
    ASSERT_EQ((size_t)0, fixture.report.notes.count);
    ASSERT_EQ((size_t)2, fixture.report.count);
    machine_fixture_close(&fixture);
}

UTEST(services, without_systemctl_there_is_only_a_note) {
    machine_fixture fixture;
    open_with_units(&fixture);
    fake_runner_answer(&fixture.runner, "systemctl", 127, "sh: systemctl: not found\n");
    ASSERT_TRUE(humno_services_check(&fixture.context, &fixture.report, &fixture.errors));
    ASSERT_EQ((size_t)0, fixture.report.count);
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "services: systemctl is not installed"));
    machine_fixture_close(&fixture);
}

UTEST(services, windows_compares_no_services) {
    machine_fixture fixture;
    machine_fixture_open(&fixture, "windows-pc", HUMNO_OS_WINDOWS);
    ASSERT_TRUE(fixture.opened);
    ASSERT_TRUE(humno_services_check(&fixture.context, &fixture.report, &fixture.errors));
    ASSERT_EQ((size_t)0, fixture.report.count);
    ASSERT_EQ((size_t)0, fake_runner_commands(&fixture.runner)->count);
    machine_fixture_close(&fixture);
}

UTEST(services, keep_writes_the_unit_into_its_overlay_list) {
    machine_fixture fixture;
    open_with_units(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_services_check, humno_services_keep, "service:bluetooth.service"));
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_services_check, humno_services_keep,
                                    "user-service:kdeconnect.service"));
    ASSERT_TRUE(string_list_contains(&fixture.context.overlay.services_system, "bluetooth.service"));
    ASSERT_TRUE(string_list_contains(&fixture.context.overlay.services_user, "kdeconnect.service"));
    ASSERT_TRUE(fixture.context.overlay_changed);
    machine_fixture_close(&fixture);
}

UTEST(services, drop_disables_a_system_unit_between_snapshots) {
    machine_fixture fixture;
    open_with_units(&fixture);
    machine_fixture_use_snapper(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_services_check, humno_services_drop, "service:bluetooth.service"));
    long pre = fake_runner_index(&fixture.runner, "sudo snapper -c root create --type pre");
    long disable = fake_runner_index(&fixture.runner, "sudo systemctl disable --now bluetooth.service");
    long post = fake_runner_index(&fixture.runner, "sudo snapper -c root create --type post");
    ASSERT_TRUE(pre >= 0 && disable > pre && post > disable);
    ASSERT_FALSE(fixture.context.overlay_changed);
    machine_fixture_close(&fixture);
}

UTEST(services, drop_disables_a_user_unit_without_sudo) {
    machine_fixture fixture;
    open_with_units(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_services_check, humno_services_drop,
                                    "user-service:kdeconnect.service"));
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, "systemctl --user disable --now kdeconnect.service"));
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "sudo "));
    machine_fixture_close(&fixture);
}

UTEST(services, a_failing_disable_is_an_error) {
    machine_fixture fixture;
    open_with_units(&fixture);
    fake_runner_answer(&fixture.runner, "sudo systemctl disable", 1, "");
    ASSERT_FALSE(machine_fixture_act(&fixture, humno_services_check, humno_services_drop, "service:bluetooth.service"));
    ASSERT_TRUE(error_list_mentions(&fixture.errors, "systemctl disable --now bluetooth.service exited with 1"));
    machine_fixture_close(&fixture);
}
