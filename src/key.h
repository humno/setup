#ifndef HUMNO_SETUP_KEY_H
#define HUMNO_SETUP_KEY_H

#include "context.h"

/**
 * Saves the configuration, creates this device's age identity with chezmoi when there is none, and writes its
 * recipient into the device's overlay. Never prints the identity.
 */
bool humno_key_init(humno_config *config, command_runner *runner, FILE *output, error_list *errors);

/** Decrypts every stored secret with this device's identity and encrypts it again to every device's recipient. */
bool humno_key_rekey(humno_context *context, error_list *errors);

#endif
