/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Knutwurst
 *
 * PatchDL is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See the LICENSE file in the project root for details.
 * Additional terms under section 7 of the GPL apply, see the NOTICE file.
 */

#pragma once

#include <stddef.h>

typedef struct {
    char title_id[16];
    char title_name[128];
    char content_id[64];
    char content_version[16];
    char version_file_uri[256]; /* version.xml URL */
    char icon_path[256];        /* icon0Info without its "?ts=" suffix, or "" */
} patchdl_appinfo_t;

/* tbl_contentinfo from app.db. needs elevated authid plus the root vnode
   swap, or with relative set, the cwd at the system root */
int  patchdl_appdb_load(patchdl_appinfo_t **out, size_t *count, int relative);
/* why the last app.db copy failed, or "" */
const char *patchdl_appdb_error(void);
void patchdl_appdb_free(patchdl_appinfo_t *arr);

const patchdl_appinfo_t *patchdl_appdb_find(const patchdl_appinfo_t *arr,
                                            size_t count, const char *title_id);

/* rows with this title id. add-ons with data (a texture pack, a language
   pack) share the game's title id and get their own row (#31) */
size_t patchdl_appdb_count(const patchdl_appinfo_t *arr, size_t count,
                           const char *title_id);

/* the row with this content id, else the first row of the title id */
const patchdl_appinfo_t *patchdl_appdb_find_cid(const patchdl_appinfo_t *arr,
                                                size_t count, const char *title_id,
                                                const char *content_id);

/* first content id of title_id in text, like the piece names in app.json or
   a manifest URL ("UP0101-PPSA14404_00-METALGEARSOLID03_0.pkg"). 0 if found */
int patchdl_content_id_in(const char *text, const char *title_id,
                          char *out, size_t out_sz);
