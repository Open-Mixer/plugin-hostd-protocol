/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of plugin-hostd-protocol: the time a test may wait. A server that refuses its client waits for the
 * next one, and a test that runs both would wait with it for ever.
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */

#ifndef TEST_LIMIT_H
#define TEST_LIMIT_H

#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* long beside any step of a test, an emulated machine's too */
#ifndef LIMIT_SECONDS
#define LIMIT_SECONDS 120
#endif

static char g_limit_what[160];

static void limit_reached(int sig)
{
    static const char before[] = "\nFAILED   the time limit: the test still waited for ", after[] = "\n";

    (void)sig;
    if (write(STDERR_FILENO, before, sizeof(before) - 1) < 0 || write(STDERR_FILENO, g_limit_what, strlen(g_limit_what)) < 0 ||
        write(STDERR_FILENO, after, sizeof(after) - 1) < 0)
        _exit(1);
    _exit(1);
}

/* from here the test has LIMIT_SECONDS to come to its next limit or its end, else it fails and names what it waited for */
static void limit(const char *what)
{
    alarm(0);
    snprintf(g_limit_what, sizeof(g_limit_what), "%s", what);
    signal(SIGALRM, limit_reached);
    alarm(LIMIT_SECONDS);
}

#endif
