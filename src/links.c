/** @implNote opendir, lstat, realpath and symlink are POSIX, hidden by a strict -std=c17 unless asked for. */
#define _XOPEN_SOURCE 700

#include "links.h"

#include "file_tree.h"
#include "platform.h"
#include "render.h"
#include "text.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>
#endif

static bool is_dot_entry(const char *name) {
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

bool humno_links_is_link(const char *path) {
#ifdef _WIN32
    DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    struct stat information;
    return lstat(path, &information) == 0 && S_ISLNK(information.st_mode);
#endif
}

#ifdef _WIN32

static char *final_path(const char *path) {
    HANDLE handle = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    char buffer[MAX_PATH * 4];
    DWORD length = GetFinalPathNameByHandleA(handle, buffer, sizeof buffer, FILE_NAME_NORMALIZED);
    CloseHandle(handle);
    return length == 0 || length >= sizeof buffer ? NULL : text_duplicate(buffer);
}

static bool same_final_path(const char *left, const char *right) {
    return _stricmp(left, right) == 0;
}

/** The reparse buffer of a mount point (a junction), as ntifs.h has it; mingw's headers leave it out. */
typedef struct junction_header {
    DWORD tag;
    WORD data_length;
    WORD reserved;
    WORD substitute_offset;
    WORD substitute_length;
    WORD print_offset;
    WORD print_length;
} junction_header;

static WCHAR *wide(const char *text) {
    int count = MultiByteToWideChar(CP_ACP, 0, text, -1, NULL, 0);
    WCHAR *result = memory_allocate((size_t)count * sizeof *result);
    MultiByteToWideChar(CP_ACP, 0, text, -1, result, count);
    return result;
}

static char *backslashes(const char *path) {
    char *copy = text_duplicate(path);
    for (char *character = copy; *character != '\0'; character++) {
        *character = *character == '/' ? '\\' : *character;
    }
    return copy;
}

static bool write_junction(HANDLE handle, const char *target, error_list *errors) {
    char *print = backslashes(target);
    char *substitute = text_format("\\??\\%s", print);
    WCHAR *wide_substitute = wide(substitute);
    WCHAR *wide_print = wide(print);
    size_t substitute_bytes = wcslen(wide_substitute) * sizeof(WCHAR);
    size_t print_bytes = wcslen(wide_print) * sizeof(WCHAR);
    size_t path_bytes = substitute_bytes + sizeof(WCHAR) + print_bytes + sizeof(WCHAR);
    size_t total = sizeof(junction_header) + path_bytes;
    unsigned char *buffer = memory_allocate(total);
    memset(buffer, 0, total);
    junction_header *header = (junction_header *)buffer;
    header->tag = IO_REPARSE_TAG_MOUNT_POINT;
    header->data_length = (WORD)(total - 8);
    header->substitute_length = (WORD)substitute_bytes;
    header->print_offset = (WORD)(substitute_bytes + sizeof(WCHAR));
    header->print_length = (WORD)print_bytes;
    memcpy(buffer + sizeof(junction_header), wide_substitute, substitute_bytes);
    memcpy(buffer + sizeof(junction_header) + header->print_offset, wide_print, print_bytes);
    DWORD returned = 0;
    BOOL made = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer, (DWORD)total, NULL, 0, &returned, NULL);
    if (!made) {
        error_push(errors, NULL, 0, "cannot make a junction to %s: Windows error %lu", target,
                   (unsigned long)GetLastError());
    }
    free(buffer);
    free(wide_substitute);
    free(wide_print);
    free(substitute);
    free(print);
    return made;
}

static bool make_link(const char *link, const char *target, error_list *errors) {
    char *absolute = platform_absolute_path(target, errors);
    if (absolute == NULL) {
        return false;
    }
    if (!CreateDirectoryA(link, NULL)) {
        error_push(errors, link, 0, "cannot create the junction's folder: Windows error %lu",
                   (unsigned long)GetLastError());
        free(absolute);
        return false;
    }
    HANDLE handle = CreateFileA(link, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    bool made = handle != INVALID_HANDLE_VALUE && write_junction(handle, absolute, errors);
    if (handle == INVALID_HANDLE_VALUE) {
        error_push(errors, link, 0, "cannot open the junction's folder: Windows error %lu",
                   (unsigned long)GetLastError());
    } else {
        CloseHandle(handle);
    }
    if (!made) {
        RemoveDirectoryA(link);
    }
    free(absolute);
    return made;
}

static bool remove_link(const char *link) {
    return RemoveDirectoryA(link) || DeleteFileA(link);
}

static bool is_other_file_system(void) {
    DWORD error = GetLastError();
    return error == ERROR_NOT_SAME_DEVICE;
}

static bool rename_entry(const char *from, const char *to) {
    return MoveFileExA(from, to, 0) != 0;
}

#else

#include <errno.h>

static char *final_path(const char *path) {
    char *resolved = realpath(path, NULL);
    if (resolved == NULL) {
        return NULL;
    }
    char *copy = text_duplicate(resolved);
    free(resolved);
    return copy;
}

static bool same_final_path(const char *left, const char *right) {
    return strcmp(left, right) == 0;
}

static bool make_link(const char *link, const char *target, error_list *errors) {
    if (symlink(target, link) == 0) {
        return true;
    }
    error_push(errors, link, 0, "cannot link to %s: %s", target, strerror(errno));
    return false;
}

static bool remove_link(const char *link) {
    return unlink(link) == 0;
}

static bool is_other_file_system(void) {
    return errno == EXDEV;
}

static bool rename_entry(const char *from, const char *to) {
    return rename(from, to) == 0;
}

#endif

bool humno_links_leads_to(const char *link, const char *target) {
    if (!humno_links_is_link(link)) {
        return false;
    }
    char *link_final = final_path(link);
    char *target_final = final_path(target);
    bool leads = link_final != NULL && target_final != NULL && same_final_path(link_final, target_final);
    free(link_final);
    free(target_final);
    return leads;
}

bool humno_links_make(const char *link, const char *target, error_list *errors) {
    return humno_render_make_parent(link, errors) && make_link(link, target, errors);
}

bool humno_links_remove(const char *link, error_list *errors) {
    if (remove_link(link)) {
        return true;
    }
    error_push(errors, link, 0, "cannot remove the link");
    return false;
}

bool humno_links_is_empty(const char *directory) {
    DIR *handle = opendir(directory);
    if (handle == NULL) {
        return true;
    }
    bool empty = true;
    struct dirent *entry = NULL;
    while (empty && (entry = readdir(handle)) != NULL) {
        empty = is_dot_entry(entry->d_name);
    }
    closedir(handle);
    return empty;
}

static bool list_entries(const char *directory, string_list *names, error_list *errors) {
    DIR *handle = opendir(directory);
    if (handle == NULL) {
        error_push(errors, directory, 0, "cannot open the folder");
        return false;
    }
    struct dirent *entry = NULL;
    while ((entry = readdir(handle)) != NULL) {
        if (!is_dot_entry(entry->d_name)) {
            string_list_add(names, entry->d_name);
        }
    }
    closedir(handle);
    string_list_sort(names);
    return true;
}

static bool is_real_directory(const char *path) {
    return platform_is_directory(path) && !humno_links_is_link(path);
}

static bool exists(const char *path) {
    return platform_is_directory(path) || platform_is_file(path) || humno_links_is_link(path);
}

static bool find_clashes(const char *from, const char *to, error_list *errors) {
    string_list names;
    string_list_init(&names);
    bool clear = list_entries(from, &names, errors);
    for (size_t index = 0; clear && index < names.count; index++) {
        char *source = path_join(from, names.items[index]);
        char *destination = path_join(to, names.items[index]);
        if (is_real_directory(source) && is_real_directory(destination)) {
            clear = find_clashes(source, destination, errors);
        } else if (exists(destination)) {
            error_push(errors, destination, 0, "is there already, and %s would replace it", source);
            clear = false;
        }
        free(destination);
        free(source);
    }
    string_list_free(&names);
    return clear;
}

static long long size_of(const char *path) {
    struct stat information;
    return stat(path, &information) == 0 ? (long long)information.st_size : -1;
}

static bool copy_entry(const char *from, const char *to, error_list *errors);

static bool copy_directory(const char *from, const char *to, error_list *errors) {
    string_list names;
    string_list_init(&names);
    bool copied = platform_make_directory(to, errors) && list_entries(from, &names, errors);
    for (size_t index = 0; copied && index < names.count; index++) {
        char *source = path_join(from, names.items[index]);
        char *destination = path_join(to, names.items[index]);
        copied = copy_entry(source, destination, errors);
        free(destination);
        free(source);
    }
    string_list_free(&names);
    return copied;
}

static bool copy_entry(const char *from, const char *to, error_list *errors) {
    if (humno_links_is_link(from)) {
        error_push(errors, from, 0, "is a link, which is not copied to another file system: move it by hand");
        return false;
    }
    if (platform_is_directory(from)) {
        return copy_directory(from, to, errors);
    }
    if (!file_copy(from, to, errors)) {
        return false;
    }
    if (size_of(from) != size_of(to)) {
        error_push(errors, to, 0, "is not the size of %s after copying it", from);
        return false;
    }
    return true;
}

static bool move_entry(const char *from, const char *to, error_list *errors) {
    if (rename_entry(from, to)) {
        return true;
    }
    if (!is_other_file_system()) {
        error_push(errors, from, 0, "cannot move it to %s", to);
        return false;
    }
    if (!copy_entry(from, to, errors)) {
        return false;
    }
    humno_render_remove_tree(from);
    return true;
}

static bool move_into(const char *from, const char *to, error_list *errors);

static bool move_child(const char *source, const char *destination, error_list *errors) {
    if (is_real_directory(source) && is_real_directory(destination)) {
        return move_into(source, destination, errors) && rmdir(source) == 0;
    }
    return move_entry(source, destination, errors);
}

static bool move_into(const char *from, const char *to, error_list *errors) {
    string_list names;
    string_list_init(&names);
    bool moved = directory_make_all(to, errors) && list_entries(from, &names, errors);
    for (size_t index = 0; moved && index < names.count; index++) {
        char *source = path_join(from, names.items[index]);
        char *destination = path_join(to, names.items[index]);
        moved = move_child(source, destination, errors);
        free(destination);
        free(source);
    }
    string_list_free(&names);
    return moved;
}

bool humno_links_move_contents(const char *from, const char *to, error_list *errors) {
    return (!platform_is_directory(to) || find_clashes(from, to, errors)) && move_into(from, to, errors);
}

char *humno_links_move_aside(const char *path, error_list *errors) {
    char stamp[32];
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", local);
    char *aside = text_format("%s.humno-%s", path, stamp);
    if (rename_entry(path, aside)) {
        return aside;
    }
    error_push(errors, path, 0, "cannot move it aside to %s", aside);
    free(aside);
    return NULL;
}
