#include "carried.h"
#include "checks.h"
#include "context.h"
#include "fake_runner.h"
#include "file_tree.h"
#include "layout.h"
#include "links.h"
#include "platform.h"
#include "render.h"
#include "report.h"
#include "sessions.h"
#include "settings_fixture.h"
#include "text.h"
#include "utest.h"

#include <stdlib.h>
#include <string.h>

#define STORAGE_LAYOUT HUMNO_TEST_FIXTURES "/carried/drive-sync.toml"

static const char *const GAME = "portable:game/.";
static const char *const PROJECTS = "portable:claude-code/projects/";

typedef struct carried_case {
    settings_fixture fixture;
    char *drive;
    char *layout;
    command_runner runner;
    humno_context context;
    humno_report report;
    error_list errors;
    FILE *output;
    bool opened;
} carried_case;

/** The layout of the case: this device's root on the drive, the folders given, and a node with that threshold. */
static void write_layout(carried_case *test_case, const char *folders, const char *node) {
    char *text = text_format("# kept as written\n[devices.carrier]\nid = \"CARRIER\"\nroot = '%s'\njoined = true\n\n"
                             "[devices.other]\nid = \"OTHER\"\nroot = \"/data\"\n\n%s%s",
                             test_case->drive, folders, node);
    error_list errors;
    error_list_init(&errors);
    file_write_text(test_case->layout, text, &errors);
    error_list_free(&errors);
    free(text);
}

static void open_case(carried_case *test_case, const char *name, bool with_layout) {
    settings_fixture_create(&test_case->fixture, name);
    test_case->drive = path_join(test_case->fixture.root, "drive");
    test_case->layout = path_join(test_case->fixture.root, "drive-sync.toml");
    error_list_init(&test_case->errors);
    directory_make_all(test_case->drive, &test_case->errors);
    write_layout(test_case, "", "");
    test_case->runner = fake_runner_create(stderr);
    humno_report_init(&test_case->report);
    test_case->output = platform_temporary_file();
    humno_config config = settings_fixture_config(&test_case->fixture, "carrier", HUMNO_OS_LINUX);
    config.layout_path = with_layout ? text_duplicate(test_case->layout) : NULL;
    test_case->opened = humno_context_open_with(&test_case->context, config, &test_case->runner, test_case->output,
                                                &test_case->errors);
}

static void close_case(carried_case *test_case) {
    humno_report_free(&test_case->report);
    humno_context_close(&test_case->context);
    fake_runner_free(&test_case->runner);
    error_list_free(&test_case->errors);
    fclose(test_case->output);
    free(test_case->drive);
    free(test_case->layout);
    settings_fixture_free(&test_case->fixture);
}

static bool check(carried_case *test_case) {
    humno_report_free(&test_case->report);
    humno_report_init(&test_case->report);
    return humno_carried_check(&test_case->context, &test_case->report, &test_case->errors) &&
           humno_sessions_check(&test_case->context, &test_case->report, &test_case->errors);
}

static const humno_item *item_of(const carried_case *test_case, const char *thing) {
    return humno_report_find(&test_case->report, thing);
}

static bool notes_mention(const humno_report *report, const char *fragment) {
    for (size_t index = 0; index < report->notes.count; index++) {
        if (strstr(report->notes.items[index], fragment) != NULL) {
            return true;
        }
    }
    return false;
}

static bool act(carried_case *test_case, const char *thing, bool keep) {
    if (!check(test_case)) {
        return false;
    }
    const humno_item *item = item_of(test_case, thing);
    if (item == NULL) {
        return false;
    }
    bool sessions = strncmp(thing, "session:", 8) == 0;
    if (sessions) {
        return keep ? humno_sessions_keep(&test_case->context, item, &test_case->errors)
                    : humno_sessions_drop(&test_case->context, item, &test_case->errors);
    }
    return keep ? humno_carried_keep(&test_case->context, item, &test_case->errors)
                : humno_carried_drop(&test_case->context, item, &test_case->errors);
}

static char *in_drive(const carried_case *test_case, const char *relative) {
    return path_join(test_case->drive, relative);
}

static char *in_home(const carried_case *test_case, const char *relative) {
    return path_join(test_case->fixture.home, relative);
}

/** @implNote wine 10 refuses FSCTL_SET_REPARSE_POINT, so a Windows build under wine makes no junction. */
static bool links_are_made_here(void) {
    static int known = -1;
    if (known < 0) {
        char *work = path_join(HUMNO_TEST_WORK, "carried-link-probe");
        humno_render_remove_tree(work);
        char *target = path_join(work, "target");
        char *link = path_join(work, "link");
        error_list errors;
        error_list_init(&errors);
        known = directory_make_all(target, &errors) && humno_links_make(link, target, &errors) ? 1 : 0;
        error_list_free(&errors);
        humno_render_remove_tree(work);
        free(link);
        free(target);
        free(work);
    }
    return known == 1;
}

static const char *const DECLARED =
    "[folders.\"App Data/game\"]\npriority = 50\n"
    "[folders.\"App Data/game/saves\"]\npriority = 0\n"
    "[folders.\"App Data/store/library\"]\npriority = 60\n"
    "[folders.\"App Data/store/db\"]\npriority = 0\n"
    "[folders.\"App Data/claude-code/projects\"]\npriority = 80\n";

static void declare_all(carried_case *test_case, const char *node) {
    write_layout(test_case, DECLARED, node);
}

UTEST(layout, reads_the_storage_layout_in_its_real_shape) {
    humno_layout layout;
    error_list errors;
    error_list_init(&errors);
    ASSERT_TRUE(humno_layout_load(STORAGE_LAYOUT, "pc", &layout, &errors));
    ASSERT_STREQ("F:", layout.device_root);
    char *desktop = humno_layout_folder_location(&layout, "Desktop");
    char *app_data = humno_layout_folder_location(&layout, "App Data/game");
    EXPECT_STREQ("C:/Users/someone/Desktop", desktop);
    EXPECT_STREQ("F:/App Data/game", app_data);
    EXPECT_EQ(80, humno_layout_folder_priority(&layout, "Documents/GitHub"));
    EXPECT_EQ(30, humno_layout_folder_priority(&layout, "documents\\backup"));
    EXPECT_EQ(0, humno_layout_folder_priority(&layout, "sites"));
    EXPECT_EQ(-1, humno_layout_folder_priority(&layout, "App Data/game"));
    EXPECT_TRUE(layout.node == NULL);
    free(desktop);
    free(app_data);
    humno_layout_free(&layout);
    ASSERT_TRUE(humno_layout_load(STORAGE_LAYOUT, "p53", &layout, &errors));
    EXPECT_STREQ("/data", layout.device_root);
    humno_layout_free(&layout);
    ASSERT_EQ((size_t)0, errors.count);
    error_list_free(&errors);
}

UTEST(layout, appends_a_folder_table_after_what_is_there) {
    char *work = path_join(HUMNO_TEST_WORK, "layout-append");
    humno_render_remove_tree(work);
    char *path = path_join(work, "drive-sync.toml");
    error_list errors;
    error_list_init(&errors);
    directory_make_all(work, &errors);
    file_write_text(path, "# mine\n[folders.Music]\ncategory = \"synced\"", &errors);
    string_list ignore;
    string_list_init(&ignore);
    string_list_add(&ignore, "!/drive-*");
    string_list_add(&ignore, "/*");
    char *table = humno_layout_folder_text("App Data/claude-code/projects", 80, &ignore);
    ASSERT_TRUE(humno_layout_append(path, table, &errors));
    char *text = NULL;
    ASSERT_TRUE(file_read_all(path, &text, &errors));
    EXPECT_STREQ("# mine\n[folders.Music]\ncategory = \"synced\"\n\n[folders.\"App Data/claude-code/projects\"]\n"
                 "priority = 80\nignore = [\n    \"!/drive-*\",\n    \"/*\",\n]\n",
                 text);
    free(text);
    free(table);
    string_list_free(&ignore);
    error_list_free(&errors);
    free(path);
    free(work);
}

UTEST(carried, without_a_layout_status_says_so_once_and_lists_nothing) {
    carried_case test_case;
    open_case(&test_case, "carried-no-layout", false);
    ASSERT_TRUE(test_case.opened);
    ASSERT_TRUE(check(&test_case));
    EXPECT_EQ((size_t)0, test_case.report.count);
    EXPECT_TRUE(notes_mention(&test_case.report, "no layout is configured"));
    close_case(&test_case);
}

UTEST(carried, a_device_not_in_the_layout_is_noted) {
    carried_case test_case;
    open_case(&test_case, "carried-not-joined", true);
    write_layout(&test_case, "", "");
    error_list errors;
    error_list_init(&errors);
    file_write_text(test_case.layout, "[devices.other]\nroot = \"/data\"\n", &errors);
    error_list_free(&errors);
    ASSERT_TRUE(check(&test_case));
    EXPECT_EQ((size_t)0, test_case.report.count);
    EXPECT_TRUE(notes_mention(&test_case.report, "has no [devices.carrier]"));
    close_case(&test_case);
}

UTEST(carried, every_carried_path_missing_from_the_layout_is_undeclared) {
    carried_case test_case;
    open_case(&test_case, "carried-undeclared", true);
    ASSERT_TRUE(check(&test_case));
    const char *const things[] = { GAME, "backup:game/saves/", "portable:store/library/", "backup:store/db/",
                                   PROJECTS };
    for (size_t index = 0; index < COUNT_OF(things); index++) {
        const humno_item *item = item_of(&test_case, things[index]);
        ASSERT_TRUE(item != NULL);
        EXPECT_EQ(HUMNO_STATE_UNDECLARED, item->state);
    }
    EXPECT_STREQ("App Data/game at priority 50", item_of(&test_case, GAME)->detail);
    EXPECT_STREQ("App Data/store/db at priority 0", item_of(&test_case, "backup:store/db/")->detail);
    close_case(&test_case);
}

UTEST(carried, keep_declares_the_folder_with_its_carve_outs_and_drop_refuses) {
    carried_case test_case;
    open_case(&test_case, "carried-declare", true);
    ASSERT_FALSE(act(&test_case, GAME, false));
    ASSERT_TRUE(act(&test_case, GAME, true));
    ASSERT_TRUE(act(&test_case, PROJECTS, true));
    char *text = NULL;
    ASSERT_TRUE(file_read_all(test_case.layout, &text, &test_case.errors));
    EXPECT_TRUE(strstr(text, "# kept as written\n") == text);
    EXPECT_TRUE(strstr(text, "[folders.\"App Data/game\"]\npriority = 50\nignore = [\n    \"/options.txt\",\n"
                             "    \"/saves\",\n    \"/cache\",\n    \"/*/logs\",\n]\n") != NULL);
    EXPECT_TRUE(strstr(text, "[folders.\"App Data/claude-code/projects\"]\npriority = 80\nignore = [\n"
                             "    \"!/drive-*\",\n    \"/*\",\n]\n") != NULL);
    free(text);
    ASSERT_TRUE(check(&test_case));
    EXPECT_EQ(HUMNO_STATE_UNLINKED, item_of(&test_case, GAME)->state);
    close_case(&test_case);
}

UTEST(carried, keep_moves_the_machine_s_files_into_the_synced_folder_and_links_it) {
    if (!links_are_made_here()) {
        UTEST_SKIP("this system makes no links");
    }
    carried_case test_case;
    open_case(&test_case, "carried-keep", true);
    declare_all(&test_case, "");
    settings_fixture_write(test_case.fixture.home, ".game/worlds/one.dat", "world");
    settings_fixture_write(test_case.fixture.home, ".game/.hidden", "hidden");
    ASSERT_TRUE(check(&test_case));
    EXPECT_EQ(HUMNO_STATE_UNLINKED, item_of(&test_case, GAME)->state);
    EXPECT_TRUE(strstr(item_of(&test_case, GAME)->detail, "a folder of its own") != NULL);
    EXPECT_TRUE(item_of(&test_case, "backup:game/saves/") == NULL);
    ASSERT_TRUE(act(&test_case, GAME, true));
    char *live = in_home(&test_case, ".game");
    char *synced = in_drive(&test_case, "App Data/game");
    EXPECT_TRUE(humno_links_leads_to(live, synced));
    EXPECT_TRUE(settings_fixture_exists(synced, "worlds/one.dat"));
    EXPECT_TRUE(settings_fixture_exists(synced, ".hidden"));
    EXPECT_TRUE(settings_fixture_exists(live, "worlds/one.dat"));
    ASSERT_TRUE(check(&test_case));
    EXPECT_TRUE(item_of(&test_case, GAME) == NULL);
    free(synced);
    free(live);
    close_case(&test_case);
}

UTEST(carried, keep_refuses_a_file_in_both_and_moves_nothing) {
    carried_case test_case;
    open_case(&test_case, "carried-clash", true);
    declare_all(&test_case, "");
    settings_fixture_write(test_case.fixture.home, ".game/worlds/one.dat", "here");
    settings_fixture_write(test_case.fixture.home, ".game/worlds/two.dat", "here");
    settings_fixture_write(test_case.drive, "App Data/game/worlds/one.dat", "there");
    ASSERT_FALSE(act(&test_case, GAME, true));
    EXPECT_TRUE(error_list_mentions(&test_case.errors, "is there already"));
    char *live = in_home(&test_case, ".game");
    EXPECT_FALSE(humno_links_is_link(live));
    EXPECT_TRUE(settings_fixture_exists(live, "worlds/two.dat"));
    char *there = settings_fixture_read(test_case.drive, "App Data/game/worlds/one.dat");
    EXPECT_STREQ("there", there);
    free(there);
    free(live);
    close_case(&test_case);
}

UTEST(carried, drop_moves_the_machine_s_folder_aside_and_links_it) {
    if (!links_are_made_here()) {
        UTEST_SKIP("this system makes no links");
    }
    carried_case test_case;
    open_case(&test_case, "carried-drop", true);
    declare_all(&test_case, "");
    settings_fixture_write(test_case.fixture.home, ".local/share/store/library/book.txt", "mine");
    settings_fixture_write(test_case.drive, "App Data/store/library/book.txt", "shared");
    ASSERT_TRUE(act(&test_case, "portable:store/library/", false));
    char *live = in_home(&test_case, ".local/share/store/library");
    char *synced = in_drive(&test_case, "App Data/store/library");
    EXPECT_TRUE(humno_links_leads_to(live, synced));
    char *seen = settings_fixture_read(live, "book.txt");
    EXPECT_STREQ("shared", seen);
    free(seen);
    string_list names;
    string_list_init(&names);
    char *parent = in_home(&test_case, ".local/share/store");
    ASSERT_TRUE(platform_list_directories(parent, &names, &test_case.errors));
    bool aside = false;
    for (size_t index = 0; index < names.count; index++) {
        aside = aside || strncmp(names.items[index], "library.humno-", 14) == 0;
    }
    EXPECT_TRUE(aside);
    string_list_free(&names);
    free(parent);
    free(synced);
    free(live);
    close_case(&test_case);
}

UTEST(carried, apply_links_an_absent_path_and_leaves_one_with_files) {
    if (!links_are_made_here()) {
        UTEST_SKIP("this system makes no links");
    }
    carried_case test_case;
    open_case(&test_case, "carried-apply", true);
    declare_all(&test_case, "");
    settings_fixture_write(test_case.fixture.home, ".local/share/store/library/book.txt", "mine");
    ASSERT_TRUE(humno_carried_apply(&test_case.context, &test_case.errors));
    char *game = in_home(&test_case, ".game");
    char *library = in_home(&test_case, ".local/share/store/library");
    char *db = in_home(&test_case, ".local/share/store/db");
    EXPECT_TRUE(humno_links_is_link(game));
    EXPECT_TRUE(humno_links_is_link(db));
    EXPECT_FALSE(humno_links_is_link(library));
    EXPECT_TRUE(settings_fixture_exists(library, "book.txt"));
    free(db);
    free(library);
    free(game);
    close_case(&test_case);
}

UTEST(carried, a_path_below_the_node_s_threshold_is_noted_unless_pinned) {
    carried_case test_case;
    open_case(&test_case, "carried-threshold", true);
    declare_all(&test_case, "[nodes.a1b2]\nname = \"carrier\"\ndevice = \"carrier\"\nthreshold = 80\n");
    ASSERT_TRUE(check(&test_case));
    EXPECT_TRUE(notes_mention(&test_case.report, "App Data/game is at priority 50, below node a1b2's threshold 80"));
    EXPECT_FALSE(notes_mention(&test_case.report, "App Data/claude-code/projects is at"));
    EXPECT_FALSE(notes_mention(&test_case.report, "App Data/store/db is at"));
    declare_all(&test_case, "[nodes.a1b2]\nname = \"carrier\"\ndevice = \"carrier\"\nthreshold = 80\n"
                            "pins = { \"App Data/game\" = 80, \"App Data/store\" = 90 }\n");
    ASSERT_TRUE(check(&test_case));
    EXPECT_FALSE(notes_mention(&test_case.report, "App Data/game is at"));
    EXPECT_FALSE(notes_mention(&test_case.report, "App Data/store/library is at"));
    close_case(&test_case);
}

static char *root_prefix(const carried_case *test_case) {
    char *root = text_format("%s/", test_case->drive);
    for (char *character = root; *character != '\0'; character++) {
        *character = *character == '\\' ? '/' : *character;
    }
    char *prefix = humno_sessions_key(root);
    free(root);
    return prefix;
}

static bool open_sessions(carried_case *test_case, const char *name) {
    open_case(test_case, name, true);
    declare_all(test_case, "");
    return test_case->opened && humno_carried_apply(&test_case->context, &test_case->errors);
}

UTEST(sessions, keys_follow_claude_code_and_map_between_roots) {
    char *key = humno_sessions_key("F:/Documents/GitHub/forebay.merged");
    EXPECT_STREQ("F--Documents-GitHub-forebay-merged", key);
    char *shared = humno_sessions_shared_name("F--Documents-GitHub-compose", "F--");
    EXPECT_STREQ("drive-Documents-GitHub-compose", shared);
    char *linux_key = humno_sessions_device_key(shared, "-home-finn-");
    EXPECT_STREQ("-home-finn-Documents-GitHub-compose", linux_key);
    EXPECT_TRUE(humno_sessions_shared_name("C--Users-finn", "F--") == NULL);
    EXPECT_TRUE(humno_sessions_shared_name("F--x.humno-20261130-000000", "F--") == NULL);
    char long_path[260];
    memset(long_path, 'a', sizeof long_path - 1);
    long_path[sizeof long_path - 1] = '\0';
    EXPECT_TRUE(humno_sessions_key(long_path) == NULL);
    free(linux_key);
    free(shared);
    free(key);
}

UTEST(sessions, nothing_is_looked_at_before_projects_is_carried) {
    carried_case test_case;
    open_case(&test_case, "sessions-not-carried", true);
    settings_fixture_write(test_case.fixture.home, ".claude/projects/x/a.jsonl", "{}\n");
    ASSERT_TRUE(check(&test_case));
    for (size_t index = 0; index < test_case.report.count; index++) {
        EXPECT_TRUE(strncmp(test_case.report.items[index].thing, "session:", 8) != 0);
    }
    close_case(&test_case);
}

UTEST(sessions, a_project_on_the_drive_is_shared_and_aliased) {
    if (!links_are_made_here()) {
        UTEST_SKIP("this system makes no links");
    }
    carried_case test_case;
    ASSERT_TRUE(open_sessions(&test_case, "sessions-share"));
    char *prefix = root_prefix(&test_case);
    char *own = text_format("App Data/claude-code/projects/%sDocuments-GitHub-x", prefix);
    char *elsewhere = text_format("App Data/claude-code/projects/C--Users-finn");
    char *own_file = text_format("%s/a.jsonl", own);
    char *memory = text_format("%s/memory/MEMORY.md", own);
    char *elsewhere_file = text_format("%s/b.jsonl", elsewhere);
    settings_fixture_write(test_case.drive, own_file, "{}\n");
    settings_fixture_write(test_case.drive, memory, "- one\n");
    settings_fixture_write(test_case.drive, elsewhere_file, "{}\n");
    settings_fixture_write(test_case.drive, "App Data/claude-code/projects/drive-Documents-GitHub-x/memory/b.md",
                           "- two\n");
    ASSERT_TRUE(check(&test_case));
    char *thing = text_format("session:%sDocuments-GitHub-x", prefix);
    const humno_item *item = item_of(&test_case, thing);
    ASSERT_TRUE(item != NULL);
    EXPECT_EQ(HUMNO_STATE_UNSHARED, item->state);
    EXPECT_STREQ("shared as drive-Documents-GitHub-x", item->detail);
    EXPECT_EQ((size_t)1, test_case.report.count);
    ASSERT_TRUE(act(&test_case, thing, true));
    char *alias = in_drive(&test_case, own);
    char *shared = in_drive(&test_case, "App Data/claude-code/projects/drive-Documents-GitHub-x");
    EXPECT_TRUE(humno_links_leads_to(alias, shared));
    EXPECT_TRUE(settings_fixture_exists(shared, "a.jsonl"));
    EXPECT_TRUE(settings_fixture_exists(shared, "memory/MEMORY.md"));
    EXPECT_TRUE(settings_fixture_exists(shared, "memory/b.md"));
    char *through_home = text_format(".claude/projects/%sDocuments-GitHub-x/a.jsonl", prefix);
    EXPECT_TRUE(settings_fixture_exists(test_case.fixture.home, through_home));
    ASSERT_TRUE(check(&test_case));
    EXPECT_EQ((size_t)0, test_case.report.count);
    free(through_home);
    free(shared);
    free(alias);
    free(thing);
    free(elsewhere_file);
    free(memory);
    free(own_file);
    free(elsewhere);
    free(own);
    free(prefix);
    close_case(&test_case);
}

UTEST(sessions, a_shared_project_without_this_device_s_alias_is_linked_by_apply) {
    if (!links_are_made_here()) {
        UTEST_SKIP("this system makes no links");
    }
    carried_case test_case;
    ASSERT_TRUE(open_sessions(&test_case, "sessions-alias"));
    settings_fixture_write(test_case.drive, "App Data/claude-code/projects/drive-Documents-y/c.jsonl", "{}\n");
    ASSERT_TRUE(check(&test_case));
    const humno_item *item = item_of(&test_case, "session:drive-Documents-y");
    ASSERT_TRUE(item != NULL);
    EXPECT_EQ(HUMNO_STATE_UNLINKED, item->state);
    ASSERT_TRUE(humno_sessions_apply(&test_case.context, &test_case.errors));
    char *prefix = root_prefix(&test_case);
    char *alias = text_format("App Data/claude-code/projects/%sDocuments-y/c.jsonl", prefix);
    EXPECT_TRUE(settings_fixture_exists(test_case.drive, alias));
    ASSERT_TRUE(check(&test_case));
    EXPECT_EQ((size_t)0, test_case.report.count);
    free(alias);
    free(prefix);
    close_case(&test_case);
}

UTEST(sessions, drop_sets_the_device_s_folder_aside_and_a_clash_refuses_keep) {
    if (!links_are_made_here()) {
        UTEST_SKIP("this system makes no links");
    }
    carried_case test_case;
    ASSERT_TRUE(open_sessions(&test_case, "sessions-drop"));
    char *prefix = root_prefix(&test_case);
    char *own = text_format("App Data/claude-code/projects/%sz/memory/MEMORY.md", prefix);
    settings_fixture_write(test_case.drive, own, "- mine\n");
    settings_fixture_write(test_case.drive, "App Data/claude-code/projects/drive-z/memory/MEMORY.md", "- shared\n");
    char *thing = text_format("session:%sz", prefix);
    ASSERT_FALSE(act(&test_case, thing, true));
    EXPECT_TRUE(error_list_mentions(&test_case.errors, "is there already"));
    char *mine = settings_fixture_read(test_case.drive, own);
    EXPECT_STREQ("- mine\n", mine);
    free(mine);
    ASSERT_TRUE(act(&test_case, thing, false));
    char *through_alias = settings_fixture_read(test_case.drive, own);
    EXPECT_STREQ("- shared\n", through_alias);
    free(through_alias);
    ASSERT_TRUE(check(&test_case));
    EXPECT_EQ((size_t)0, test_case.report.count);
    free(thing);
    free(own);
    free(prefix);
    close_case(&test_case);
}
