/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Knutwurst
 *
 * PatchDL is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See the LICENSE file in the project root for details.
 * Additional terms under section 7 of the GPL apply, see the NOTICE file.
 */

#include "patchdl_verxml.h"
#include "patchdl_appdb.h"
#include "patchdl_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void
fw_bin_to_str(uint32_t bin, char *out, size_t sz) {
    /* 0x10200006 is "10.20", same as patchdl_fw */
    snprintf(out, sz, "%x.%02x",
             (bin >> 24) & 0xff,
             (bin >> 16) & 0xff);
}

static uint32_t
parse_hex(const char *s) {
    uint32_t v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        sscanf(s + 2, "%x", &v);
    else
        sscanf(s, "%u", &v);
    return v;
}

/* Which PS4 packages a PS5 can run.
 *
 * A PS4 patch names the PS4 system software it needs (system_ver, "10.50").
 * A PS5 runs it only if that PS4 system came out no later than the PS5's own
 * firmware: Sony releases PS4 and PS5 system software in pairs, the same day.
 *
 * Each row reads: from this PS5 firmware on, PS4 systems up to this one run.
 * A PS4 release that came without a PS5 one starts at the next PS5 release
 * (marked "next PS5"). Checked against #39 (PS4 9.00 runs on PS5 6.50) and #40
 * (on PS5 13.60, PS4 13.52 runs and 14.00 doesn't). Dates: archive.org
 * firmware uploads, MP1st, PlayStation LifeStyle, PSU.
 *
 * Returns 0 if the package runs, otherwise a value above fw_bin. */
#define FW(maj, min) ((0x##maj##u << 24) | (0x##min##u << 16)) /* FW(6,50) = 6.50 */

uint32_t
patchdl_ps4_req(uint32_t ps4_sver, uint32_t fw_bin) {
    static const struct { uint32_t ps5_from, ps4_max; } caps[] = {
        /* PS5 from    PS4 up to       why                                   */
        { 0,          FW(8,03)  }, /* older PS5: PS4 8.03 (Dec 2020)          */
        { FW(3,00),   FW(8,50)  }, /* same day, Apr 2021                      */
        { FW(3,20),   FW(8,52)  }, /* same day, Jul 2021                      */
        { FW(4,00),   FW(9,00)  }, /* same day, Sep 2021                      */
        { FW(4,50),   FW(9,03)  }, /* same day, Dec 2021                      */
        { FW(4,51),   FW(9,04)  }, /* PS4 Feb 2022, next PS5 Mar 2022         */
        { FW(5,00),   FW(9,50)  }, /* same day, Mar 2022                      */
        { FW(5,02),   FW(9,51)  }, /* same day, Apr 2022                      */
        { FW(5,10),   FW(9,60)  }, /* same day, May 2022                      */
        { FW(6,00),   FW(10,00) }, /* same day, Sep 2022                      */
        { FW(6,02),   FW(10,01) }, /* PS4 Sep 2022, next PS5 Oct 2022.
                                      Also covers 6.50 (Jan 2023): no PS4 then */
        { FW(7,00),   FW(10,50) }, /* same day, Mar 2023                      */
        { FW(7,60),   FW(10,70) }, /* same day, Jul 2023                      */
        { FW(7,61),   FW(10,71) }, /* same day, Aug 2023                      */
        { FW(8,00),   FW(11,00) }, /* same day, Sep 2023                      */
        { FW(8,40),   FW(11,02) }, /* same day, Dec 2023                      */
        { FW(9,00),   FW(11,50) }, /* same day, Mar 2024                      */
        { FW(9,60),   FW(11,52) }, /* PS4 Jul 17 2024, next PS5 Jul 23 2024   */
        { FW(10,00),  FW(12,00) }, /* same day, Sep 2024                      */
        { FW(11,00),  FW(12,50) }, /* same day, Mar 2025 (and 12.02, Jan 2025,
                                      had no PS5 release with it)             */
        { FW(11,60),  FW(12,52) }, /* PS4 Jul 9 2025, next PS5 Jul 15 2025    */
        { FW(12,00),  FW(13,00) }, /* same day, Sep 2025                      */
        { FW(12,02),  FW(13,02) }, /* same day, Oct 2025                      */
        { FW(12,60),  FW(13,04) }, /* same day, Jan 2026                      */
        { FW(13,00),  FW(13,50) }, /* same day, Mar 2026                      */
        { FW(13,42),  FW(13,52) }, /* PS4 Jun 16 2026, next PS5 Jul 1 2026    */
        { FW(14,00),  FW(14,00) }, /* same day, Sep 2026                      */
        { FW(14,23),  FW(14,02) }, /* PS4 Nov 4 2026, next PS5 Nov 17 2026    */
        { FW(14,40),  FW(14,04) }, /* same day, Dec 3 2026                    */
        { FW(14,42),  FW(14,05) }, /* same day, Dec 15 2026                   */
    };
    const size_t last = sizeof caps / sizeof caps[0] - 1;
    uint32_t ps4 = ps4_sver & 0xFFFF0000u, fw = fw_bin & 0xFFFF0000u;
    size_t   i = last;

    if (!fw) return 0; /* firmware unknown: no limit */

    if (fw > caps[last].ps5_from) return ps4 > fw ? ps4_sver : 0;
    while (i > 0 && fw < caps[i].ps5_from) i--;
    return ps4 > caps[i].ps4_max ? 0xFFFFFFFFu : 0;
}

/* tag_end points past the '>' */
static int
attr_val(const char *tag_start, const char *tag_end, const char *attr,
         char *out, size_t out_sz) {
    char needle[64];
    const char *p;
    size_t len;

    if ((size_t)snprintf(needle, sizeof(needle), " %s=\"", attr) >= sizeof(needle))
        return -1;

    p = tag_start;
    while (p < tag_end) {
        p = strstr(p, needle);
        if (!p || p >= tag_end) return -1;
        p += strlen(needle);
        for (len = 0; p + len < tag_end && p[len] != '"' && len < out_sz - 1; len++)
            ;
        /* no closing quote means truncated, don't hand out half a URL */
        if (p + len >= tag_end || p[len] != '"')
            return -1;
        memcpy(out, p, len);
        out[len] = '\0';
        return 0;
    }
    return -1;
}

/* zero padded ("01.041.000"), so strcmp is enough */
static int
ver_gt(const char *a, const char *b) {
    return strcmp(a, b) > 0;
}

/* first [A-Z]{4}[0-9]{5} in s, like PPSA03099 */
static void
extract_title_id(const char *s, char *out, size_t sz) {
    size_t len;
    out[0] = '\0';
    if (sz < 10 || !s) return;
    len = strlen(s);
    if (len < 9) return;
    for (size_t i = 0; i <= len - 9; i++) {
        const char *p = s + i;
        int ok = 1;
        for (int k = 0; k < 4 && ok; k++)
            if (p[k] < 'A' || p[k] > 'Z') ok = 0;
        for (int k = 4; k < 9 && ok; k++)
            if (p[k] < '0' || p[k] > '9') ok = 0;
        if (ok) {
            memcpy(out, p, 9);
            out[9] = '\0';
            return;
        }
    }
}

static void
parse_root_title_id(const char *xml, char *out, size_t sz) {
    const char *p;
    const char *tag_end;
    char nptitleid[64] = {0};

    out[0] = '\0';
    if (!xml || sz < 10) return;

    p = strstr(xml, "<title_patch");
    if (!p) return;
    tag_end = strchr(p, '>');
    if (!tag_end) return;
    tag_end++;

    if (!attr_val(p, tag_end, "nptitleid", nptitleid, sizeof(nptitleid)))
        extract_title_id(nptitleid, out, sz);
}

/* 1 if the package's URL names another content id of the same PS5 title.
   no content id in the URL, or another title id: not ours to judge */
static int
foreign_content(const char *murl, const char *durl, const char *want_cid) {
    char tid[10], got[40];
    if (!want_cid || strlen(want_cid) != 36 || strncmp(want_cid + 7, "PPS", 3))
        return 0;
    memcpy(tid, want_cid + 7, 9);
    tid[9] = '\0';
    if (patchdl_content_id_in(murl[0] ? murl : durl, tid, got, sizeof got))
        return 0;
    return strcmp(got, want_cid) != 0;
}

static void
parse_packages(const char *xml, uint32_t fw_bin, const char *want_cid,
               patchdl_verinfo_t *out) {
    const char *p = xml;
    char root_title[16] = {0};

    parse_root_title_id(xml, root_title, sizeof(root_title));

    while ((p = strstr(p, "<package "))) {
        const char *tag_end = strchr(p, '>');
        if (!tag_end) break;
        tag_end++;

        char ver[16]  = {0};
        char sver[16] = {0};
        char durl[512] = {0};
        char murl[512] = {0};

        /* PS5 has content_ver, PS4 just version */
        int is_ps4 = attr_val(p, tag_end, "content_ver", ver, sizeof(ver)) != 0;
        if (is_ps4)
            attr_val(p, tag_end, "version", ver, sizeof(ver));
        attr_val(p, tag_end, "system_ver", sver, sizeof(sver));
        attr_val(p, tag_end, "delta_url", durl, sizeof(durl));
        attr_val(p, tag_end, "manifest_url", murl, sizeof(murl));

        if (ver[0] && (sver[0] || is_ps4) &&
            !foreign_content(murl, durl, want_cid)) {
            /* A PS4 system_ver is a PS4 firmware: patchdl_ps4_req says which
               PS5 firmware runs it. No Man's Sky 07.16 (14.02) and Fallout 4
               1.46 (14.00) fail to start on 13.60 (#40). */
            uint32_t pkg_sver = parse_hex(sver);
            if (is_ps4) pkg_sver = patchdl_ps4_req(pkg_sver, fw_bin);

            if (!out->latest_version[0] || ver_gt(ver, out->latest_version)) {
                strncpy(out->latest_version, ver, sizeof(out->latest_version) - 1);
                if (is_ps4) {
                    out->latest_required_fw[0] = '\0';
                    out->latest_required_ps4[0] = '\0';
                    if (sver[0])
                        fw_bin_to_str(parse_hex(sver), out->latest_required_ps4,
                                      sizeof(out->latest_required_ps4));
                    /* the PS4 number when capped: the UI names it a PS4 system */
                    if (pkg_sver)
                        fw_bin_to_str(parse_hex(sver), out->latest_required_fw,
                                      sizeof(out->latest_required_fw));
                } else
                    fw_bin_to_str(pkg_sver, out->latest_required_fw,
                                  sizeof(out->latest_required_fw));
            }

            /* prefer manifest_url. feeding the DP.pkg from delta_url can
               pull the full patch under the storage title id instead */
            if (pkg_sver <= fw_bin) {
                if (!out->compatible_version[0] ||
                    ver_gt(ver, out->compatible_version)) {
                    strncpy(out->compatible_version, ver,
                            sizeof(out->compatible_version) - 1);
                    strncpy(out->compatible_url, murl[0] ? murl : durl,
                            sizeof(out->compatible_url) - 1);
                    if (durl[0])
                        strncpy(out->delta_url, durl, sizeof(out->delta_url) - 1);
                    extract_title_id(durl, out->compatible_storage_title,
                                     sizeof(out->compatible_storage_title));
                    if (root_title[0]) {
                        strncpy(out->compatible_title, root_title,
                                sizeof(out->compatible_title) - 1);
                    } else {
                        extract_title_id(murl, out->compatible_title,
                                         sizeof(out->compatible_title));
                        if (!out->compatible_title[0])
                            extract_title_id(durl, out->compatible_title,
                                             sizeof(out->compatible_title));
                    }
                }
            }
        }

        p = tag_end;
    }
}

int
patchdl_verxml_query(const char *url, uint32_t fw_bin, const char *want_cid,
                     patchdl_verinfo_t *out) {
    patchdl_buf_t buf;

    if (!url || !out) return -1;
    memset(out, 0, sizeof(*out));

    /* a few KB normally, cap it anyway */
    memset(&buf, 0, sizeof(buf));
    buf.max = 4 * 1024 * 1024;
    if (patchdl_http_get(url, &buf)) return -1;
    if (!buf.data || !buf.size) { free(buf.data); return -1; }

    parse_packages(buf.data, fw_bin, want_cid, out);
    free(buf.data);

    return (out->latest_version[0]) ? 0 : -1;
}
