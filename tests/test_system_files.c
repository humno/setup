#include "machine_fixture.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>

static void open_with_files(machine_fixture *fixture) {
    machine_fixture_open(fixture, "laptop", HUMNO_OS_LINUX);
    free(fixture->context.config.system_root);
    fixture->context.config.system_root = text_duplicate(FIXTURE_MACHINE_ROOT);
    machine_fixture_answer_file(fixture, "pacman -Qkk", 1, "pacman-Qkk.txt");
    machine_fixture_answer_file(fixture, "pacman -Qlq", 0, "pacman-Qlq.txt");
    fake_runner_answer(&fixture->runner, "pacman -Qqo /etc/pacman.conf", 0, "pacman\n");
    fake_runner_answer(&fixture->runner, "pacman -Q pacman", 0, "pacman 7.1.0.r9.g54d9411-3\n");
}

static bool check(machine_fixture *fixture) {
    return humno_system_files_check(&fixture->context, &fixture->report, &fixture->errors);
}

UTEST(system_files, reports_package_files_that_differ_in_more_than_their_time) {
    machine_fixture fixture;
    open_with_files(&fixture);
    ASSERT_TRUE(fixture.opened);
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("changed", machine_fixture_state_of(&fixture, "file:/etc/pacman.conf"));
    ASSERT_STREQ("pacman: Modification time mismatch, Size mismatch, SHA256 checksum mismatch",
                 machine_fixture_detail_of(&fixture, "file:/etc/pacman.conf"));
    ASSERT_STREQ("changed", machine_fixture_state_of(&fixture, "file:/etc/pacman.d/mirrorlist"));
    ASSERT_STREQ("changed", machine_fixture_state_of(&fixture, "file:/etc/systemd/system.conf"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/etc/mtab"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/etc/passwd"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/etc/resolv.conf"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/etc/hosts"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/usr/share/man"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/usr/lib/dbus-daemon-launch-helper"));
    machine_fixture_close(&fixture);
}

UTEST(system_files, unreadable_files_are_one_note) {
    machine_fixture fixture;
    open_with_files(&fixture);
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/etc/sudoers"));
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "pacman could not read 2 files (Permission denied)"));
    machine_fixture_close(&fixture);
}

UTEST(system_files, kept_files_are_no_difference) {
    machine_fixture fixture;
    open_with_files(&fixture);
    string_list_add(&fixture.context.overlay.files_keep, "/etc/pacman.conf");
    string_list_add(&fixture.context.overlay.files_keep, "/etc/kept.conf");
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/etc/pacman.conf"));
    ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, "file:/etc/kept.conf"));
    machine_fixture_close(&fixture);
}

UTEST(system_files, without_pacman_there_is_only_a_note) {
    machine_fixture fixture;
    open_with_files(&fixture);
    fake_runner_answer(&fixture.runner, "pacman", 127, "sh: pacman: not found\n");
    ASSERT_TRUE(check(&fixture));
    ASSERT_EQ((size_t)0, fixture.report.count);
    ASSERT_TRUE(machine_fixture_has_note(&fixture, "system files: pacman is not installed"));
    machine_fixture_close(&fixture);
}

UTEST(system_files, windows_compares_no_files) {
    machine_fixture fixture;
    machine_fixture_open(&fixture, "windows-pc", HUMNO_OS_WINDOWS);
    ASSERT_TRUE(check(&fixture));
    ASSERT_EQ((size_t)0, fixture.report.count);
    ASSERT_EQ((size_t)0, fake_runner_commands(&fixture.runner)->count);
    machine_fixture_close(&fixture);
}

UTEST(system_files, keep_records_the_path_only) {
    machine_fixture fixture;
    open_with_files(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_system_files_check, humno_system_files_keep,
                                    "file:/etc/pacman.conf"));
    ASSERT_TRUE(string_list_contains(&fixture.context.overlay.files_keep, "/etc/pacman.conf"));
    ASSERT_TRUE(fixture.context.overlay_changed);
    machine_fixture_close(&fixture);
}

UTEST(system_files, drop_restores_a_changed_file_from_the_cached_package) {
    machine_fixture fixture;
    open_with_files(&fixture);
    machine_fixture_use_snapper(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_system_files_check, humno_system_files_drop,
                                    "file:/etc/pacman.conf"));
    char *expected = text_format("sudo bsdtar -xpf %s/var/cache/pacman/pkg/pacman-7.1.0.r9.g54d9411-3-x86_64.pkg.tar.zst"
                                 " -C %s etc/pacman.conf", FIXTURE_MACHINE_ROOT, FIXTURE_MACHINE_ROOT);
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, expected));
    long pre = fake_runner_index(&fixture.runner, "sudo snapper -c root create --type pre");
    long post = fake_runner_index(&fixture.runner, "sudo snapper -c root create --type post");
    long restore = fake_runner_index(&fixture.runner, expected);
    ASSERT_TRUE(pre >= 0 && restore > pre && post > restore);
    free(expected);
    machine_fixture_close(&fixture);
}

UTEST(system_files, drop_refuses_when_the_installed_version_is_not_cached) {
    machine_fixture fixture;
    open_with_files(&fixture);
    fake_runner_answer(&fixture.runner, "pacman -Q pacman", 0, "pacman 7.2.0-1\n");
    ASSERT_FALSE(machine_fixture_act(&fixture, humno_system_files_check, humno_system_files_drop,
                                     "file:/etc/pacman.conf"));
    ASSERT_TRUE(error_list_mentions(&fixture.errors, "pacman-7.2.0-1 is not in the package cache"));
    ASSERT_TRUE(error_list_mentions(&fixture.errors, "pacman -Sw pacman"));
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "sudo bsdtar"));
    machine_fixture_close(&fixture);
}

#ifndef _WIN32
UTEST(system_files, reports_etc_files_no_package_owns_and_the_system_did_not_generate) {
    machine_fixture fixture;
    open_with_files(&fixture);
    ASSERT_TRUE(check(&fixture));
    ASSERT_STREQ("unowned", machine_fixture_state_of(&fixture, "file:/etc/humno-test.conf"));
    ASSERT_STREQ("unowned", machine_fixture_state_of(&fixture, "file:/etc/kept.conf"));
    ASSERT_STREQ("unowned", machine_fixture_state_of(&fixture, "file:/etc/ssh/sshd_config.d.conf"));
    const char *const quiet[] = { "file:/etc/hosts", "file:/etc/machine-id", "file:/etc/.pwd.lock",
                                  "file:/etc/pacman.d/gnupg/pubring.gpg",
                                  "file:/etc/systemd/system/multi-user.target.wants/sshd.service",
                                  "file:/etc/ssh/ssh_host_ed25519_key" };
    for (size_t index = 0; index < COUNT_OF(quiet); index++) {
        ASSERT_STREQ("(none)", machine_fixture_state_of(&fixture, quiet[index]));
    }
    ASSERT_EQ((size_t)6, fixture.report.count);
    machine_fixture_close(&fixture);
}

UTEST(system_files, drop_deletes_an_unowned_file_between_snapshots) {
    machine_fixture fixture;
    open_with_files(&fixture);
    machine_fixture_use_snapper(&fixture);
    ASSERT_TRUE(machine_fixture_act(&fixture, humno_system_files_check, humno_system_files_drop,
                                    "file:/etc/humno-test.conf"));
    char *expected = text_format("sudo rm -- %s/etc/humno-test.conf", FIXTURE_MACHINE_ROOT);
    long pre = fake_runner_index(&fixture.runner, "sudo snapper -c root create --type pre");
    long remove = fake_runner_index(&fixture.runner, expected);
    ASSERT_TRUE(pre >= 0 && remove > pre);
    free(expected);
    machine_fixture_close(&fixture);
}
#endif
