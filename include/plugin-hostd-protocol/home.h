/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */

/** @file home.h
 * @brief The user's home and state directory, read one way by every host on this protocol.
 *
 * A search list of search_paths.h names folders under "~", and a host keeps its records under the user's state
 * directory (PHD_DIR_USER_STATE_HOME of surface.h). Both follow $HOME and $XDG_STATE_HOME, and a host started with no
 * $HOME (a systemd unit with no User=) gives its plugins the home of its user in passwd, because a plugin with none may
 * fail (OB-Xf aborts the host, Surge XT is silent). A host reads these through this header and has no copy of its own:
 * tools/home-ratchet.py refuses one by file and line, in every host that runs it. When and where a home from passwd is
 * put in the environment, and what is said of it, is the host's.
 */
#ifndef PLUGIN_HOSTD_PROTOCOL_HOME_H
#define PLUGIN_HOSTD_PROTOCOL_HOME_H

#include <assert.h>
#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "surface.h"

/** What phd_home_passwd found. */
enum phd_home_found
{
    PHD_HOME_FOUND = 0,     ///< the user's entry names a home
    PHD_HOME_NO_ENTRY,      ///< passwd has no entry for the user
    PHD_HOME_NO_DIRECTORY,  ///< the entry names no home directory
    PHD_HOME_UNREADABLE     ///< the entry cannot be read, or its home does not fit; errno says why
};

/** @brief the caller's home: $HOME when it is set and not empty
 *
 * PRE: none.
 * POST: NULL or a non-empty string of the environment; nothing is changed.
 * @return the home, or NULL when there is none.
 */
static inline const char *phd_home(void)
{
    const char *home = getenv("HOME");

    home = home && *home ? home : NULL;
    assert(!home || *home);
    return home;
}

/** @brief the home of the running user in passwd
 *
 * PRE: out has size bytes, size > 0.
 * POST: the environment is not changed; out is a non-empty NUL-terminated path when PHD_HOME_FOUND is returned, else empty.
 * @param[out] out the home.
 * @param size the bytes out has.
 * @return PHD_HOME_FOUND, or why there is none.
 */
static inline enum phd_home_found phd_home_passwd(char *out, size_t size)
{
    enum phd_home_found found = PHD_HOME_UNREADABLE;
    struct passwd entry, *read = NULL;
    size_t room = 1024;
    char *text = NULL, *grown;
    int failed;

    assert(out && size > 0);
    out[0] = '\0';
    do
    {
        room *= 2;
        grown = realloc(text, room);
        if (grown)
            text = grown;
        failed = grown ? getpwuid_r(getuid(), &entry, text, room, &read) : ENOMEM;
    } while (failed == ERANGE && room < 1024 * 1024);
    if (failed == 0 && !read)
        found = PHD_HOME_NO_ENTRY;
    else if (failed == 0 && (!read->pw_dir || !*read->pw_dir))
        found = PHD_HOME_NO_DIRECTORY;
    else if (failed == 0 && strlen(read->pw_dir) >= size)
        failed = ENAMETOOLONG;
    else if (failed == 0)
    {
        memcpy(out, read->pw_dir, strlen(read->pw_dir) + 1);
        found = PHD_HOME_FOUND;
    }
    free(text);
    errno = failed;
    assert((found == PHD_HOME_FOUND) == (out[0] != '\0'));
    return found;
}

/** @brief one entry of a ':' separated folder list as a folder: "~" and "~/..." under $HOME, any other as written
 *
 * PRE: out has size bytes, size > 0; entry has length readable bytes, and may be NULL when length is 0.
 * POST: out is the folder, NUL-terminated, or empty when -1 is returned.
 * @param[out] out the folder.
 * @param size the bytes out has.
 * @param[in] entry the entry's first byte.
 * @param length the entry's bytes, the ':' not among them.
 * @return the folder's length; -1 when it does not fit, or for a "~" entry when there is no $HOME.
 */
static inline int phd_home_entry(char *out, size_t size, const char *entry, size_t length)
{
    const char *under = "";
    int made = -1;

    assert(out && size > 0 && (entry || length == 0));
    if (length > 0 && entry[0] == '~' && (length == 1 || entry[1] == '/'))
    {
        under = phd_home();
        entry++;
        length--;
    }
    if (under && length < size)
        made = snprintf(out, size, "%s%.*s", under, (int)length, length > 0 ? entry : "");
    if (made < 0 || (size_t)made >= size)
    {
        out[0] = '\0';
        made = -1;
    }
    assert(made < 0 ? out[0] == '\0' : out[made] == '\0');
    return made;
}

/** @brief the caller's own state directory: $XDG_STATE_HOME when it is an absolute path
 *
 * A relative one is not taken, as the XDG base directory specification says: it would follow the folder the host was
 * started in.
 *
 * PRE: none.
 * POST: NULL or an absolute path of the environment; nothing is changed.
 * @return the directory, or NULL when the user has set none.
 */
static inline const char *phd_home_state_dir(void)
{
    const char *state = getenv("XDG_STATE_HOME");

    state = state && *state == '/' ? state : NULL;
    assert(!state || *state == '/');
    return state;
}

/** @brief the path of a name in the user's state directory: phd_home_state_dir()/NAME, else $HOME/PHD_DIR_USER_STATE_HOME/NAME
 *
 * PRE: out has size bytes, size > 0; name is not NULL.
 * POST: out is an absolute path, NUL-terminated, or empty when -1 is returned.
 * @param[out] out the path.
 * @param size the bytes out has.
 * @param[in] name the file or folder under the state directory.
 * @return 0; -1 when neither variable is an absolute path, or the path does not fit.
 */
static inline int phd_home_state_path(char *out, size_t size, const char *name)
{
    const char *state = phd_home_state_dir(), *home = phd_home();
    int made = -1;

    assert(out && size > 0 && name);
    if (state)
        made = snprintf(out, size, "%s/%s", state, name);
    else if (home && *home == '/')
        made = snprintf(out, size, "%s/" PHD_DIR_USER_STATE_HOME "/%s", home, name);
    if (made < 0 || (size_t)made >= size)
    {
        out[0] = '\0';
        made = -1;
    }
    assert(made < 0 ? out[0] == '\0' : out[0] == '/');
    return made < 0 ? -1 : 0;
}

#endif
