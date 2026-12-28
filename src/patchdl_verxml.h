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

#include <stdint.h>

typedef struct {
    char compatible_version[16]; /* newest with system_ver <= fw_bin */
    char latest_version[16];
    char latest_required_fw[16]; /* "11.60" */
    char latest_required_ps4[16]; /* PS4 system software, "14.02" (#40) */
    char compatible_url[512];    /* manifest_url, else delta_url */
    char delta_url[512];         /* DP.pkg, always a PKG, never JSON */
    char compatible_title[16];
    char compatible_storage_title[16]; /* from the delta_url path */
} patchdl_verinfo_t;

/* want_cid: the game's content id, or NULL. PS5 packages of the same title
   id with another content id are an add-on's, not the game's (#31) */
int patchdl_verxml_query(const char *url, uint32_t fw_bin, const char *want_cid,
                         patchdl_verinfo_t *out);

/* a PS4 package's system_ver as a requirement compared with fw_bin: 0 if it
   runs, above fw_bin if not (PS4 and PS5 releases come in pairs, #39 #40) */
uint32_t patchdl_ps4_req(uint32_t ps4_sver, uint32_t fw_bin);
