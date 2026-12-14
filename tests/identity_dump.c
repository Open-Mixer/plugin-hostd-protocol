/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */
/* tests/identity_dump: the C face of the identity grammar (protocol.h phd_clap_key_*, phd_clap_address_*) asked one case
 * per line on stdin, the op and its arguments each after a unit separator (0x1f), each answered on one line: "ok" and
 * its values each after a unit separator, "none" (not a name of the grammar) or "error". tests/identity_test.py feeds
 * it clients/fixtures/codec.json's clap_* cases, the ones both clients answer, so the three faces give one answer. */
#include <stdio.h>
#include <string.h>

#include <plugin-hostd-protocol/surface.h>

/* the field separator of a case and of its answer: the unit separator, a byte no case holds (a path may hold a tab) */
#define US '\x1f'
#define FS "\x1f"

int main(void)
{
    char line[8192], out[8192];

    while (fgets(line, sizeof(line), stdin))
    {
        char *op = line, *a, *b;

        line[strcspn(line, "\n")] = '\0';
        a = strchr(op, US);
        if (!a)
            return 2;
        *a++ = '\0';
        b = strchr(a, US);
        if (b)
            *b++ = '\0';
        if (!strcmp(op, "clap_key"))
            printf(phd_clap_key_format(a, out, sizeof(out)) ? "error\n" : "ok" FS "%s\n", out);
        else if (!strcmp(op, "clap_key_id"))
        {
            const char *id = phd_clap_key_id(a);

            if (id)
                printf("ok" FS "%s\n", id);
            else
                printf("none\n");
        }
        else if (!strcmp(op, "clap_address"))
            printf(phd_clap_address_format(a, b, out, sizeof(out)) ? "error\n" : "ok" FS "%s\n", out);
        else if (!strcmp(op, "clap_address_parts"))
        {
            const char *id;

            if (phd_clap_address_parse(a, out, sizeof(out), &id))
                printf("none\n");
            else if (id)
                printf("ok" FS "%s" FS "%s\n", out, id);
            else
                printf("ok" FS "%s\n", out);
        }
        else if (!strcmp(op, "pin_key"))
        {
            /* the clients answer a string that is no address with itself */
            if (phd_clap_address_plain(a, out, sizeof(out)))
                printf("ok" FS "%s\n", a);
            else
                printf("ok" FS "%s\n", out);
        }
        else
            return 2;
        fflush(stdout);
    }
    return 0;
}
