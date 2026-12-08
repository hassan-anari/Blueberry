/* Link smoke for the pinned third-party targets A builds (cmake/BBDeps.cmake): exact versions from the lock. */
#include "sqlite3.h"
#include "cJSON.h"
#include "miniz.h"
#include "../contract/bbf_check.h"
#include <string.h>

int main(void) {
    sqlite3 *db = NULL;
    cJSON *j;
    char *txt;
    printf("sqlite=%s cjson=%s miniz=%s\n", sqlite3_libversion(), cJSON_Version(), MZ_VERSION);
    CHECK(strcmp(sqlite3_libversion(), "3.54.1") == 0);
    CHECK(sqlite3_threadsafe() == 1);
    CHECK(sqlite3_open(":memory:", &db) == SQLITE_OK);
    CHECK(sqlite3_exec(db, "PRAGMA journal_mode=WAL; CREATE TABLE t(x); INSERT INTO t VALUES(1);", NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    CHECK(strcmp(cJSON_Version(), "1.7.18") == 0);
    j = cJSON_Parse("{\"name\":\"\xd8\xa8\xd9\x84\xd9\x88\xd8\xa8\xd8\xb1\xdb\x8c\"}");
    CHECK(j && cJSON_IsString(cJSON_GetObjectItem(j, "name")));
    txt = cJSON_PrintUnformatted(j);
    CHECK(txt != NULL);
    cJSON_free(txt);
    cJSON_Delete(j);
    CHECK(strcmp(MZ_VERSION, "11.0.2") == 0);   /* miniz release 3.0.2 reports MZ_VERSION "11.0.2" */
    return CHECK_DONE("test_deps");
}
