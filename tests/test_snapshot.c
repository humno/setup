#include "machine_fixture.h"
#include "snapshot.h"
#include "utest.h"

static const char *const PRE_COMMAND = "sudo snapper -c root create --type pre --cleanup-algorithm number "
                                       "--print-number --description humno-setup drop file:/etc/x";
static const char *const POST_COMMAND = "sudo snapper -c root create --type post --cleanup-algorithm number "
                                        "--print-number --pre-number 42 --description humno-setup drop file:/etc/x";

UTEST(snapshot, takes_none_when_the_root_is_not_btrfs) {
    machine_fixture fixture;
    machine_fixture_open(&fixture, "laptop", HUMNO_OS_LINUX);
    fake_runner_answer(&fixture.runner, "findmnt -no FSTYPE /", 0, "ext4\n");
    humno_snapshot snapshot = humno_snapshot_begin(&fixture.context, "humno-setup drop file:/etc/x", &fixture.errors);
    humno_snapshot_end(&fixture.context, snapshot, "humno-setup drop file:/etc/x", &fixture.errors);
    ASSERT_EQ(0L, snapshot.number);
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "snapper"));
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "sudo snapper"));
    ASSERT_EQ((size_t)0, fixture.errors.count);
    machine_fixture_close(&fixture);
}

UTEST(snapshot, takes_none_when_snapper_is_not_installed) {
    machine_fixture fixture;
    machine_fixture_open(&fixture, "laptop", HUMNO_OS_LINUX);
    fake_runner_answer(&fixture.runner, "findmnt -no FSTYPE /", 0, "btrfs\n");
    fake_runner_answer(&fixture.runner, "snapper --version", 127, "sh: snapper: not found\n");
    humno_snapshot snapshot = humno_snapshot_begin(&fixture.context, "humno-setup drop file:/etc/x", &fixture.errors);
    ASSERT_EQ(0L, snapshot.number);
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "sudo snapper"));
    ASSERT_EQ((size_t)0, fixture.errors.count);
    machine_fixture_close(&fixture);
}

UTEST(snapshot, pairs_a_pre_and_a_post_snapshot_on_btrfs) {
    machine_fixture fixture;
    machine_fixture_open(&fixture, "laptop", HUMNO_OS_LINUX);
    machine_fixture_use_snapper(&fixture);
    humno_snapshot snapshot = humno_snapshot_begin(&fixture.context, "humno-setup drop file:/etc/x", &fixture.errors);
    ASSERT_EQ(42L, snapshot.number);
    humno_snapshot_end(&fixture.context, snapshot, "humno-setup drop file:/etc/x", &fixture.errors);
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, PRE_COMMAND));
    ASSERT_TRUE(fake_runner_ran(&fixture.runner, POST_COMMAND));
    ASSERT_LT(fake_runner_index(&fixture.runner, PRE_COMMAND), fake_runner_index(&fixture.runner, POST_COMMAND));
    ASSERT_EQ((size_t)0, fixture.errors.count);
    machine_fixture_close(&fixture);
}

UTEST(snapshot, as_root_snapper_runs_without_sudo) {
    machine_fixture fixture;
    machine_fixture_open(&fixture, "laptop", HUMNO_OS_LINUX);
    fixture.context.administrator = true;
    fake_runner_answer(&fixture.runner, "findmnt -no FSTYPE /", 0, "btrfs\n");
    fake_runner_answer(&fixture.runner, "snapper -c root create --type pre", 0, "7\n");
    humno_snapshot snapshot = humno_snapshot_begin(&fixture.context, "humno-setup drop file:/etc/x", &fixture.errors);
    ASSERT_EQ(7L, snapshot.number);
    ASSERT_EQ((size_t)0, fake_runner_count(&fixture.runner, "sudo "));
    machine_fixture_close(&fixture);
}

UTEST(snapshot, a_failed_pre_snapshot_is_an_error) {
    machine_fixture fixture;
    machine_fixture_open(&fixture, "laptop", HUMNO_OS_LINUX);
    machine_fixture_use_snapper(&fixture);
    fake_runner_answer(&fixture.runner, "sudo snapper -c root create --type pre", 1, "Unknown config.\n");
    humno_snapshot snapshot = humno_snapshot_begin(&fixture.context, "humno-setup drop file:/etc/x", &fixture.errors);
    ASSERT_EQ(0L, snapshot.number);
    ASSERT_TRUE(error_list_mentions(&fixture.errors, "did not create a snapshot"));
    machine_fixture_close(&fixture);
}
