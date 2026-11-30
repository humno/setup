#include "document.h"
#include "file_tree.h"
#include "overlay.h"
#include "support.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

static const char *const LAPTOP_TEXT = "setup = \"workstation\"\n"
                                       "age_recipient = \"age1laptop\"\n"
                                       "\n"
                                       "[apps]\n"
                                       "add = [\"obsidian\", \"steam\"]\n"
                                       "remove = [\"firefox\"]\n"
                                       "\n"
                                       "[packages]\n"
                                       "pacman = [\"neovim\"]\n"
                                       "flatpak = [\"com.example.Extra\"]\n"
                                       "winget = [\"Mozilla.Thunderbird\"]\n"
                                       "\n"
                                       "[services]\n"
                                       "system = [\"sshd.service\"]\n"
                                       "user = [\"syncthing.service\"]\n";

static bool load_text(const char *name, const char *text, humno_overlay *overlay, error_list *errors) {
    char *directory = support_work_directory(name);
    char *path = path_join(directory, "device.toml");
    file_write_text(path, text, errors);
    bool loaded = humno_overlay_load(path, overlay, errors);
    free(path);
    free(directory);
    return loaded;
}

UTEST(overlay, reads_every_section) {
    humno_overlay overlay;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_overlay_load(FIXTURE_DEVICES "/laptop.toml", &overlay, &errors));
    ASSERT_EQ((size_t)0, errors.count);
    ASSERT_STREQ("workstation", overlay.setup);
    ASSERT_STREQ("age1laptop", overlay.age_recipient);
    ASSERT_EQ((size_t)2, overlay.apps_add.count);
    ASSERT_STREQ("steam", overlay.apps_add.items[0]);
    ASSERT_STREQ("firefox", overlay.apps_remove.items[0]);
    ASSERT_STREQ("neovim", overlay.pacman.items[0]);
    ASSERT_STREQ("com.example.Extra", overlay.flatpak.items[0]);
    ASSERT_STREQ("Mozilla.Thunderbird", overlay.winget.items[0]);
    ASSERT_STREQ("sshd.service", overlay.services_system.items[0]);
    ASSERT_STREQ("syncthing.service", overlay.services_user.items[0]);
    ASSERT_EQ((size_t)0, overlay.files_keep.count);
    humno_overlay_free(&overlay);
    error_list_free(&errors);
}

UTEST(overlay, a_missing_file_is_an_empty_overlay) {
    humno_overlay overlay;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_overlay_load(FIXTURE_DEVICES "/nobody.toml", &overlay, &errors));
    ASSERT_TRUE(overlay.setup == NULL);
    ASSERT_EQ((size_t)0, overlay.apps_add.count);
    char *text = humno_overlay_to_toml(&overlay);
    ASSERT_STREQ("", text);
    free(text);
    humno_overlay_free(&overlay);
    error_list_free(&errors);
}

UTEST(overlay, refuses_an_unknown_section) {
    humno_overlay overlay;
    error_list errors;
    error_list_init(&errors);
    ASSERT_FALSE(load_text("overlay-section", "setup = \"workstation\"\n[service]\nsystem = [\"a\"]\n", &overlay,
                           &errors));
    ASSERT_TRUE(error_list_mentions(&errors, "unknown key"));
    humno_overlay_free(&overlay);
    error_list_free(&errors);
}

UTEST(overlay, refuses_an_unknown_key_inside_a_section) {
    humno_overlay overlay;
    error_list errors;
    error_list_init(&errors);
    ASSERT_FALSE(load_text("overlay-key", "[apps]\nadd = [\"git\"]\nremvoe = [\"firefox\"]\n", &overlay, &errors));
    ASSERT_TRUE(error_list_mentions(&errors, "unknown key"));
    humno_overlay_free(&overlay);
    error_list_free(&errors);
}

UTEST(overlay, refuses_a_list_that_is_not_strings) {
    humno_overlay overlay;
    error_list errors;
    error_list_init(&errors);
    ASSERT_FALSE(load_text("overlay-shape", "[files]\nkeep = \"/etc/hosts\"\n", &overlay, &errors));
    ASSERT_TRUE(errors.count > 0);
    humno_overlay_free(&overlay);
    error_list_free(&errors);
}

UTEST(overlay, writes_the_canonical_form) {
    humno_overlay overlay;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_overlay_load(FIXTURE_DEVICES "/laptop.toml", &overlay, &errors));
    char *text = humno_overlay_to_toml(&overlay);
    ASSERT_STREQ(LAPTOP_TEXT, text);
    free(text);
    humno_overlay_free(&overlay);
    error_list_free(&errors);
}

UTEST(overlay, writes_only_non_empty_sections_sorted_and_without_duplicates) {
    humno_overlay overlay;
    humno_overlay_init(&overlay);
    string_list_add(&overlay.files_keep, "/etc/pacman.conf");
    string_list_add(&overlay.files_keep, "/etc/hosts");
    string_list_add(&overlay.files_keep, "/etc/hosts");
    string_list_add(&overlay.settings_remove, "git/.gitconfig");
    char *text = humno_overlay_to_toml(&overlay);
    ASSERT_STREQ("[files]\n"
                 "keep = [\"/etc/hosts\", \"/etc/pacman.conf\"]\n"
                 "\n"
                 "[settings]\n"
                 "remove = [\"git/.gitconfig\"]\n",
                 text);
    free(text);
    humno_overlay_free(&overlay);
}

UTEST(overlay, escapes_strings_as_toml_basic_strings) {
    humno_overlay overlay;
    humno_overlay_init(&overlay);
    overlay.setup = text_duplicate("a\"b\\c\td");
    string_list_add(&overlay.settings_add, "app/line\nbreak");
    char *text = humno_overlay_to_toml(&overlay);
    ASSERT_STREQ("setup = \"a\\\"b\\\\c\\td\"\n\n[settings]\nadd = [\"app/line\\nbreak\"]\n", text);
    humno_overlay reloaded;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(load_text("overlay-escape", text, &reloaded, &errors));
    ASSERT_STREQ(overlay.setup, reloaded.setup);
    ASSERT_STREQ("app/line\nbreak", reloaded.settings_add.items[0]);
    free(text);
    humno_overlay_free(&reloaded);
    humno_overlay_free(&overlay);
    error_list_free(&errors);
}

UTEST(overlay, a_saved_overlay_reads_back_the_same) {
    humno_overlay overlay;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_overlay_load(FIXTURE_DEVICES "/laptop.toml", &overlay, &errors));
    string_list_add(&overlay.files_keep, "/etc/hosts");
    char *directory = support_work_directory("overlay-round-trip");
    char *path = path_join(directory, "devices/laptop.toml");
    ASSERT_TRUE(humno_overlay_save(path, &overlay, &errors));
    humno_overlay reloaded;
    ASSERT_TRUE(humno_overlay_load(path, &reloaded, &errors));
    char *first = humno_overlay_to_toml(&overlay);
    char *second = humno_overlay_to_toml(&reloaded);
    ASSERT_STREQ(first, second);
    char *on_disk = NULL;
    ASSERT_TRUE(file_read_all(path, &on_disk, &errors));
    ASSERT_STREQ(first, on_disk);
    ASSERT_EQ((size_t)0, errors.count);
    free(on_disk);
    free(first);
    free(second);
    free(path);
    free(directory);
    humno_overlay_free(&reloaded);
    humno_overlay_free(&overlay);
    error_list_free(&errors);
}

UTEST(overlay, recipients_are_every_device_s_sorted) {
    string_list recipients;
    string_list_init(&recipients);
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_overlay_recipients(FIXTURE_DEVICES, &recipients, &errors));
    ASSERT_EQ((size_t)2, recipients.count);
    ASSERT_STREQ("age1desktop", recipients.items[0]);
    ASSERT_STREQ("age1laptop", recipients.items[1]);
    string_list_free(&recipients);
    error_list_free(&errors);
}

UTEST(overlay, a_missing_overlays_folder_has_no_recipients) {
    string_list recipients;
    string_list_init(&recipients);
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_overlay_recipients(FIXTURE_DATA "/nowhere", &recipients, &errors));
    ASSERT_EQ((size_t)0, recipients.count);
    string_list_free(&recipients);
    error_list_free(&errors);
}
