/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of plugin-hostd-protocol.
 *
 * The word of controller_set node_group=: from 1 to 63 bytes of letters, digits, '.', '-' and '_'. The limits are
 * the bytes either side of them; a pool name, which the same function judges with its own class and length, keeps
 * its 32.
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */

#include <stdio.h>
#include <string.h>

#include <plugin-hostd-protocol/surface.h>

static int g_failures;

static void expect(const char *what, int got, int want)
{
    if (!got != !want)
    {
        printf("FAIL %s: %d, wanted %d\n", what, got, want);
        g_failures++;
    }
}

static void word_of(char *out, size_t n, char c)
{
    memset(out, c, n);
    out[n] = '\0';
}

int main(void)
{
    char w[128];

    word_of(w, 63, 'a');
    expect("63 bytes", phd_node_group_valid(w), 1);
    word_of(w, 64, 'a');
    expect("64 bytes", phd_node_group_valid(w), 0);
    expect("empty", phd_node_group_valid(""), 0);
    expect("one byte", phd_node_group_valid("x"), 1);
    expect("every class character", phd_node_group_valid("Az09._-"), 1);
    expect("dsp.1", phd_node_group_valid("group.dsp.1"), 1);
    expect("a space", phd_node_group_valid("a b"), 0);
    expect("a slash", phd_node_group_valid("a/b"), 0);
    expect("an equals sign", phd_node_group_valid("a=b"), 0);
    expect("a non-ASCII byte", phd_node_group_valid("gr\xc3\xb3p"), 0);
    expect("a bad character last of 63", phd_node_group_valid("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa:"), 0);
    expect("the word none is of the class", phd_node_group_valid(PHD_WORD_NONE), 1);

    word_of(w, 32, 'p');
    expect("a pool name of 32", phd_pool_name_valid(w), 1);
    word_of(w, 33, 'p');
    expect("a pool name of 33", phd_pool_name_valid(w), 0);
    expect("a pool name has no dot", phd_pool_name_valid("a.b"), 0);

    printf(g_failures ? "%d failed\n" : "node_group: all passed\n", g_failures);
    return g_failures != 0;
}
