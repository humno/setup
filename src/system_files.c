#include "checks.h"

#include "platform.h"
#include "probe.h"
#include "probe_tree.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static const char *const FILE_PREFIX = "file:";
static const char *const TIME_ONLY_REASON = "Modification time mismatch";
static const char *const PERMISSION_REASON = "Permission denied";
static const char *const PACKAGE_CACHE = "/var/cache/pacman/pkg";

/** @implNote Only /etc is compared: elsewhere pacman -Qkk mostly reports what NoExtract or a container left out. */
static const char *const ETC_FOLDER = "/etc/";

/**
 * Paths below /etc the system writes itself: whole files, or every path that starts with a folder ending in '/'.
 * Neither changed nor unowned: the account databases change with every user, mtab and resolv.conf with every boot.
 */
static const char *const GENERATED_PATHS[] = {
    "/etc/.pwd.lock",
    "/etc/.updated",
    "/etc/adjtime",
    "/etc/ca-certificates/extracted/",
    "/etc/group",
    "/etc/group-",
    "/etc/gshadow",
    "/etc/gshadow-",
    "/etc/hostname",
    "/etc/ld.so.cache",
    "/etc/locale.conf",
    "/etc/localtime",
    "/etc/machine-id",
    "/etc/mtab",
    "/etc/os-release",
    "/etc/pacman.d/gnupg/",
    "/etc/passwd",
    "/etc/passwd-",
    "/etc/resolv.conf",
    "/etc/shadow",
    "/etc/shadow-",
    "/etc/ssh/ssh_host_",
    "/etc/ssl/certs/",
    "/etc/udev/hwdb.bin",
    "/etc/vconsole.conf",
};

static const char *const ENABLEMENT_FOLDERS[] = { "/etc/systemd/system/", "/etc/systemd/user/" };
static const char *const ENABLEMENT_SUFFIXES[] = { ".wants/", ".requires/" };

/** One path pacman -Qkk complained about and every reason it gave. */
typedef struct changed_file {
    char *path;
    char *package;
    string_list reasons;
} changed_file;

typedef struct changed_files {
    changed_file *items;
    size_t count;
    size_t permission_denied;
} changed_files;

static bool starts_with(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static void changed_files_free(changed_files *files) {
    for (size_t index = 0; index < files->count; index++) {
        free(files->items[index].path);
        free(files->items[index].package);
        string_list_free(&files->items[index].reasons);
    }
    free(files->items);
}

static changed_file *changed_file_for(changed_files *files, const char *path, const char *package) {
    for (size_t index = 0; index < files->count; index++) {
        if (strcmp(files->items[index].path, path) == 0) {
            return &files->items[index];
        }
    }
    files->items = memory_reallocate(files->items, (files->count + 1) * sizeof *files->items);
    changed_file *file = &files->items[files->count++];
    file->path = text_duplicate(path);
    file->package = text_duplicate(package);
    string_list_init(&file->reasons);
    return file;
}

/** Splits "warning: pkg: /path (Reason)" or "backup file: pkg: /path (Reason)"; false for any other line. */
static bool split_check_line(const char *line, char **package, char **path, char **reason) {
    const char *rest = NULL;
    if (starts_with(line, "warning: ")) {
        rest = line + strlen("warning: ");
    } else if (starts_with(line, "backup file: ")) {
        rest = line + strlen("backup file: ");
    } else {
        return false;
    }
    const char *package_end = strstr(rest, ": /");
    const char *reason_start = strrchr(rest, '(');
    size_t length = strlen(rest);
    if (package_end == NULL || reason_start == NULL || reason_start < package_end + 3 || rest[length - 1] != ')' ||
        reason_start[-1] != ' ') {
        return false;
    }
    *package = text_format("%.*s", (int)(package_end - rest), rest);
    *path = text_format("%.*s", (int)(reason_start - 1 - (package_end + 2)), package_end + 2);
    *reason = text_format("%.*s", (int)(rest + length - 1 - (reason_start + 1)), reason_start + 1);
    return true;
}

static void read_check_line(changed_files *files, const char *line) {
    char *package = NULL;
    char *path = NULL;
    char *reason = NULL;
    if (!split_check_line(line, &package, &path, &reason)) {
        return;
    }
    bool in_etc = starts_with(path, ETC_FOLDER);
    if (in_etc && strcmp(reason, PERMISSION_REASON) == 0) {
        files->permission_denied++;
    } else if (in_etc) {
        string_list_add_unique(&changed_file_for(files, path, package)->reasons, reason);
    }
    free(package);
    free(path);
    free(reason);
}

static bool only_time_differs(const changed_file *file) {
    return file->reasons.count == 1 && strcmp(file->reasons.items[0], TIME_ONLY_REASON) == 0;
}

static bool is_generated(const char *path);

static void report_changed(humno_context *context, humno_report *report, const changed_files *files) {
    for (size_t index = 0; index < files->count; index++) {
        const changed_file *file = &files->items[index];
        if (only_time_differs(file) || is_generated(file->path) ||
            string_list_contains(&context->overlay.files_keep, file->path)) {
            continue;
        }
        char *thing = text_format("%s%s", FILE_PREFIX, file->path);
        char *reasons = string_list_join(&file->reasons, ", ");
        char *detail = text_format("%s: %s", file->package, reasons);
        humno_report_add(report, HUMNO_STATE_CHANGED, thing, detail);
        free(detail);
        free(reasons);
        free(thing);
    }
    if (files->permission_denied > 0) {
        humno_report_note(report, "system files: pacman could not read %zu file%s (Permission denied); run status "
                                  "as root to check them", files->permission_denied,
                          files->permission_denied == 1 ? "" : "s");
    }
}

static bool check_changed(humno_context *context, humno_report *report) {
    const char *const arguments[] = { "pacman", "-Qkk", NULL };
    char *output = NULL;
    int status = humno_probe_run(context, arguments, &output);
    if (humno_probe_is_missing(status)) {
        humno_report_note(report, "system files: pacman is not installed");
        free(output);
        return false;
    }
    string_list lines;
    string_list_init(&lines);
    humno_probe_lines(output, &lines);
    changed_files files = { 0 };
    for (size_t index = 0; index < lines.count; index++) {
        read_check_line(&files, lines.items[index]);
    }
    report_changed(context, report, &files);
    changed_files_free(&files);
    string_list_free(&lines);
    free(output);
    return true;
}

static bool is_enablement_link(const char *path) {
    for (size_t folder = 0; folder < COUNT_OF(ENABLEMENT_FOLDERS); folder++) {
        if (!starts_with(path, ENABLEMENT_FOLDERS[folder])) {
            continue;
        }
        for (size_t suffix = 0; suffix < COUNT_OF(ENABLEMENT_SUFFIXES); suffix++) {
            if (strstr(path + strlen(ENABLEMENT_FOLDERS[folder]), ENABLEMENT_SUFFIXES[suffix]) != NULL) {
                return true;
            }
        }
    }
    return false;
}

static bool is_generated(const char *path) {
    for (size_t index = 0; index < COUNT_OF(GENERATED_PATHS); index++) {
        const char *generated = GENERATED_PATHS[index];
        bool is_prefix = text_ends_with(generated, "/") || text_ends_with(generated, "_");
        if (is_prefix ? starts_with(path, generated) : strcmp(path, generated) == 0) {
            return true;
        }
    }
    return is_enablement_link(path);
}

static int compare_texts(const void *left, const void *right) {
    return strcmp(*(char *const *)left, *(char *const *)right);
}

static bool is_owned(const string_list *owned, const char *path) {
    return bsearch(&path, owned->items, owned->count, sizeof *owned->items, compare_texts) != NULL;
}

static bool read_owned(humno_context *context, humno_report *report, string_list *owned) {
    const char *const arguments[] = { "pacman", "-Qlq", NULL };
    char *output = NULL;
    int status = humno_probe_run(context, arguments, &output);
    string_list lines;
    string_list_init(&lines);
    humno_probe_lines(output, &lines);
    for (size_t index = 0; index < lines.count; index++) {
        if (starts_with(lines.items[index], ETC_FOLDER)) {
            string_list_add(owned, lines.items[index]);
        }
    }
    string_list_sort(owned);
    string_list_free(&lines);
    free(output);
    if (status != 0) {
        humno_report_note(report, "system files: pacman -Qlq exited with %d, so no file counts as unowned", status);
    }
    return status == 0;
}

static void report_unowned(humno_context *context, humno_report *report, const string_list *owned) {
    string_list paths;
    string_list_init(&paths);
    size_t unreadable = 0;
    humno_probe_tree_walk(context->config.system_root, "etc", &paths, &unreadable);
    for (size_t index = 0; index < paths.count; index++) {
        const char *path = paths.items[index];
        if (is_owned(owned, path) || is_generated(path) || string_list_contains(&context->overlay.files_keep, path)) {
            continue;
        }
        char *thing = text_format("%s%s", FILE_PREFIX, path);
        humno_report_add(report, HUMNO_STATE_UNOWNED, thing, "no package owns it");
        free(thing);
    }
    if (unreadable > 0) {
        humno_report_note(report, "system files: %zu folder%s below /etc could not be read; run status as root to "
                                  "check them", unreadable, unreadable == 1 ? "" : "s");
    }
    string_list_free(&paths);
}

bool humno_system_files_check(humno_context *context, humno_report *report, error_list *errors) {
    (void)errors;
    if (context->config.os != HUMNO_OS_LINUX || !check_changed(context, report)) {
        return true;
    }
    string_list owned;
    string_list_init(&owned);
    if (read_owned(context, report, &owned)) {
        report_unowned(context, report, &owned);
    }
    string_list_free(&owned);
    return true;
}

bool humno_system_files_keep(humno_context *context, const humno_item *item, error_list *errors) {
    if (!starts_with(item->thing, FILE_PREFIX)) {
        error_push(errors, NULL, 0, "keep %s: not a system file", item->thing);
        return false;
    }
    string_list_add_unique(&context->overlay.files_keep, item->thing + strlen(FILE_PREFIX));
    context->overlay_changed = true;
    return true;
}

/** The first line a probe printed, or NULL when it failed or printed nothing. */
static char *probe_first_line(humno_context *context, const char *const *arguments) {
    char *output = NULL;
    int status = humno_probe_run(context, arguments, &output);
    string_list lines;
    string_list_init(&lines);
    humno_probe_lines(output, &lines);
    char *first = status == 0 && lines.count > 0 ? text_duplicate(lines.items[0]) : NULL;
    string_list_free(&lines);
    free(output);
    return first;
}

/** "<package>-<version>" of the package that owns the path, as the cache names its archive. */
static char *installed_version(humno_context *context, const char *path, char **package, error_list *errors) {
    const char *const owner_arguments[] = { "pacman", "-Qqo", path, NULL };
    *package = probe_first_line(context, owner_arguments);
    if (*package == NULL) {
        error_push(errors, NULL, 0, "drop file:%s: pacman names no package that owns it", path);
        return NULL;
    }
    const char *const version_arguments[] = { "pacman", "-Q", *package, NULL };
    char *line = probe_first_line(context, version_arguments);
    string_list words;
    string_list_init(&words);
    if (line != NULL) {
        humno_probe_words(line, &words);
    }
    char *version = words.count == 2 ? text_format("%s-%s", words.items[0], words.items[1]) : NULL;
    if (version == NULL) {
        error_push(errors, NULL, 0, "drop file:%s: pacman -Q %s printed no version", path, *package);
    }
    string_list_free(&words);
    free(line);
    return version;
}

static bool is_package_archive(const char *name, const char *prefix) {
    return starts_with(name, prefix) && strstr(name, ".pkg.tar.") != NULL && !text_ends_with(name, ".sig");
}

/** @implNote The architecture follows the version, so "<package>-<version>-" cannot match a longer version. */
static char *cached_archive(humno_context *context, const char *package_version) {
    char *cache = humno_probe_tree_on_root(context->config.system_root, PACKAGE_CACHE);
    string_list names;
    string_list_init(&names);
    error_list ignored;
    error_list_init(&ignored);
    platform_list_files(cache, &names, &ignored);
    char *prefix = text_format("%s-", package_version);
    char *archive = NULL;
    for (size_t index = 0; archive == NULL && index < names.count; index++) {
        if (is_package_archive(names.items[index], prefix)) {
            archive = path_join(cache, names.items[index]);
        }
    }
    free(prefix);
    error_list_free(&ignored);
    string_list_free(&names);
    free(cache);
    return archive;
}

static bool restore_changed(humno_context *context, const char *path, const char *description, error_list *errors) {
    char *package = NULL;
    char *package_version = installed_version(context, path, &package, errors);
    char *archive = package_version == NULL ? NULL : cached_archive(context, package_version);
    bool restored = false;
    if (package_version != NULL && archive == NULL) {
        error_push(errors, NULL, 0,
                   "drop file:%s: %s is not in the package cache %s; download it with 'pacman -Sw %s' (or "
                   "reinstall %s) and drop again",
                   path, package_version, PACKAGE_CACHE, package, package);
    } else if (archive != NULL) {
        const char *const arguments[] = { "bsdtar", "-xpf", archive, "-C", context->config.system_root, path + 1,
                                          NULL };
        restored = humno_probe_change_in_snapshot(context, description, arguments, errors);
    }
    free(archive);
    free(package_version);
    free(package);
    return restored;
}

static bool delete_unowned(humno_context *context, const char *path, const char *description, error_list *errors) {
    char *on_root = humno_probe_tree_on_root(context->config.system_root, path);
    const char *const arguments[] = { "rm", "--", on_root, NULL };
    bool deleted = humno_probe_change_in_snapshot(context, description, arguments, errors);
    free(on_root);
    return deleted;
}

bool humno_system_files_drop(humno_context *context, const humno_item *item, error_list *errors) {
    if (!starts_with(item->thing, FILE_PREFIX)) {
        error_push(errors, NULL, 0, "drop %s: not a system file", item->thing);
        return false;
    }
    const char *path = item->thing + strlen(FILE_PREFIX);
    char *description = text_format("humno-setup drop %s", item->thing);
    bool dropped = item->state == HUMNO_STATE_CHANGED ? restore_changed(context, path, description, errors)
                                                      : delete_unowned(context, path, description, errors);
    free(description);
    return dropped;
}
