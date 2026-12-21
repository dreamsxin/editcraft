/* Storage API tests only. The path itself needs the UTF-8 host I/O helpers. */
#include "app/project_store.h"

static bool project_store_bytes(const char *path, const char *expected, size_t len) {
    FILE *file = ec_host_open_read(path);
    if (!file) return false;
    char data[2048];
    bool ok = len < sizeof data && fread(data, 1, sizeof data, file) == len && !ferror(file) &&
              memcmp(data, expected, len) == 0;
    fclose(file);
    return ok;
}

static void test_project_store(void) {
    static const char foreign[] = "[Other Program]\r\nName=留住 = this\r\n";
    static const char project_sample[] = "[EditCraft Projects]\r\nVersion=1\r\nDescription=Sample\r\nCount=1\r\nActive=0\r\n"
                                 "[Project 0]\r\nName=First\r\nBase=\r\nShowTitle=1\r\nAutoLoad=0\r\nToolGroup=0\r\nItems=0\r\n";
    static const char saved_v1[] = "[EditCraft Projects]\nVersion=1\nDescription=Sample\nCount=1\nActive=0\n"
                                   "[Project 0]\nName=First\nBase=\nShowTitle=1\nAutoLoad=0\nToolGroup=0\nItems=0\n";
    static const char saved_v2[] = "[EditCraft Projects]\nVersion=2\nDescription=Sample\nCount=2\nActive=0\n"
                                   "[Project 0]\nName=First\nBase=\nShowTitle=1\nAutoLoad=0\nToolGroup=0\nTagCategory=\nItems=0\n"
                                   "[Project 1]\nName=Second\nBase=\nShowTitle=1\nAutoLoad=0\nToolGroup=0\n"
                                   "TagCategory=库 = C;#\nItems=1\nFile0=main.c\n";
    static const char *const invalid[] = {
        "", "[EditCraft Projects]\nVersion=2\n", "[EditCraft Projects]\nVersion=1\nDescription=\nCount=1\nActive=0\n",
        "[EditCraft Projects]\nVersion=3\nDescription=\nCount=1\nActive=0\n[Project 0]\nName=First\nBase=\n"
        "ShowTitle=1\nAutoLoad=1\nToolGroup=-1\nTagCategory=Other\nItems=0\n",
        "[EditCraft Projects]\nVersion=1\nDescription=\nCount=1\nActive=0\n[Project 0]\nName=First\nBase=\n"
        "ShowTitle=1\nAutoLoad=1\nToolGroup=-1\nTagCategory=Other\nItems=0\n",
        "[EditCraft Projects]\nVersion=2\nDescription=\nCount=1\nActive=0\n[Project 0]\nName=First\nBase=\n"
        "ShowTitle=1\nAutoLoad=1\nToolGroup=-1\nItems=0\n",
        "[EditCraft Projects]\nVersion=2\nDescription=\nCount=1\nActive=0\n[Project 0]\nName=First\nBase=\n"
        "ShowTitle=1\nAutoLoad=1\nToolGroup=-1\nTagCategory=Other\nFuture=keep\nItems=0\n",
        "[EditCraft Projects]\nVersion=1\nDescription=\nCount=1\nActive=0\n[Project 0]\nName=Same\nBase=\n"
        "ShowTitle=1\nAutoLoad=1\nToolGroup=-1\nItems=2\nFile0=dup\nDir1=dup\n",
        "[EditCraft Projects]\nVersion=1\nDescription=\nCount=1\nActive=0\n[Project 0]\nName=First\nBase=\n"
        "ShowTitle=1\nAutoLoad=1\nToolGroup=-1\nItems=0\n[Other Program]\nKey=keep\n"
    };
    static const char item[] = "src/文件 = 1.c";
    static const char folder[] = "中文 目录=二";
    static const char description[] = "  项目 = A;#B  ";
    static const char name[] = "副本 = 2";
    char path[1200], temp[1240], error[192], long_value[EC_PATH_MAX + 1];
    ec_project_book book = { 0 }, other = { 0 };
    snprintf(path, sizeof path, "%s%cproject store = 示例.ini", config, EC_SEP);
    snprintf(temp, sizeof temp, "%s.fixture", path);
    memset(long_value, 'x', sizeof long_value - 1);
    long_value[sizeof long_value - 1] = 0;
    CHECK(!ec_project_book_load(&book, path, false, error, sizeof error) && error[0]);
    CHECK(!ec_project_book_load(&book, long_value, true, NULL, 0));
    CHECK(!ec_project_book_load(&book, "bad\npath", true, NULL, 0));
    CHECK(ec_project_book_load(&book, path, true, error, sizeof error) && !error[0]);
    CHECK(!ec_host_exists(path) && book.count == 1 && book.active == 0 && !strcmp(book.path, path));
    if (book.count != 1) goto done;
    CHECK(!strcmp(book.projects[0].name, "Default") && book.projects[0].tool_group == -1);
    CHECK(!ec_project_book_add(&book, "", -1) && !ec_project_book_add(&book, "   ", -1));
    CHECK(!ec_project_book_add(&book, "default", -1) && !ec_project_book_add(&book, "bad\tname", -1));
    CHECK(!ec_project_book_add(&book, long_value, -1) && !ec_project_book_add(&book, name, 1));
    CHECK(!ec_project_item_add(&book.projects[0], "", false));
    CHECK(!ec_project_item_add(&book.projects[0], long_value, false));
    CHECK(!ec_project_item_add(&book.projects[0], "x\x7f", false));
    CHECK(!ec_project_item_add(&book.projects[0], "x\xff", false));
    CHECK(ec_project_item_add(&book.projects[0], item, false));
    CHECK(!ec_project_item_add(&book.projects[0], item, true));
    CHECK(ec_project_item_add(&book.projects[0], folder, true));
    CHECK(book.count == 1 && book.projects[0].count == 2);
    if (book.count != 1 || book.projects[0].count != 2) goto done;
    memcpy(book.description, description, sizeof description);
    memcpy(book.projects[0].base, folder, sizeof folder);
    book.projects[0].show_title = book.projects[0].auto_load = true;
    book.projects[0].tool_group = 9;
    CHECK(ec_project_book_add(&book, name, 0));
    CHECK(book.count == 2 && book.active == 0);
    if (book.count != 2 || book.projects[1].count != 2) goto done;
    CHECK(book.projects[0].items != book.projects[1].items && !strcmp(book.projects[1].name, name));
    book.projects[1].items[0].path[0] = 'S';
    CHECK(!strcmp(book.projects[0].items[0].path, item));
    book.active = 1;

    /* Another program gets there first. Neither create nor save can claim it. */
    CHECK(ec_host_publish(path, temp, foreign, sizeof foreign - 1, false));
    CHECK(!ec_project_book_save(&book, error, sizeof error) && error[0]);
    CHECK(!ec_project_book_load(&book, path, true, error, sizeof error) && error[0]);
    CHECK(book.count == 2 && book.active == 1 && project_store_bytes(path, foreign, sizeof foreign - 1));
    CHECK(ec_host_remove(path));
    CHECK(ec_project_book_save(&book, error, sizeof error) && !error[0]);
    CHECK(ec_project_book_load(&other, path, false, error, sizeof error));
    CHECK(other.count == 2 && other.active == 1 && !strcmp(other.description, description));
    if (other.count != 2) goto done;
    CHECK(!strcmp(other.projects[1].name, name) && !strcmp(other.projects[1].base, folder));
    CHECK(other.projects[1].tool_group == 9 && other.projects[1].show_title && other.projects[1].auto_load);
    CHECK(other.projects[0].count == 2 && other.projects[1].count == 2);
    if (other.projects[0].count != 2 || other.projects[1].count != 2) goto done;
    CHECK(!other.projects[0].items[0].dir && !strcmp(other.projects[0].items[0].path, item));
    CHECK(other.projects[1].items[1].dir && !strcmp(other.projects[1].items[1].path, folder));
    CHECK(other.projects[1].items[0].path[0] == 'S');

    CHECK(ec_project_book_clone(&other, &book));
    CHECK(other.projects != book.projects && other.projects[1].items != book.projects[1].items);
    other.projects[1].items[0].path[0] = 'T';
    CHECK(book.projects[1].items[0].path[0] == 'S');
    other.projects[1].tool_group = 10;
    CHECK(!ec_project_book_save(&other, error, sizeof error) && error[0]);
    other.projects[1].tool_group = 9;
    other.description[0] = '\n';
    CHECK(!ec_project_book_save(&other, error, sizeof error));
    other.description[0] = ' ';
    CHECK(ec_project_book_save(&other, error, sizeof error));
    CHECK(!ec_project_book_save(&book, error, sizeof error) && error[0]); /* same-size edit */
    CHECK(ec_project_book_save(&other, error, sizeof error));
    CHECK(ec_host_remove(path));
    CHECK(!ec_project_book_save(&other, error, sizeof error) && !ec_host_exists(path));
    CHECK(ec_host_publish(path, temp, foreign, sizeof foreign - 1, false));
    CHECK(!ec_project_book_save(&other, error, sizeof error) && project_store_bytes(path, foreign, sizeof foreign - 1));

    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        size_t len = strlen(invalid[i]);
        CHECK(ec_host_publish(path, temp, invalid[i], len, true));
        CHECK(!ec_project_book_load(&book, path, true, error, sizeof error) && error[0]);
        CHECK(book.count == 2 && book.active == 1 && !strcmp(book.description, description));
        CHECK(!ec_project_book_save(&book, error, sizeof error) && project_store_bytes(path, invalid[i], len));
    }
    CHECK(ec_host_publish(path, temp, project_sample, sizeof project_sample, true)); /* embedded NUL at EOF */
    CHECK(!ec_project_book_load(&book, path, false, error, sizeof error));
    CHECK(project_store_bytes(path, project_sample, sizeof project_sample));
    CHECK(ec_host_publish(path, temp, project_sample, sizeof project_sample - 1, true));
    CHECK(ec_project_book_load(&book, book.path, false, error, sizeof error));
    CHECK(book.count == 1 && book.projects[0].tool_group == 0 && !strcmp(book.projects[0].name, "First"));
    if (book.count != 1) goto done;
    CHECK(!book.projects[0].tag_category[0]);
    CHECK(ec_project_book_save(&book, error, sizeof error));
    CHECK(project_store_bytes(path, saved_v1, sizeof saved_v1 - 1));

    /* Only the second project keeps the association. The first still needs
     * an empty record in v2. Unknown names survive without a tags config. */
    static const char category[] = "库 = C;#";
    memcpy(book.projects[0].tag_category, category, sizeof category);
    CHECK(ec_project_book_add(&book, "Second", 0));
    if (book.count != 2) goto done;
    book.projects[0].tag_category[0] = 0;
    CHECK(!strcmp(book.projects[1].tag_category, category));
    CHECK(ec_project_item_add(&book.projects[1], "main.c", false));
    CHECK(ec_project_book_save(&book, error, sizeof error));
    CHECK(project_store_bytes(path, saved_v2, sizeof saved_v2 - 1));
    CHECK(ec_project_book_load(&other, path, false, error, sizeof error));
    CHECK(other.count == 2 && other.active == 0);
    if (other.count != 2) goto done;
    CHECK(!other.projects[0].tag_category[0] && !strcmp(other.projects[1].tag_category, category));
    CHECK(ec_project_book_save(&other, error, sizeof error));
    CHECK(project_store_bytes(path, saved_v2, sizeof saved_v2 - 1));
    memcpy(other.projects[1].tag_category, "bad\nname", sizeof "bad\nname");
    CHECK(!ec_project_book_save(&other, error, sizeof error) && error[0]);
    CHECK(project_store_bytes(path, saved_v2, sizeof saved_v2 - 1));
done:
    ec_project_book_free(&book);
    ec_project_book_free(&other);
    CHECK(!book.projects && !book.count && !other.projects && !other.count);
    if (ec_host_exists(path)) CHECK(ec_host_remove(path));
}
