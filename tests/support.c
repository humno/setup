#include "support.h"

#include "file_tree.h"
#include "platform.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static const char *const VARIABLES[] = { "HUMNO_STATE", "HUMNO_DEVICE", "HUMNO_DATA", "HUMNO_CATALOG",
                                         "HUMNO_CHEZMOI" };

static void remove_files_in(const char *directory) {
    string_list names;
    string_list_init(&names);
    error_list ignored;
    error_list_init(&ignored);
    platform_list_files(directory, &names, &ignored);
    for (size_t index = 0; index < names.count; index++) {
        char *path = path_join(directory, names.items[index]);
        remove(path);
        free(path);
    }
    error_list_free(&ignored);
    string_list_free(&names);
}

char *support_work_directory(const char *name) {
    char *directory = path_join(HUMNO_TEST_WORK, name);
    error_list errors;
    error_list_init(&errors);
    directory_make_all(directory, &errors);
    error_list_free(&errors);
    remove_files_in(directory);
    return directory;
}

void support_clear_environment(void) {
    for (size_t index = 0; index < COUNT_OF(VARIABLES); index++) {
        platform_set_environment(VARIABLES[index], "");
    }
}

void support_fixture_config(humno_config *config, const char *device, humno_os os) {
    memset(config, 0, sizeof *config);
    config->device = text_duplicate(device);
    config->data_directory = text_duplicate(FIXTURE_DATA);
    config->catalog_directory = text_duplicate(FIXTURE_CATALOG);
    config->state_directory = text_duplicate(HUMNO_TEST_WORK);
    config->home_directory = text_duplicate(HUMNO_TEST_WORK);
    config->chezmoi = text_duplicate("chezmoi");
    config->system_root = text_duplicate("/");
    config->os = os;
}

char *support_stream_text(FILE *stream) {
    fflush(stream);
    rewind(stream);
    char *text = platform_read_stream(stream);
    return text == NULL ? text_duplicate("") : text;
}
