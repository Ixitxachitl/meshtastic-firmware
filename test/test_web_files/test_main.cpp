// Unit tests for WebFiles (src/mesh/raspihttp/WebFiles.cpp), the file
// operations behind the CardputerZero's data folder page.
//
// The web server has no login, and the folder it opens also holds the TLS
// private key, the node's settings and keys, and its messages. Every operation
// takes its path from the request, so each one has to stay inside the folder
// and away from those files. Uploads arrive in slices that the page resends
// after a failure, so a slice must land at its own offset, a gap must be
// refused with the length the page can resume from, and a file being replaced
// must stay whole until its replacement is written.
//
// Regressions guarded: "..", a different letter case or a move by folder name
// reaching ssl/, prefs/, backups/ or the message stores; deleting the whole
// data folder; a delete following a symlink out of it; a move overwriting a
// file or swallowing its own folder; a resent slice being appended twice; a
// gap in a file reported as success; names that break the listing's JSON.
#include "TestUtil.h"
#include <unity.h>

#ifdef __linux__
#include "mesh/raspihttp/WebFiles.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

static fs::path base; // holds the data folder and something outside it
static fs::path data;

static void put(const fs::path &file, const std::string &text)
{
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

static std::string get(const fs::path &file)
{
    std::ostringstream text;
    text << std::ifstream(file, std::ios::binary).rdbuf();
    return text.str();
}

static WebFiles files()
{
    return WebFiles(data.string());
}

static bool contains(const std::string &text, const char *part)
{
    return text.find(part) != std::string::npos;
}

static int upload(const std::string &path, uint64_t offset, const std::string &slice)
{
    return files().writeSlice(path, offset, slice.data(), slice.size()).status;
}

void setUp(void)
{
    char name[] = "/tmp/web_files_XXXXXX";
    base = mkdtemp(name);
    data = base / "data";
    fs::create_directories(data);
}

void tearDown(void)
{
    fs::remove_all(base);
}

void test_resolve_stays_inside_the_folder()
{
    TEST_ASSERT_EQUAL_STRING(data.c_str(), files().resolve("/").c_str());
    TEST_ASSERT_EQUAL_STRING((data / "maps/osm").c_str(), files().resolve("//maps/osm/").c_str());
    TEST_ASSERT_EQUAL_STRING((data / "a..b").c_str(), files().resolve("/a..b").c_str());
    for (const char *path : {"..", "/..", "/maps/../..", "/maps/../ssl", "/./ssl", "/maps\\..\\ssl"})
        TEST_ASSERT_EQUAL_STRING_MESSAGE("", files().resolve(path).c_str(), path);
}

void test_resolve_refuses_the_nodes_own_files()
{
    for (const char *path : {"/ssl", "ssl/private_key.pem", "//ssl/private_key.pem", "/SSL", "/prefs/config.proto", "/backups",
                             "/Messages_default.msgs", "/Waypoints_default.wpts"})
        TEST_ASSERT_EQUAL_STRING_MESSAGE("", files().resolve(path).c_str(), path);
    // Only at the top level, where the node keeps them.
    TEST_ASSERT_EQUAL_STRING((data / "maps/prefs").c_str(), files().resolve("/maps/prefs").c_str());
}

void test_every_operation_refuses_the_nodes_own_files()
{
    put(data / "ssl/private_key.pem", "key");
    put(data / "mine.txt", "mine");
    TEST_ASSERT_EQUAL(400, files().list("/ssl").status);
    TEST_ASSERT_EQUAL(400, files().remove("/ssl").status);
    TEST_ASSERT_EQUAL(400, files().makeFolder("/prefs").status);
    TEST_ASSERT_EQUAL(400, files().move("/ssl/private_key.pem", "/key.txt").status);
    TEST_ASSERT_EQUAL(400, files().move("/mine.txt", "/ssl").status);
    TEST_ASSERT_EQUAL(400, upload("/ssl/private_key.pem", 0, "new"));
    TEST_ASSERT_FALSE(files().hasFileOfSize("/ssl/private_key.pem", 3));
    TEST_ASSERT_EQUAL_STRING("key", get(data / "ssl/private_key.pem").c_str());
    TEST_ASSERT_TRUE(fs::exists(data / "mine.txt"));
}

void test_move_into_the_top_level_cannot_take_a_private_name()
{
    fs::create_directories(data / "maps/prefs");
    TEST_ASSERT_EQUAL(400, files().move("/maps/prefs", "/").status);
    TEST_ASSERT_FALSE(fs::exists(data / "prefs"));
}

void test_list_hides_private_names_and_reports_the_rest()
{
    put(data / "ssl/private_key.pem", "key");
    put(data / "Messages_default.msgs", "hello");
    put(data / "MAP.BIN", "12345");
    fs::create_directories(data / "maps");
    const WebFiles::Reply reply = files().list("/");
    TEST_ASSERT_EQUAL(200, reply.status);
    TEST_ASSERT_TRUE(contains(reply.json, "{\"name\":\"MAP.BIN\",\"size\":5,\"dir\":false}"));
    TEST_ASSERT_TRUE(contains(reply.json, "{\"name\":\"maps\",\"size\":0,\"dir\":true}"));
    TEST_ASSERT_FALSE(contains(reply.json, "ssl"));
    TEST_ASSERT_FALSE(contains(reply.json, "msgs"));
}

void test_list_escapes_names()
{
    put(data / "a\"b\nc", "");
    TEST_ASSERT_TRUE(contains(files().list("/").json, "\"a\\\"b\\u000ac\""));
}

void test_list_of_a_missing_folder_is_an_error()
{
    TEST_ASSERT_EQUAL(404, files().list("/nope").status);
}

void test_remove_takes_a_whole_folder_but_never_the_root()
{
    put(data / "maps/osm/1/2/3.png", "tile");
    TEST_ASSERT_EQUAL(400, files().remove("/").status);
    TEST_ASSERT_EQUAL(400, files().remove("").status);
    TEST_ASSERT_TRUE(fs::exists(data / "maps/osm/1/2/3.png"));
    TEST_ASSERT_EQUAL(200, files().remove("/maps").status);
    TEST_ASSERT_FALSE(fs::exists(data / "maps"));
    TEST_ASSERT_EQUAL(404, files().remove("/maps").status);
}

void test_remove_of_a_symlink_leaves_its_target()
{
    put(base / "outside/keep.txt", "keep");
    fs::create_directory_symlink(base / "outside", data / "link");
    TEST_ASSERT_EQUAL(200, files().remove("/link").status);
    TEST_ASSERT_FALSE(fs::exists(fs::symlink_status(data / "link")));
    TEST_ASSERT_EQUAL_STRING("keep", get(base / "outside/keep.txt").c_str());
}

void test_make_folder_reports_one_that_exists()
{
    TEST_ASSERT_EQUAL(200, files().makeFolder("/maps").status);
    TEST_ASSERT_TRUE(fs::is_directory(data / "maps"));
    TEST_ASSERT_EQUAL(409, files().makeFolder("/maps").status);
}

void test_move_renames_and_moves_into_folders()
{
    put(data / "a.txt", "a");
    fs::create_directories(data / "folder");
    TEST_ASSERT_EQUAL(200, files().move("/a.txt", "/b.txt").status);
    TEST_ASSERT_EQUAL(200, files().move("/b.txt", "/folder").status);
    TEST_ASSERT_EQUAL_STRING("a", get(data / "folder/b.txt").c_str());
}

void test_move_never_overwrites_or_nests_into_itself()
{
    put(data / "a.txt", "a");
    put(data / "b.txt", "b");
    put(data / "folder/a.txt", "other");
    TEST_ASSERT_EQUAL(409, files().move("/a.txt", "/b.txt").status);
    TEST_ASSERT_EQUAL(409, files().move("/a.txt", "/folder").status);
    TEST_ASSERT_EQUAL(409, files().move("/folder", "/folder").status);
    TEST_ASSERT_EQUAL(400, files().move("/folder", "/folder/inner").status);
    TEST_ASSERT_EQUAL(400, files().move("/", "/folder").status);
    TEST_ASSERT_EQUAL(404, files().move("/none", "/c.txt").status);
    TEST_ASSERT_EQUAL_STRING("b", get(data / "b.txt").c_str());
    TEST_ASSERT_EQUAL_STRING("other", get(data / "folder/a.txt").c_str());
}

void test_upload_joins_slices_and_a_resent_one_lands_once()
{
    TEST_ASSERT_EQUAL(200, upload("/maps/osm/1.png", 0, "aaaa"));
    TEST_ASSERT_EQUAL(200, upload("/maps/osm/1.png", 4, "bbbb"));
    TEST_ASSERT_EQUAL(200, upload("/maps/osm/1.png", 4, "bbbb"));
    TEST_ASSERT_EQUAL_STRING("aaaabbbb", get(data / "maps/osm/1.png").c_str());
}

void test_upload_refuses_a_gap_and_says_where_to_resume()
{
    upload("/f", 0, "aaaa");
    const WebFiles::Reply reply = files().writeSlice("/f", 5, "b", 1);
    TEST_ASSERT_EQUAL(409, reply.status);
    TEST_ASSERT_TRUE(contains(reply.json, "\"have\":4}"));
    TEST_ASSERT_TRUE(contains(files().writeSlice("/none", 5, "b", 1).json, "\"have\":0}"));
    TEST_ASSERT_EQUAL_STRING("aaaa", get(data / "f").c_str());
}

void test_upload_from_the_start_replaces_the_file()
{
    upload("/f", 0, "a longer first version");
    TEST_ASSERT_EQUAL(200, upload("/f", 0, "new"));
    TEST_ASSERT_EQUAL_STRING("new", get(data / "f").c_str());
    TEST_ASSERT_EQUAL(200, upload("/f", 0, ""));
    TEST_ASSERT_EQUAL(0, fs::file_size(data / "f"));
    TEST_ASSERT_EQUAL(1, std::distance(fs::directory_iterator(data), fs::directory_iterator()));
}

void test_upload_that_cannot_be_written_keeps_the_old_file()
{
    put(data / "f", "old");
    fs::create_directories(data / "f.part~"); // stands in for a full disk: the replacement can't be written
    TEST_ASSERT_EQUAL(500, upload("/f", 0, "new"));
    TEST_ASSERT_EQUAL_STRING("old", get(data / "f").c_str());
}

void test_upload_refuses_a_folder_as_the_file()
{
    fs::create_directories(data / "maps");
    TEST_ASSERT_EQUAL(409, upload("/maps", 0, "x"));
    TEST_ASSERT_EQUAL(400, upload("/new/", 0, "x"));
    TEST_ASSERT_EQUAL(400, upload("", 0, "x"));
    TEST_ASSERT_TRUE(fs::is_directory(data / "maps"));
}

void test_skip_needs_the_same_size()
{
    put(data / "f", "1234");
    TEST_ASSERT_TRUE(files().hasFileOfSize("/f", 4));
    TEST_ASSERT_FALSE(files().hasFileOfSize("/f", 5));
    TEST_ASSERT_FALSE(files().hasFileOfSize("/none", 0));
}

void setup()
{
    initializeTestEnvironment();
    UNITY_BEGIN();
    RUN_TEST(test_resolve_stays_inside_the_folder);
    RUN_TEST(test_resolve_refuses_the_nodes_own_files);
    RUN_TEST(test_every_operation_refuses_the_nodes_own_files);
    RUN_TEST(test_move_into_the_top_level_cannot_take_a_private_name);
    RUN_TEST(test_list_hides_private_names_and_reports_the_rest);
    RUN_TEST(test_list_escapes_names);
    RUN_TEST(test_list_of_a_missing_folder_is_an_error);
    RUN_TEST(test_remove_takes_a_whole_folder_but_never_the_root);
    RUN_TEST(test_remove_of_a_symlink_leaves_its_target);
    RUN_TEST(test_make_folder_reports_one_that_exists);
    RUN_TEST(test_move_renames_and_moves_into_folders);
    RUN_TEST(test_move_never_overwrites_or_nests_into_itself);
    RUN_TEST(test_upload_joins_slices_and_a_resent_one_lands_once);
    RUN_TEST(test_upload_refuses_a_gap_and_says_where_to_resume);
    RUN_TEST(test_upload_from_the_start_replaces_the_file);
    RUN_TEST(test_upload_that_cannot_be_written_keeps_the_old_file);
    RUN_TEST(test_upload_refuses_a_folder_as_the_file);
    RUN_TEST(test_skip_needs_the_same_size);
    exit(UNITY_END());
}
#else
void setUp(void) {}
void tearDown(void) {}

void setup()
{
    initializeTestEnvironment();
    UNITY_BEGIN();
    exit(UNITY_END());
}
#endif

void loop() {}
