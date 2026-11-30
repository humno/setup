#include "key.h"

bool humno_key_init(humno_config *config, command_runner *runner, FILE *output, error_list *errors) {
    (void)runner;
    (void)output;
    return humno_config_save(config, errors);
}

bool humno_key_rekey(humno_context *context, error_list *errors) {
    (void)context;
    error_push(errors, NULL, 0, "rekey: not built yet");
    return false;
}
