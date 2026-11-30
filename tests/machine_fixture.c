#include "machine_fixture.h"

#include "document.h"
#include "platform.h"
#include "support.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

void machine_fixture_open_data(machine_fixture *fixture, const char *data_directory, const char *device, humno_os os) {
    memset(fixture, 0, sizeof *fixture);
    humno_config config;
    support_fixture_config(&config, device, os);
    free(config.data_directory);
    config.data_directory = text_duplicate(data_directory);
    fixture->log = platform_temporary_file();
    fixture->runner = fake_runner_create(fixture->log);
    error_list_init(&fixture->errors);
    humno_report_init(&fixture->report);
    fixture->opened = humno_context_open_with(&fixture->context, config, &fixture->runner, stdout, &fixture->errors);
    fixture->context.administrator = false;
}

void machine_fixture_open(machine_fixture *fixture, const char *device, humno_os os) {
    machine_fixture_open_data(fixture, FIXTURE_DATA, device, os);
}

void machine_fixture_close(machine_fixture *fixture) {
    humno_report_free(&fixture->report);
    humno_context_close(&fixture->context);
    fake_runner_free(&fixture->runner);
    fclose(fixture->log);
    error_list_free(&fixture->errors);
}

void machine_fixture_answer_file(machine_fixture *fixture, const char *command_prefix, int status, const char *name) {
    char *path = path_join(FIXTURE_MACHINE, name);
    char *text = NULL;
    error_list errors;
    error_list_init(&errors);
    file_read_all(path, &text, &errors);
    fake_runner_answer(&fixture->runner, command_prefix, status, text == NULL ? "" : text);
    free(text);
    error_list_free(&errors);
    free(path);
}

static const humno_item *item_of(const machine_fixture *fixture, const char *thing) {
    return humno_report_find(&fixture->report, thing);
}

const char *machine_fixture_state_of(const machine_fixture *fixture, const char *thing) {
    const humno_item *item = item_of(fixture, thing);
    return item == NULL ? "(none)" : humno_state_word(item->state);
}

const char *machine_fixture_detail_of(const machine_fixture *fixture, const char *thing) {
    const humno_item *item = item_of(fixture, thing);
    return item == NULL || item->detail == NULL ? "(none)" : item->detail;
}

bool machine_fixture_has_note(const machine_fixture *fixture, const char *fragment) {
    for (size_t index = 0; index < fixture->report.notes.count; index++) {
        if (strstr(fixture->report.notes.items[index], fragment) != NULL) {
            return true;
        }
    }
    return false;
}

bool machine_fixture_act(machine_fixture *fixture, machine_check check, machine_action action, const char *thing) {
    humno_report_free(&fixture->report);
    humno_report_init(&fixture->report);
    check(&fixture->context, &fixture->report, &fixture->errors);
    const humno_item *item = item_of(fixture, thing);
    return item != NULL && action(&fixture->context, item, &fixture->errors);
}

void machine_fixture_use_snapper(machine_fixture *fixture) {
    fake_runner_answer(&fixture->runner, "findmnt -no FSTYPE /", 0, "btrfs\n");
    fake_runner_answer(&fixture->runner, "snapper --version", 0, "snapper 0.12.1\n");
    fake_runner_answer(&fixture->runner, "sudo snapper -c root create --type pre", 0, "42\n");
    fake_runner_answer(&fixture->runner, "sudo snapper -c root create --type post", 0, "43\n");
}
