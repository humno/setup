#include "catalog.h"
#include "expected.h"
#include "overlay.h"
#include "support.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>

typedef struct expected_case {
    humno_config config;
    catalog available;
    humno_overlay overlay;
    humno_expected expected;
    error_list errors;
    bool built;
} expected_case;

static void build_case(expected_case *test_case, const char *device, humno_os os) {
    support_fixture_config(&test_case->config, device, os);
    error_list_init(&test_case->errors);
    catalog_load(FIXTURE_CATALOG, FIXTURE_DATA, &test_case->available, &test_case->errors);
    char *path = humno_config_overlay_path(&test_case->config);
    humno_overlay_load(path, &test_case->overlay, &test_case->errors);
    free(path);
    test_case->built = humno_expected_build(&test_case->config, &test_case->available, &test_case->overlay,
                                            &test_case->expected, &test_case->errors);
}

static void free_case(expected_case *test_case) {
    humno_expected_free(&test_case->expected);
    humno_overlay_free(&test_case->overlay);
    catalog_free(&test_case->available);
    humno_config_free(&test_case->config);
    error_list_free(&test_case->errors);
}

static const char *app_of(const expected_case *test_case, const char *manager, const char *name) {
    const catalog_entry *app = humno_expected_app_of_package(&test_case->available, &test_case->expected, manager, name);
    return app == NULL ? "(none)" : app->id;
}

UTEST(expected, linux_resolves_the_setup_with_the_overlay_s_apps) {
    expected_case test_case;
    build_case(&test_case, "laptop", HUMNO_OS_LINUX);
    ASSERT_TRUE(test_case.built);
    ASSERT_EQ((size_t)0, test_case.errors.count);
    ASSERT_STREQ("arch", test_case.expected.distro);
    ASSERT_STREQ("paru", test_case.expected.aur_helper);
    const humno_expected *expected = &test_case.expected;
    ASSERT_EQ((size_t)4, expected->apps.count);
    ASSERT_TRUE(string_list_contains(&expected->apps, "git"));
    ASSERT_TRUE(string_list_contains(&expected->apps, "docker"));
    ASSERT_TRUE(string_list_contains(&expected->apps, "steam"));
    ASSERT_TRUE(string_list_contains(&expected->apps, "obsidian"));
    ASSERT_FALSE(string_list_contains(&expected->apps, "firefox"));
    free_case(&test_case);
}

UTEST(expected, linux_takes_an_added_app_s_packages_and_not_a_removed_one_s) {
    expected_case test_case;
    build_case(&test_case, "laptop", HUMNO_OS_LINUX);
    const humno_expected *expected = &test_case.expected;
    ASSERT_TRUE(string_list_contains(&expected->packages, "steam"));
    ASSERT_TRUE(string_list_contains(&expected->packages, "git"));
    ASSERT_TRUE(string_list_contains(&expected->packages, "base-devel"));
    ASSERT_TRUE(string_list_contains(&expected->packages, "docker"));
    ASSERT_TRUE(string_list_contains(&expected->packages, "htop"));
    ASSERT_TRUE(string_list_contains(&expected->packages, "neovim"));
    ASSERT_FALSE(string_list_contains(&expected->packages, "firefox"));
    ASSERT_TRUE(string_list_contains(&expected->flatpak, "md.obsidian.Obsidian"));
    ASSERT_TRUE(string_list_contains(&expected->flatpak, "org.example.Tool"));
    ASSERT_TRUE(string_list_contains(&expected->flatpak, "com.example.Extra"));
    ASSERT_TRUE(string_list_contains(&expected->aur, "paru-bin"));
    ASSERT_EQ((size_t)0, expected->winget.count);
    free_case(&test_case);
}

UTEST(expected, linux_takes_the_services_of_apps_setup_and_overlay) {
    expected_case test_case;
    build_case(&test_case, "laptop", HUMNO_OS_LINUX);
    const humno_expected *expected = &test_case.expected;
    ASSERT_TRUE(string_list_contains(&expected->services_system, "docker.service"));
    ASSERT_TRUE(string_list_contains(&expected->services_system, "fstrim.timer"));
    ASSERT_TRUE(string_list_contains(&expected->services_system, "sshd.service"));
    ASSERT_TRUE(string_list_contains(&expected->services_user, "pipewire.service"));
    ASSERT_TRUE(string_list_contains(&expected->services_user, "syncthing.service"));
    free_case(&test_case);
}

UTEST(expected, linux_needs_the_overlay_to_name_a_setup) {
    expected_case test_case;
    build_case(&test_case, "windows-pc", HUMNO_OS_LINUX);
    ASSERT_FALSE(test_case.built);
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "windows-pc.toml"));
    ASSERT_TRUE(error_list_mentions(&test_case.errors, "names no setup"));
    free_case(&test_case);
}

UTEST(expected, windows_takes_the_setup_s_apps_that_install_on_windows) {
    expected_case test_case;
    build_case(&test_case, "laptop", HUMNO_OS_WINDOWS);
    ASSERT_TRUE(test_case.built);
    const humno_expected *expected = &test_case.expected;
    ASSERT_TRUE(expected->distro == NULL);
    ASSERT_EQ((size_t)2, expected->apps.count);
    ASSERT_TRUE(string_list_contains(&expected->apps, "git"));
    ASSERT_TRUE(string_list_contains(&expected->apps, "steam"));
    ASSERT_EQ((size_t)3, expected->winget.count);
    ASSERT_TRUE(string_list_contains(&expected->winget, "Git.Git"));
    ASSERT_TRUE(string_list_contains(&expected->winget, "Valve.Steam"));
    ASSERT_TRUE(string_list_contains(&expected->winget, "Mozilla.Thunderbird"));
    ASSERT_FALSE(string_list_contains(&expected->winget, "Mozilla.Firefox"));
    ASSERT_EQ((size_t)0, expected->packages.count);
    free_case(&test_case);
}

UTEST(expected, windows_without_a_setup_takes_only_the_added_apps) {
    expected_case test_case;
    build_case(&test_case, "windows-pc", HUMNO_OS_WINDOWS);
    ASSERT_TRUE(test_case.built);
    const humno_expected *expected = &test_case.expected;
    ASSERT_EQ((size_t)1, expected->apps.count);
    ASSERT_STREQ("steam", expected->apps.items[0]);
    ASSERT_EQ((size_t)2, expected->winget.count);
    ASSERT_TRUE(string_list_contains(&expected->winget, "Valve.Steam"));
    ASSERT_TRUE(string_list_contains(&expected->winget, "Mozilla.Thunderbird"));
    free_case(&test_case);
}

UTEST(expected, a_package_belongs_to_the_app_that_installs_it) {
    expected_case test_case;
    build_case(&test_case, "laptop", HUMNO_OS_LINUX);
    ASSERT_STREQ("steam", app_of(&test_case, "pacman", "steam"));
    ASSERT_STREQ("spotify", app_of(&test_case, "pacman", "spotify"));
    ASSERT_STREQ("obsidian", app_of(&test_case, "flatpak", "md.obsidian.Obsidian"));
    ASSERT_STREQ("firefox", app_of(&test_case, "pacman", "firefox"));
    ASSERT_STREQ("(none)", app_of(&test_case, "pacman", "neovim"));
    ASSERT_STREQ("(none)", app_of(&test_case, "flatpak", "steam"));
    free_case(&test_case);
}

UTEST(expected, a_shared_package_belongs_to_an_app_the_device_takes) {
    expected_case test_case;
    build_case(&test_case, "laptop", HUMNO_OS_LINUX);
    ASSERT_STREQ("git", app_of(&test_case, "pacman", "base-devel"));
    free_case(&test_case);
    build_case(&test_case, "laptop", HUMNO_OS_WINDOWS);
    ASSERT_STREQ("(none)", app_of(&test_case, "pacman", "base-devel"));
    ASSERT_STREQ("steam", app_of(&test_case, "winget", "Valve.Steam"));
    ASSERT_STREQ("firefox", app_of(&test_case, "winget", "Mozilla.Firefox"));
    free_case(&test_case);
}
