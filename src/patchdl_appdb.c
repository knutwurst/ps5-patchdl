/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Knutwurst
 *
 * PatchDL is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See the LICENSE file in the project root for details.
 * Additional terms under section 7 of the GPL apply, see the NOTICE file.
 */

#include "patchdl_appdb.h"

#include <errno.h>
#include <fcntl.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define APP_DB_URI \
    "file:/system_data/priv/mms/app.db?immutable=1"
/* sqlite getcwd()s a relative path back into the payload's own root, so a
   rescan copies app.db out via the cwd (system root, see patchdl_scan) */
#define APP_DB_REL      "system_data/priv/mms/app.db"
#define APP_DB_SNAPSHOT "/data/patchdl/.appdb.snapshot"
#define APP_DB_URI_SNAPSHOT "file:" APP_DB_SNAPSHOT "?immutable=1"

static char g_appdb_err[64];

const char *
patchdl_appdb_error(void) {
    return g_appdb_err;
}

static int
snapshot_appdb(void) {
    char   *buf;
    ssize_t n;
    int     in, out, rc = 0;

    if ((in = open(APP_DB_REL, O_RDONLY | O_CLOEXEC)) < 0) {
        snprintf(g_appdb_err, sizeof g_appdb_err, "open app.db errno %d", errno);
        return -1;
    }
    out = open(APP_DB_SNAPSHOT, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0) {
        snprintf(g_appdb_err, sizeof g_appdb_err, "open snapshot errno %d", errno);
        close(in);
        return -1;
    }
    if (!(buf = malloc(65536))) {
        close(in);
        close(out);
        return -1;
    }
    while ((n = read(in, buf, 65536)) > 0)
        if (write(out, buf, (size_t)n) != n) {
            snprintf(g_appdb_err, sizeof g_appdb_err, "write snapshot errno %d", errno);
            rc = -1;
            break;
        }
    if (n < 0) {
        snprintf(g_appdb_err, sizeof g_appdb_err, "read app.db errno %d", errno);
        rc = -1;
    }
    free(buf);
    close(in);
    close(out);
    if (rc) unlink(APP_DB_SNAPSHOT);
    return rc;
}

#define APPDB_MAX 1024

/* where the value of key starts. AppInfoJson has two shapes:
     flat (fw 11+):          "APP_VER":"01.04"
     field_list (5.00-10.x): {"data":"01.04","key":"APP_VER",...} */
static const char *
json_find(const char *json, const char *key) {
    char        needle[64];
    const char *hit, *entry, *data;

    snprintf(needle, sizeof(needle), "\"key\":\"%s\"", key);
    hit = strstr(json, needle);
    if (hit) {
        entry = hit;
        while (entry > json && *entry != '{') entry--;
        data = strstr(entry, "\"data\"");
        return data && data < hit ? data + strlen("\"data\"") : NULL;
    }

    snprintf(needle, sizeof(needle), "\"%s\"", key);
    hit = strstr(json, needle);
    return hit ? hit + strlen(needle) : NULL;
}

/* Sony pads VERSION_FILE_URI with spaces */
static void
json_str(const char *json, const char *key, char *out, size_t out_sz) {
    const char *p = json_find(json, key);
    size_t      len;

    out[0] = '\0';
    if (!p) return;
    while (*p == ' ' || *p == '\t' || *p == ':' || *p == '\n' || *p == '\r')
        p++;
    if (*p != '"') return;
    p++;
    /* URLs come as https:\/\/..., so a bit of unescaping */
    len = 0;
    while (*p && *p != '"' && len < out_sz - 1) {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
            case 'n': out[len++] = '\n'; break;
            case 't': out[len++] = '\t'; break;
            case 'r': out[len++] = '\r'; break;
            default:  out[len++] = *p;   break;
            }
            p++;
            continue;
        }
        out[len++] = *p++;
    }
    out[len] = '\0';
    while (len > 0 && (out[len - 1] == ' ' || out[len - 1] == '\t'))
        out[--len] = '\0';
}

static int
load_db(const char *uri, patchdl_appinfo_t **out, size_t *count) {
    int           step = SQLITE_DONE;
    sqlite3      *db = NULL;
    sqlite3_stmt *stmt = NULL;
    patchdl_appinfo_t *arr;
    size_t        n = 0;

    *out = NULL;
    *count = 0;

    if (sqlite3_open_v2(uri, &db,
                        SQLITE_OPEN_READONLY | SQLITE_OPEN_URI |
                        SQLITE_OPEN_FULLMUTEX, NULL) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return -1;
    }

    if (sqlite3_prepare_v2(db,
            "SELECT titleId, titleName, contentId, AppInfoJson "
            "FROM tbl_contentinfo;", -1, &stmt, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return -1;
    }

    arr = calloc(APPDB_MAX, sizeof(*arr));
    if (!arr) {
        sqlite3_finalize(stmt);
        sqlite3_close(db);
        return -1;
    }

    while ((step = sqlite3_step(stmt)) == SQLITE_ROW && n < APPDB_MAX) {
        patchdl_appinfo_t *e = &arr[n];
        const char *tid  = (const char *)sqlite3_column_text(stmt, 0);
        const char *name = (const char *)sqlite3_column_text(stmt, 1);
        const char *cid  = (const char *)sqlite3_column_text(stmt, 2);
        const char *json = (const char *)sqlite3_column_text(stmt, 3);

        if (!tid) continue;
        strncpy(e->title_id, tid, sizeof(e->title_id) - 1);
        if (name) strncpy(e->title_name, name, sizeof(e->title_name) - 1);
        if (cid)  strncpy(e->content_id, cid, sizeof(e->content_id) - 1);
        if (json) {
            json_str(json, "CONTENT_VERSION", e->content_version,
                     sizeof(e->content_version));
            /* PS4: no CONTENT_VERSION, APP_VER includes the patch */
            if (!e->content_version[0])
                json_str(json, "APP_VER", e->content_version,
                         sizeof(e->content_version));
            json_str(json, "VERSION_FILE_URI", e->version_file_uri,
                     sizeof(e->version_file_uri));
        }
        n++;
    }
    sqlite3_finalize(stmt);
    /* read broke off (copy taken mid-write?): fail, don't drop titles */
    if (step != SQLITE_DONE && step != SQLITE_ROW) {
        free(arr);
        sqlite3_close(db);
        return -1;
    }

    /* own query, so a fw without icon0Info only loses the icons */
    if (sqlite3_prepare_v2(db,
            "SELECT titleId, contentId, icon0Info FROM tbl_contentinfo "
            "WHERE icon0Info IS NOT NULL AND icon0Info != '';",
            -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *tid  = (const char *)sqlite3_column_text(stmt, 0);
            const char *cid  = (const char *)sqlite3_column_text(stmt, 1);
            const char *icon = (const char *)sqlite3_column_text(stmt, 2);
            patchdl_appinfo_t *e;
            if (!tid || !icon) continue;
            /* each row its own icon, an add-on's isn't the game's */
            e = (patchdl_appinfo_t *)patchdl_appdb_find_cid(arr, n, tid, cid);
            if (!e || e->icon_path[0]) continue;
            strncpy(e->icon_path, icon, sizeof(e->icon_path) - 1);
            e->icon_path[strcspn(e->icon_path, "?")] = '\0';
        }
        sqlite3_finalize(stmt);
    }
    sqlite3_close(db);

    *out = arr;
    *count = n;
    return 0;
}

int
patchdl_appdb_load(patchdl_appinfo_t **out, size_t *count, int relative) {
    int rc;
    *out = NULL;
    *count = 0;
    if (!relative) return load_db(APP_DB_URI, out, count);
    if (snapshot_appdb()) return -2;
    rc = load_db(APP_DB_URI_SNAPSHOT, out, count);
    unlink(APP_DB_SNAPSHOT);
    return rc;
}

void
patchdl_appdb_free(patchdl_appinfo_t *arr) {
    free(arr);
}

const patchdl_appinfo_t *
patchdl_appdb_find(const patchdl_appinfo_t *arr, size_t count,
                   const char *title_id) {
    for (size_t i = 0; i < count; i++)
        if (!strcmp(arr[i].title_id, title_id))
            return &arr[i];
    return NULL;
}

size_t
patchdl_appdb_count(const patchdl_appinfo_t *arr, size_t count,
                    const char *title_id) {
    size_t n = 0;
    for (size_t i = 0; i < count; i++)
        if (!strcmp(arr[i].title_id, title_id)) n++;
    return n;
}

const patchdl_appinfo_t *
patchdl_appdb_find_cid(const patchdl_appinfo_t *arr, size_t count,
                       const char *title_id, const char *content_id) {
    if (content_id && content_id[0])
        for (size_t i = 0; i < count; i++)
            if (!strcmp(arr[i].title_id, title_id) &&
                !strcmp(arr[i].content_id, content_id))
                return &arr[i];
    return patchdl_appdb_find(arr, count, title_id);
}

/* "UP0101-PPSA14404_00-METALGEARSOLID03": 2 letters, 4 digits, '-', the
   title id, "_00-", 16 of [A-Z0-9] */
int
patchdl_content_id_in(const char *text, const char *title_id,
                      char *out, size_t out_sz) {
    char        key[24];
    const char *p;
    size_t      tl = title_id ? strlen(title_id) : 0;

    if (out && out_sz) out[0] = '\0';
    if (!text || tl != 9 || !out || out_sz < 37) return -1;
    snprintf(key, sizeof key, "-%s_00-", title_id);
    for (p = strstr(text, key); p; p = strstr(p + 1, key)) {
        const char *s = p - 6, *lab = p + strlen(key);
        int         ok = p - text >= 6;
        for (int k = 0; ok && k < 6; k++)
            ok = k < 2 ? (s[k] >= 'A' && s[k] <= 'Z') : (s[k] >= '0' && s[k] <= '9');
        for (int k = 0; ok && k < 16; k++)
            ok = (lab[k] >= 'A' && lab[k] <= 'Z') || (lab[k] >= '0' && lab[k] <= '9');
        if (ok && ((lab[16] >= 'A' && lab[16] <= 'Z') || (lab[16] >= '0' && lab[16] <= '9')))
            ok = 0;   /* longer than 16, not a content id */
        if (ok) {
            memcpy(out, s, 36);
            out[36] = '\0';
            return 0;
        }
    }
    return -1;
}
