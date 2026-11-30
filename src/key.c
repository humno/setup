#include "key.h"

#include "platform.h"
#include "render.h"
#include "text.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char *const RECIPIENT_PREFIX = "age1";

/** The first line of the output with surrounding white space removed. */
static char *first_line(const char *output) {
    while (isspace((unsigned char)*output)) {
        output++;
    }
    size_t length = strcspn(output, "\r\n");
    while (length > 0 && isspace((unsigned char)output[length - 1])) {
        length--;
    }
    return text_format("%.*s", (int)length, output);
}

/** @implNote chezmoi writes the identity with mode 0600 itself (measured with 2.74.1). */
static bool create_identity(const humno_config *config, command_runner *runner, const humno_render *render,
                            const char *key_path, FILE *output, error_list *errors) {
    const char *const command[] = { "age-keygen", "--output", key_path, NULL };
    if (!humno_render_chezmoi(runner, config, render, NULL, command, NULL, errors)) {
        return false;
    }
    fprintf(output, "created this device's age key %s; it never leaves this device\n", key_path);
    return true;
}

static char *read_recipient(const humno_config *config, command_runner *runner, const humno_render *render,
                            const char *key_path, error_list *errors) {
    const char *const command[] = { "age-keygen", "--convert", key_path, NULL };
    char *output = NULL;
    if (!humno_render_chezmoi(runner, config, render, NULL, command, &output, errors)) {
        return NULL;
    }
    char *recipient = first_line(output);
    free(output);
    if (strncmp(recipient, RECIPIENT_PREFIX, strlen(RECIPIENT_PREFIX)) != 0 || strchr(recipient, ' ') != NULL) {
        error_push(errors, key_path, 0, "chezmoi gave no age recipient for this key");
        free(recipient);
        return NULL;
    }
    return recipient;
}

static bool write_recipient(const humno_config *config, const char *recipient, FILE *output, error_list *errors) {
    char *path = humno_config_overlay_path(config);
    humno_overlay overlay;
    bool written = humno_overlay_load(path, &overlay, errors);
    if (written) {
        free(overlay.age_recipient);
        overlay.age_recipient = text_duplicate(recipient);
        written = humno_overlay_save(path, &overlay, errors);
    }
    if (written) {
        fprintf(output, "this device's recipient is %s\n", recipient);
        fprintf(output, "wrote %s; commit it in %s with git, then run humno-setup rekey on a device that already "
                        "reads the secrets\n",
                path, config->data_directory);
    }
    humno_overlay_free(&overlay);
    free(path);
    return written;
}

static bool ensure_recipient(humno_config *config, command_runner *runner, const humno_render *render, FILE *output,
                             error_list *errors) {
    char *key_path = humno_config_key_path(config);
    bool valid = platform_is_file(key_path) || create_identity(config, runner, render, key_path, output, errors);
    char *recipient = valid ? read_recipient(config, runner, render, key_path, errors) : NULL;
    valid = recipient != NULL && write_recipient(config, recipient, output, errors);
    free(recipient);
    free(key_path);
    return valid;
}

bool humno_key_init(humno_config *config, command_runner *runner, FILE *output, error_list *errors) {
    if (!humno_config_save(config, errors)) {
        return false;
    }
    humno_render render;
    bool valid = humno_render_create(config, NULL, &render, errors) &&
                 ensure_recipient(config, runner, &render, output, errors);
    humno_render_destroy(&render);
    return valid;
}

static bool require_identity_and_recipients(const humno_context *context, error_list *errors) {
    char *key_path = humno_config_key_path(&context->config);
    bool has_key = platform_is_file(key_path);
    free(key_path);
    if (!has_key) {
        error_push(errors, NULL, 0, "this device has no age key: run humno-setup init");
        return false;
    }
    string_list recipients;
    string_list_init(&recipients);
    char *overlays = humno_config_overlays_directory(&context->config);
    bool valid = humno_overlay_recipients(overlays, &recipients, errors);
    free(overlays);
    if (valid && recipients.count == 0) {
        error_push(errors, NULL, 0, "no device has an age_recipient to encrypt to: run humno-setup init");
        valid = false;
    }
    string_list_free(&recipients);
    return valid;
}

/** @implNote The plain text lives only in the render's temporary folder, which is removed afterwards. */
static bool rekey_file(humno_context *context, const humno_render *render, const char *sealed, error_list *errors) {
    char *plain = path_join(render->directory, "plain");
    const char *const decrypt[] = { "decrypt", "--output", plain, sealed, NULL };
    const char *const encrypt[] = { "encrypt", "--output", sealed, plain, NULL };
    bool valid = humno_render_chezmoi(context->runner, &context->config, render, NULL, decrypt, NULL, errors) &&
                 humno_render_chezmoi(context->runner, &context->config, render, NULL, encrypt, NULL, errors);
    remove(plain);
    free(plain);
    return valid;
}

static bool sealed_files(const humno_context *context, string_list *sealed, error_list *errors) {
    char *store = humno_config_store_directory(&context->config);
    string_list stored;
    string_list_init(&stored);
    bool valid = !platform_is_directory(store) || humno_render_walk(store, &stored, errors);
    for (size_t index = 0; index < stored.count; index++) {
        if (text_ends_with(stored.items[index], ".age")) {
            char *path = path_join(store, stored.items[index]);
            string_list_add(sealed, path);
            free(path);
        }
    }
    string_list_free(&stored);
    free(store);
    return valid;
}

bool humno_key_rekey(humno_context *context, error_list *errors) {
    if (!require_identity_and_recipients(context, errors)) {
        return false;
    }
    string_list sealed;
    string_list_init(&sealed);
    humno_render render;
    memset(&render, 0, sizeof render);
    bool valid = sealed_files(context, &sealed, errors) && humno_render_create(&context->config, NULL, &render, errors);
    for (size_t index = 0; valid && index < sealed.count; index++) {
        valid = rekey_file(context, &render, sealed.items[index], errors);
    }
    if (valid) {
        fprintf(context->output, "encrypted %zu secret%s again to every device's recipient; commit settings/ in %s "
                                 "with git\n",
                sealed.count, sealed.count == 1 ? "" : "s", context->config.data_directory);
    }
    humno_render_destroy(&render);
    string_list_free(&sealed);
    return valid;
}
