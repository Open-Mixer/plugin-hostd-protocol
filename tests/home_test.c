/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */

/* What home.h promises (make test-home): the home, the home in passwd, a "~" entry and a state path, each with the
 * variable set, empty and unset, and at the last byte that fits. passwd is this file's own. */

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures, g_passwd_error, g_passwd_calls;
static const char *g_passwd_home;   /* NULL: the user has no entry */
static size_t g_passwd_needs;       /* the buffer the entry needs */

static int own_getpwuid_r(uid_t uid, struct passwd *entry, char *text, size_t size, struct passwd **found)
{
    static char home[64];

    (void)uid;
    (void)text;
    g_passwd_calls++;
    *found = NULL;
    if (g_passwd_error)
        return g_passwd_error;
    if (size < g_passwd_needs)
        return ERANGE;
    if (!g_passwd_home)
        return 0;
    snprintf(home, sizeof(home), "%s", g_passwd_home);
    entry->pw_dir = home;
    *found = entry;
    return 0;
}
#define getpwuid_r own_getpwuid_r

#include <plugin-hostd-protocol/home.h>

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_failures += !ok;
}

static void set(const char *home, const char *state)
{
    if (home)
        setenv("HOME", home, 1);
    else
        unsetenv("HOME");
    if (state)
        setenv("XDG_STATE_HOME", state, 1);
    else
        unsetenv("XDG_STATE_HOME");
}

/* the folder an entry gives in a buffer of size bytes, "-1" when none */
static const char *entry(const char *text, size_t length, size_t size)
{
    static char out[64];

    return phd_home_entry(out, size, text, length) < 0 ? "-1" : out;
}

static const char *state(size_t size)
{
    static char out[64];

    return phd_home_state_path(out, size, "host") ? "-1" : out;
}

static enum phd_home_found passwd(const char *home, size_t needs, int error, char *out, size_t size)
{
    g_passwd_home = home;
    g_passwd_needs = needs;
    g_passwd_error = error;
    g_passwd_calls = 0;
    return phd_home_passwd(out, size);
}

int main(void)
{
    char out[8];

    set(NULL, NULL);
    check(!phd_home() && !strcmp(entry("~/.lv2", 6, 64), "-1") && !strcmp(entry("~", 1, 64), "-1") && !strcmp(state(64), "-1"),
          "no HOME: no home, no \"~\" folder, no state path");
    set("", "");
    check(!phd_home() && !phd_home_state_dir() && !strcmp(state(64), "-1"), "an empty variable is as one not set");

    set("/h", NULL);
    check(!strcmp(entry("~/.lv2:/x", 6, 64), "/h/.lv2") && !strcmp(entry("~", 1, 64), "/h"), "a \"~\" entry is under HOME");
    check(!strcmp(entry("~u/x", 4, 64), "~u/x") && !strcmp(entry("/a/~", 4, 64), "/a/~") && !strcmp(entry(NULL, 0, 64), ""),
          "another user's \"~u\", a \"~\" further in and an empty entry are as written");
    check(!strcmp(entry("~/.lv2", 6, 8), "/h/.lv2") && !strcmp(entry("~/.lv2", 6, 7), "-1"), "a folder fits to its last byte, and is never cut");

    check(!strcmp(state(64), "/h/.local/state/host"), "the state path is under HOME");
    set("/h", "/s");
    check(!strcmp(state(8), "/s/host") && !strcmp(state(7), "-1"), "it is under XDG_STATE_HOME when that is set, and never cut");
    set("/h", "s");
    check(!phd_home_state_dir() && !strcmp(state(64), "/h/.local/state/host"), "a relative XDG_STATE_HOME is not taken");
    set("h", NULL);
    check(!strcmp(state(64), "-1"), "nor is a state path made under a relative HOME");

    check(passwd("/home/u", 0, 0, out, sizeof(out)) == PHD_HOME_FOUND && !strcmp(out, "/home/u"), "passwd's home");
    check(passwd("/home/u", 100000, 0, out, sizeof(out)) == PHD_HOME_FOUND && g_passwd_calls > 1, "a long entry is read with a larger buffer");
    check(passwd("/home/uu", 0, 0, out, sizeof(out)) == PHD_HOME_UNREADABLE && errno == ENAMETOOLONG && !*out, "a home that does not fit is not cut");
    check(passwd(NULL, 0, 0, out, sizeof(out)) == PHD_HOME_NO_ENTRY && !*out, "a user with no entry");
    check(passwd("", 0, 0, out, sizeof(out)) == PHD_HOME_NO_DIRECTORY && !*out, "an entry with no home");
    check(passwd("/home/u", 0, EIO, out, sizeof(out)) == PHD_HOME_UNREADABLE && errno == EIO && !*out, "a passwd that cannot be read says why");
    check(passwd("/home/u", (size_t)-1, 0, out, sizeof(out)) == PHD_HOME_UNREADABLE && errno == ERANGE, "an entry with no end is given up");
    return g_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
