/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of plugin-hostd-protocol.
 *
 * plugin-hostd-protocol is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * plugin-hostd-protocol is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with plugin-hostd-protocol.  If not, see <http://www.gnu.org/licenses/>.
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */

/** @file search_paths.h
 * @brief The declarations of search_paths.h.
 */

#ifndef PLUGIN_HOSTD_PROTOCOL_SEARCH_PATHS_H
#define PLUGIN_HOSTD_PROTOCOL_SEARCH_PATHS_H

/* Where plugins are looked for when nothing says otherwise. The lists are DECLARED once, in this package's domain
 * search-paths (contract.d/search-paths/search-paths.json, SEARCH_PATHS_LV2 and SEARCH_PATHS_CLAP, installed by
 * plugin-hostd-protocol-contract); the two defines below are generated from it by tools/search-paths.py and held to it
 * by `make check-generated`. protocol.h takes the defaults of lv2_path and clap_path from here. Every other reader
 * (plugin-qualify, omx-panel, omx-clap-core's scan, the Zynthian scripts, the console) reads the installed domain, or
 * `tools/search-paths.py --print lv2|clap` (one directory per line), and keeps no list of its own: a second list is red
 * in every one of them (the search-paths ratchets, CSD-02).
 *
 * LV2 is the user's ~/.lv2 (lilv's own), then Zynthian's own LV2_PATH (zynthian-sys, scripts/update_zynthian_sys.sh),
 * the folders of the image apart: /usr/lib/lv2, /usr/lib/<multiarch>/lv2, /usr/local/lib/lv2 and
 * /usr/local/lib/<multiarch>/lv2, in that order; then the lib64 folders of the distributions that have them. A multiarch
 * folder that does not exist on a machine is skipped by every reader, so the triplets of all the architectures Debian
 * ships a Pi on are listed instead of asking the machine for one. The folders of one image (Zynthian's plugins and
 * presets) are the site's: lv2_extra.
 *
 * CLAP is the standard search of clap/entry.h on Linux, $CLAP_PATH, then ~/.clap, then /usr/lib/clap, followed, as LV2 is,
 * by the folders distributions install plugins in: /usr/local/lib/clap (the Raspberry Pi image's), /usr/lib64/clap
 * (Fedora's) and /usr/local/lib64/clap. A first-use pin is learned only inside this path (plugin-hostd#82). */

/* BEGIN GENERATED search-paths: tools/search-paths.py, from contract.d/search-paths/search-paths.json */
/** @brief the default lv2_path: the LV2 folders, ':' separated, in the order they are searched */
#define PHD_DEFAULT_LV2_PATH \
    "~/.lv2" \
    ":/usr/lib/lv2" \
    ":/usr/lib/x86_64-linux-gnu/lv2" \
    ":/usr/lib/aarch64-linux-gnu/lv2" \
    ":/usr/lib/arm-linux-gnueabihf/lv2" \
    ":/usr/local/lib/lv2" \
    ":/usr/local/lib/x86_64-linux-gnu/lv2" \
    ":/usr/local/lib/aarch64-linux-gnu/lv2" \
    ":/usr/local/lib/arm-linux-gnueabihf/lv2" \
    ":/usr/lib64/lv2" \
    ":/usr/local/lib64/lv2"

/** @brief the default clap_path: the CLAP folders, ':' separated; a leading ~ is the home of whoever reads the list */
#define PHD_DEFAULT_CLAP_PATH \
    "~/.clap" \
    ":/usr/lib/clap" \
    ":/usr/local/lib/clap" \
    ":/usr/lib64/clap" \
    ":/usr/local/lib64/clap"
/* END GENERATED search-paths */

#endif
