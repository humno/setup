#ifndef HUMNO_SETUP_TEST_MACHINE_FIXTURE_H
#define HUMNO_SETUP_TEST_MACHINE_FIXTURE_H

#include "checks.h"
#include "context.h"
#include "fake_runner.h"
#include "report.h"

#define FIXTURE_MACHINE HUMNO_TEST_FIXTURES "/machine"
#define FIXTURE_MACHINE_DATA FIXTURE_MACHINE "/data"
#define FIXTURE_MACHINE_ROOT FIXTURE_MACHINE "/root"

/** A context on the fixtures with a fake runner, as a check, keep or drop sees it. */
typedef struct machine_fixture {
    FILE *log;
    command_runner runner;
    humno_context context;
    humno_report report;
    error_list errors;
    bool opened;
} machine_fixture;

/** Opens on the shared fixture data; not administrator, so privileged commands carry sudo. */
void machine_fixture_open(machine_fixture *fixture, const char *device, humno_os os);

/** As machine_fixture_open, on tests/fixtures/machine/data. */
void machine_fixture_open_data(machine_fixture *fixture, const char *data_directory, const char *device, humno_os os);
void machine_fixture_close(machine_fixture *fixture);

/** Commands starting with the prefix print the content of tests/fixtures/machine/<name>. */
void machine_fixture_answer_file(machine_fixture *fixture, const char *command_prefix, int status, const char *name);

/** The state word of the item with that thing in the fixture's report, or "(none)". */
const char *machine_fixture_state_of(const machine_fixture *fixture, const char *thing);
const char *machine_fixture_detail_of(const machine_fixture *fixture, const char *thing);
bool machine_fixture_has_note(const machine_fixture *fixture, const char *fragment);

typedef bool (*machine_check)(humno_context *context, humno_report *report, error_list *errors);
typedef bool (*machine_action)(humno_context *context, const humno_item *item, error_list *errors);

/** Checks into a fresh report, then keeps or drops the item it has for the thing; false when there is none. */
bool machine_fixture_act(machine_fixture *fixture, machine_check check, machine_action action, const char *thing);

/** Answers findmnt and snapper so that a change is wrapped in a snapshot numbered 42. */
void machine_fixture_use_snapper(machine_fixture *fixture);

#endif
