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

/* What this library generates from include/plugin-hostd-protocol/surface.h, compiled against it, so the values are the
 * header's own (a consumer generates its own pages from the installed header the same way):
 *
 *   protocol-gen json          protocol/plugin-hostd.json on stdout
 *   protocol-gen regions       the name of every region, one per line
 *   protocol-gen splice FILE   FILE on stdout with every generated region replaced; a region is the lines between
 *                              "BEGIN GENERATED protocol:<name>" and "END GENERATED protocol:<name>" */

#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>

#include <plugin-hostd-protocol/surface.h>

#include "surface_names.h"

/* ---------------------------------------------------------------- json */

static void jstr(const char *s)
{
    putchar('"');
    for (; *s; s++)
    {
        if ((unsigned char)*s < 0x20)
        {
            printf("\\u%04x", (unsigned char)*s);
            continue;
        }
        if (*s == '"' || *s == '\\')
            putchar('\\');
        putchar(*s);
    }
    putchar('"');
}

/* a list written as one string, its items separated by commas, as JSON strings */
static void jlist(const char *s)
{
    char item[256];

    while (*s)
    {
        size_t n = strcspn(s, ",");

        snprintf(item, sizeof(item), "%.*s", (int)n, s);
        jstr(item);
        s += n;
        if (*s == ',')
        {
            s++;
            printf(", ");
        }
    }
}

/* ---------------------------------------------------------------- surface */

/* The surface (CSD-08): every object-like define and X table surface.h declares, and the words of host_verbs.h and
 * vocabulary.h, each by the compiler's own expansion: a name is stringified after expansion (SURFACE_TEXT), and the text,
 * which then holds only literals, is read here as a JSON value. A reader of the protocol reads this section and never
 * the headers. The names are tools/surface_names.h's, written from the headers by tools/surface-names.py. */
#define SURFACE_STR(...) #__VA_ARGS__
#define SURFACE_TEXT(...) SURFACE_STR(__VA_ARGS__)

/* the kinds of value a text holds */
enum surface_kind { SURFACE_NONE, SURFACE_STRING, SURFACE_NUMBER, SURFACE_WORD, SURFACE_LIST };

/** Moves *p past blanks.
 * PRE: p and *p are not NULL.
 * POST: **p is no blank. */
static void surface_skip(const char **p)
{
    assert(p != NULL && *p != NULL);
    while (**p == ' ' || **p == '\t' || **p == '\n')
        (*p)++;
    assert(**p != ' ' && **p != '\t' && **p != '\n');
}

/** One string literal at *p, decoded and written as a JSON string's body when `write`; 0 when *p holds none or an
 * escape this reader does not take.
 * PRE: p and *p are not NULL.
 * POST: 1 and *p past the literal, the body written; 0 and *p unchanged, nothing written. */
static int surface_string(const char **p, int write)
{
    const char *q = *p;
    char out[4096];
    size_t n = 0;

    assert(p != NULL && *p != NULL);
    if (*q != '"')
        return 0;
    for (q++; *q && *q != '"'; q++)
    {
        char c = *q;

        if (c == '\\')
        {
            q++;
            switch (*q)
            {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case '"': case '\\': case '\'': case '?': c = *q; break;
            default: return 0;
            }
        }
        if (n + 1 >= sizeof(out))
            return 0;
        out[n++] = c;
    }
    if (*q != '"')
        return 0;
    out[n] = '\0';
    if (write)
    {
        const char *r;

        for (r = out; *r; r++)
        {
            if ((unsigned char)*r < 0x20)
                printf("\\u%04x", (unsigned char)*r);
            else if (*r == '"' || *r == '\\')
                printf("\\%c", *r);
            else
                putchar(*r);
        }
    }
    *p = q + 1;
    assert(*p - q == 1);
    return 1;
}

/** An integer at *p: a decimal or 0x literal with u/l suffixes, under any parentheses and a leading - or +.
 * PRE: p and *p are not NULL.
 * POST: 1 and *v the value, *p past it; 0 and *p unchanged. */
static int surface_number(const char **p, long long *v)
{
    const char *q = *p;
    int depth = 0, neg = 0;
    char *end;

    assert(p != NULL && *p != NULL && v != NULL);
    for (;;)
    {
        surface_skip(&q);
        if (*q == '(') { depth++; q++; }
        else if (*q == '-') { neg = !neg; q++; }
        else if (*q == '+') q++;
        else break;
    }
    if (*q < '0' || *q > '9')
        return 0;
    *v = strtoll(q, &end, 0);
    while (*end == 'u' || *end == 'U' || *end == 'l' || *end == 'L')
        end++;
    for (q = end; depth > 0; depth--)
    {
        surface_skip(&q);
        if (*q != ')')
            return 0;
        q++;
    }
    if (neg)
        *v = -*v;
    *p = q;
    assert(*p != NULL);
    return 1;
}

/** What the whole text holds, written as one JSON value when `write`: adjacent string literals as one string, an integer
 * as a number, a lone identifier as its spelling (tables: a bare name), a braced list of literals as an array.
 * PRE: text is not NULL.
 * POST: the kind; SURFACE_NONE (nothing written) when the text is none of them. */
static enum surface_kind surface_value(const char *text, int write)
{
    const char *p = text;
    long long v;
    enum surface_kind kind = SURFACE_NONE;

    assert(text != NULL);
    surface_skip(&p);
    if (*p == '"')
    {
        const char *q = p;

        while (*q == '"' && surface_string(&q, 0))
            surface_skip(&q);
        if (*q)
            return SURFACE_NONE;
        if (write)
        {
            putchar('"');
            while (*p == '"' && surface_string(&p, 1))
                surface_skip(&p);
            putchar('"');
        }
        kind = SURFACE_STRING;
    }
    else if (*p == '{')
    {
        char item[4096];
        const char *q = p + 1;
        int first = 1;

        if (write)
            putchar('[');
        for (;;)
        {
            size_t n = 0;
            int depth = 0, quoted = 0;

            surface_skip(&q);
            if (*q == '}')
                break;
            int esc = 0;

            for (; *q && (quoted || depth || (*q != ',' && *q != '}')); q++)
            {
                if (quoted && esc)
                    esc = 0;
                else if (quoted && *q == '\\')
                    esc = 1;
                else if (*q == '"')
                    quoted = !quoted;
                else if (!quoted && *q == '(')
                    depth++;
                else if (!quoted && *q == ')')
                    depth--;
                if (n + 1 >= sizeof(item))
                    return SURFACE_NONE;
                item[n++] = *q;
            }
            item[n] = '\0';
            if (!*q)
                return SURFACE_NONE;
            if (write && !first)
                printf(", ");
            if (surface_value(item, 0) == SURFACE_NONE || surface_value(item, 0) == SURFACE_LIST)
                return SURFACE_NONE;
            if (write)
                surface_value(item, 1);
            first = 0;
            if (*q == ',')
                q++;
        }
        q++;
        surface_skip(&q);
        if (*q)
            return SURFACE_NONE;
        if (write)
            putchar(']');
        kind = SURFACE_LIST;
    }
    else if (surface_number(&p, &v))
    {
        surface_skip(&p);
        if (*p)
            return SURFACE_NONE;
        if (write)
            printf("%lld", v);
        kind = SURFACE_NUMBER;
    }
    else if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p == '_')
    {
        const char *q = p;

        while ((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_')
            q++;
        surface_skip(&q);
        if (*q)
            return SURFACE_NONE;
        if (write)
            printf("\"%.*s\"", (int)(q - p), p);
        kind = SURFACE_WORD;
    }
    assert(!(kind == SURFACE_NONE && write));
    return kind;
}

/* the "defines" or "library" member: each name whose expansion is a string or a number (a list too, for the library's
 * _INIT words), [name, value]; a name whose expansion is neither is listed under "not_values" with its text, so nothing
 * is left out silently */
static const char *surface_sep;
static int surface_fail;

/** One [name, value] pair of "defines" or "library", when the text is a string or a number (a list too when `lists`).
 * PRE: name and text are not NULL.
 * POST: the pair written and surface_sep the separator, or nothing written. */
static void surface_define(const char *name, const char *text, int lists)
{
    enum surface_kind kind;

    assert(name != NULL && text != NULL);
    kind = surface_value(text, 0);

    if (kind == SURFACE_STRING || kind == SURFACE_NUMBER || (lists && kind == SURFACE_LIST))
    {
        printf("%s      [", surface_sep);
        jstr(name);
        printf(", ");
        surface_value(text, 1);
        printf("]");
        surface_sep = ",\n";
    }
    assert(surface_sep != NULL);
}

/** One [name, expansion] pair of "not_values", when the text is no value surface_define writes.
 * PRE: name and text are not NULL.
 * POST: the pair written, or nothing written. */
static void surface_not_value(const char *name, const char *text, int lists)
{
    enum surface_kind kind;

    assert(name != NULL && text != NULL);
    kind = surface_value(text, 0);

    if (!(kind == SURFACE_STRING || kind == SURFACE_NUMBER || (lists && kind == SURFACE_LIST)))
    {
        printf("%s      [", surface_sep);
        jstr(name);
        printf(", ");
        jstr(text);
        printf("]");
        surface_sep = ",\n";
    }
    assert(surface_sep != NULL);
}

/** One row of a table: its arguments' text, "(a, b, ...)", split at the top-level commas, each written as a value.
 * PRE: table and text are not NULL.
 * POST: the row written; surface_fail set and the argument named on stderr when one is no value. */
static void surface_row(const char *table, const char *text)
{
    char item[4096];
    const char *q = text + 1;
    size_t len = strlen(text);
    int first = 1;

    assert(table != NULL && text != NULL);
    if (len < 2 || text[0] != '(' || text[len - 1] != ')')
    {
        fprintf(stderr, "protocol-gen: %s: a row is not (arguments): %s\n", table, text);
        surface_fail = 1;
        return;
    }
    printf("%s        [", surface_sep);
    while (q < text + len - 1)
    {
        size_t n = 0;
        int depth = 0, quoted = 0;

        int esc = 0;

        for (; q < text + len - 1 && (quoted || depth || *q != ','); q++)
        {
            if (quoted && esc)
                esc = 0;
            else if (quoted && *q == '\\')
                esc = 1;
            else if (*q == '"')
                quoted = !quoted;
            else if (!quoted && (*q == '(' || *q == '{'))
                depth++;
            else if (!quoted && (*q == ')' || *q == '}'))
                depth--;
            if (n + 1 < sizeof(item))
                item[n++] = *q;
        }
        item[n] = '\0';
        if (!first)
            printf(", ");
        if (surface_value(item, 0) == SURFACE_NONE || surface_value(item, 0) == SURFACE_LIST)
        {
            fprintf(stderr, "protocol-gen: %s: an argument is no literal and no name: %s\n", table, item);
            surface_fail = 1;
            printf("null");
        }
        else
            surface_value(item, 1);
        first = 0;
        if (*q == ',')
            q++;
    }
    printf("]");
    surface_sep = ",\n";
    assert(surface_fail == 0 || surface_fail == 1);
}

/** The surface member of the JSON.
 * PRE: none.
 * POST: the member written; 1 when a table argument read as no value (named on stderr), 0 otherwise. */
static int surface(void)
{
    surface_fail = 0;
    printf(",\n  \"surface\": {\n    \"defines\": [");
    surface_sep = "\n";
#define X(name) surface_define(#name, SURFACE_TEXT(name), 0);
    PHD_SURFACE_DEFINES(X)
#undef X
    printf("\n    ],\n    \"not_values\": [");
    surface_sep = "\n";
#define X(name) surface_not_value(#name, SURFACE_TEXT(name), 0);
    PHD_SURFACE_DEFINES(X)
#undef X
    printf("\n    ],\n    \"tables\": [");
    surface_sep = "\n";
#define SURFACE_ROW(...) surface_row(table, SURFACE_TEXT((__VA_ARGS__)));
#define X(name) \
    { \
        const char *table = #name; \
        printf("%s      [\"" #name "\", [", surface_sep); \
        surface_sep = "\n"; \
        name(SURFACE_ROW) \
        printf("\n      ]]"); \
        surface_sep = ",\n"; \
    }
    PHD_SURFACE_TABLES(X)
#undef X
#undef SURFACE_ROW
    printf("\n    ],\n    \"library\": [");
    surface_sep = "\n";
#define X(name) surface_define(#name, SURFACE_TEXT(name), 1);
    PHD_SURFACE_LIBRARY(X)
#undef X
    printf("\n    ]\n  }");
    assert(surface_fail == 0 || surface_fail == 1);
    return surface_fail;
}

/** The JSON of the declared protocol on stdout, the surface section last.
 * PRE: none.
 * POST: 0 with the whole document written; 1 when a surface table argument read as no value (named on stderr). */
static int json(void)
{
    const char *sep;
    int failed;

    printf("{\n  \"protocol\": \"plugin-hostd\",\n  \"version\": %d,\n", PLUGIN_HOSTD_PROTOCOL_VERSION);
    printf("  \"readiness\": {\"daemon_line\": ");
    jstr(PHD_READY_LINE);
    printf(", \"worker_marker\": ");
    jstr(PHD_WORKER_READY_MARKER);
    printf("},\n  \"constants\": [");
    sep = "\n";
#define X(name, value, unit, meaning) \
    printf("%s    {\"name\": \"" #name "\", \"value\": %d, \"unit\": \"" unit "\", \"meaning\": ", sep, value); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_CONSTANTS(X)
#undef X
    printf("\n  ],\n  \"pin\": {\n    \"file_separator\": ");
    jstr(PHD_PIN_FILE_SEPARATOR);
    printf(",\n    \"digest_separator\": ");
    jstr(PHD_PIN_DIGEST_SEPARATOR);
    printf(",\n    \"scheme_separator\": ");
    jstr(PHD_PIN_SCHEME_SEPARATOR);
    printf(",\n    \"path_excluded\": ");
    jstr(PHD_PIN_PATH_EXCLUDED);
    printf(",\n    \"path_escape\": ");
    jstr(PHD_PIN_PATH_ESCAPE);
    printf("\n  },\n  \"panel_file\": {\n    \"name\": ");
    jstr(PHD_PANEL_NAME_SYNTAX);
    printf(",\n    \"keys\": [");
    sep = "\n";
#define X(key, required, since, meaning) \
    printf("%s      {\"key\": ", sep); \
    jstr(key); \
    printf(", \"required\": %s, \"since\": ", (required) ? "true" : "false"); \
    jstr(since); \
    printf(", \"meaning\": "); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_PANEL_FILE_KEYS(X)
#undef X
    printf("\n    ]\n  },\n  \"lv2_workers\": [");
    jstr(PHD_LV2_WORKER_MOD_HOST);
    printf(", ");
    jstr(PHD_LV2_WORKER_CLAP_HOST);
    printf("],\n  \"placement\": {\n    \"own\": ");
    jstr(PHD_PLACE_OWN);
    printf(",\n    \"default\": ");
    jstr(PHD_PLACE_DEFAULT);
    printf(",\n    \"pool_prefix\": ");
    jstr(PHD_PLACE_POOL_PREFIX);
    printf(",\n    \"pool_sibling_separator\": ");
    jstr(PHD_POOL_SIBLING_SEPARATOR);
    printf(",\n    \"syntax\": ");
    jstr(PHD_PLACEMENT_SYNTAX);
    printf(",\n    \"pool_name\": {\"pattern\": ");
    jstr(PHD_POOL_NAME_PATTERN);
    printf(", \"class\": ");
    jstr(PHD_POOL_NAME_CLASS);
    printf(", \"min\": %d, \"max\": %d},\n    \"modes\": [", PHD_POOL_NAME_MIN, PHD_POOL_NAME_MAX);
    sep = "";
#define X(code, word, name) printf("%s", sep); jstr(word); sep = ", ";
    OMX_PLUGIN_HOSTD_PROTOCOL_PLACEMENTS(X)
#undef X
    printf("],\n    \"mode_syntax\": ");
    jstr(PHD_PLACE_MODE_SYNTAX);
    printf(",\n    \"add_to\": ");
    jstr(PHD_ADD_TO);
    printf(",\n    \"place_key\": ");
    jstr(PHD_PLACE_KEY);
    printf(",\n    \"rack_placement_key\": ");
    jstr(PHD_RACK_PLACEMENT_KEY);
    printf(",\n    \"rack_pool_prefix\": ");
    jstr(PHD_RACK_POOL_PREFIX);
    printf(",\n    \"binary_pool_prefix\": ");
    jstr(PHD_BINARY_POOL_PREFIX);
    printf(",\n    \"reasons\": [");
    sep = "";
#define X(code, word, name) printf("%s", sep); jstr(word); sep = ", ";
    OMX_PLUGIN_HOSTD_PROTOCOL_PLACEMENT_REASONS(X)
#undef X
    printf("],\n    \"reason_separator\": ");
    jstr(PHD_PLACE_REASON_SEPARATOR);
    printf(",\n    \"reason_value_separator\": ");
    jstr(PHD_PLACE_REASON_VALUE_SEPARATOR);
    printf(",\n    \"restart\": ");
    jstr(PHD_PLACE_RESTART);
    printf(",\n    \"unchanged\": ");
    jstr(PHD_PLACE_UNCHANGED);
    printf(",\n    \"rack_member_separator\": ");
    jstr(PHD_RACK_MEMBER_SEPARATOR);
    printf(",\n    \"deprecated_word\": ");
    jstr(PHD_DEPRECATED_WORD);
    printf(",\n    \"aliases\": {\"since\": ");
    jstr(PHD_PLACEMENT_ALIASES_SINCE);
    printf(", \"removed_in\": ");
    jstr(PHD_PLACEMENT_ALIASES_REMOVED_IN);
    printf(", \"rows\": [");
    sep = "\n";
#define X(id, alias, of) \
    printf("%s      {\"alias\": ", sep); \
    jstr(alias); \
    printf(", \"of\": "); \
    jstr(of); \
    printf("}"); \
    sep = ",\n";
    PHD_PLACEMENT_ALIASES(X)
#undef X
    printf("\n    ]}\n  },\n");
    printf("  \"formats\": [");
    sep = "";
#define X(id, name) printf("%s\"%s\"", sep, name); sep = ", ";
    PHD_FORMATS(X)
#undef X
    printf("],\n  \"words\": {\"all\": ");
    jstr(PHD_WORD_ALL);
    printf(", \"none\": ");
    jstr(PHD_WORD_NONE);
    printf(", \"any_format\": ");
    jstr(PHD_FORMAT_ANY);
    printf("},\n  \"worker_states\": [");
    sep = "\n";
#define X(id, name, meaning) \
    printf("%s    {\"name\": \"%s\", \"meaning\": ", sep, name); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_WORKER_STATES(X)
#undef X
    printf("\n  ],\n  \"instance_states\": [");
    sep = "\n";
#define X(id, name, meaning) \
    printf("%s    {\"name\": \"%s\", \"meaning\": ", sep, name); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_INSTANCE_STATES(X)
#undef X
    printf("\n  ],\n  \"errors\": [");
    sep = "\n";
#define X(id, resp, meaning) \
    printf("%s    {\"name\": \"" #id "\", \"macro\": \"" #resp "\", \"code\": %d, \"meaning\": ", sep, resp); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_ERRORS(X)
#undef X
    printf("\n  ],\n  \"verbs\": [");
    sep = "\n";
#define X(id, name, args, reply, meaning) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"arguments\": "); \
    jstr(args); \
    printf(", \"reply\": "); \
    jstr(reply); \
    printf(", \"meaning\": "); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_VERBS(X)
#undef X
    printf("\n  ],\n  \"instance_verbs\": [");
    sep = "\n";
#define X(id, name, args, reply, ledger, meaning) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"arguments\": "); \
    jstr(args); \
    printf(", \"reply\": "); \
    jstr(reply); \
    printf(", \"ledger\": \"%s\", \"meaning\": ", PHD_LEDGER_##ledger == PHD_LEDGER_REPLACE_KEYED ? "replace-keyed" : PHD_LEDGER_##ledger == PHD_LEDGER_REPLACE ? "replace" : "none"); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_INSTANCE_VERBS(X)
#undef X
    printf("\n  ],\n  \"host_profiles\": [");
    sep = "\n";
#define X(id, name, meaning) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"meaning\": "); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_HOST_PROFILES(X)
#undef X
    printf("\n  ],\n  \"host_verbs\": [");
    sep = "\n";
#define X(name, source, lv2, clap, console, zynthian) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"source\": "); \
    jstr(PHD_HOST_VERB_SOURCE_##source); \
    printf(", \"levels\": {\"lv2-worker\": \"%s\", \"clap-worker\": \"%s\", \"console\": \"%s\", \"zynthian\": \"%s\"}}", \
           PHD_LEVEL_##lv2, PHD_LEVEL_##clap, PHD_LEVEL_##console, PHD_LEVEL_##zynthian); \
    sep = ",\n";
    PHD_HOST_VERBS(X)
#undef X
    printf("\n  ],\n  \"track_kinds\": [");
    sep = "";
#define X(id, name) printf("%s\"%s\"", sep, name); sep = ", ";
    PHD_TRACK_KINDS(X)
#undef X
    printf("],\n  \"param_scales\": [");
    sep = "\n";
#define X(id, name, meaning) \
    printf("%s    {\"name\": \"%s\", \"meaning\": ", sep, name); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_PARAM_SCALES(X)
#undef X
    printf("\n  ],\n  \"remote_page_slots\": %d,\n  \"string_max\": %d,\n  \"events\": [", PHD_REMOTE_PAGE_SLOTS,
           PHD_STRING_MAX);
    sep = "\n";
#define X(name, fields, meaning) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"fields\": "); \
    jstr(fields); \
    printf(", \"meaning\": "); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_EVENTS(X)
#undef X
    printf("\n  ],\n  \"event_args\": [");
    sep = "\n";
#define X(name, args) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"args\": "); \
    jstr(args); \
    printf("}"); \
    sep = ",\n";
    PHD_EVENT_ARGS(X)
#undef X
    printf("\n  ],\n  \"arg_types\": [");
    sep = "\n";
#define X(id, name, pattern, rest, spelling) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"pattern\": "); \
    jstr(pattern); \
    printf(", \"rest\": %s, \"spelling\": ", (rest) ? "true" : "false"); \
    jstr(spelling); \
    printf("}"); \
    sep = ",\n";
    PHD_ARG_TYPES(X)
#undef X
    printf("\n  ],\n  \"command_forms\": [");
    sep = "\n";
#define X(verb, args) \
    printf("%s    {\"verb\": ", sep); \
    jstr(verb); \
    printf(", \"args\": "); \
    jstr(args); \
    printf("}"); \
    sep = ",\n";
    PHD_COMMAND_FORMS(X)
#undef X
    printf("\n  ],\n  \"arg_examples\": [");
    sep = "\n";
#define X(name, example) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"example\": "); \
    jstr(example); \
    printf("}"); \
    sep = ",\n";
    PHD_ARG_EXAMPLES(X)
#undef X
    printf("\n  ],\n  \"list_types\": [");
    sep = "\n";
#define X(name, item, separator, none, spelling) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"item\": "); \
    jstr(item); \
    printf(", \"separator\": "); \
    jstr(separator); \
    printf(", \"none\": "); \
    jstr(none); \
    printf(", \"spelling\": "); \
    jstr(spelling); \
    printf("}"); \
    sep = ",\n";
    PHD_LIST_TYPES(X)
#undef X
    printf("\n  ],\n  \"record_types\": [");
    sep = "\n";
#define X(name, separator, fields, spelling) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"separator\": "); \
    jstr(separator); \
    printf(", \"fields\": "); \
    jstr(fields); \
    printf(", \"spelling\": "); \
    jstr(spelling); \
    printf("}"); \
    sep = ",\n";
    PHD_RECORD_TYPES(X)
#undef X
    printf("\n  ],\n  \"reply_args\": [");
    sep = "\n";
#define X(verb, resp, args) \
    printf("%s    {\"verb\": ", sep); \
    jstr(verb); \
    printf(", \"resp\": "); \
    jstr(resp); \
    printf(", \"args\": "); \
    jstr(args); \
    printf("}"); \
    sep = ",\n";
    PHD_REPLY_ARGS(X)
#undef X
    printf("\n  ],\n  \"pin_limits\": [");
    sep = "\n";
#define X(id, meaning) \
    printf("%s    {\"name\": \"" #id "\", \"meaning\": ", sep); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_PIN_LIMITS(X)
#undef X
    printf("\n  ],\n  \"node_metadata\": [");
    sep = "\n";
#define X(id, name, args, meaning) \
    printf("%s    {\"name\": ", sep); \
    jstr(name); \
    printf(", \"key\": "); \
    jstr(PHD_NODE_METADATA_##id##_KEY); \
    printf(", \"value\": "); \
    jstr(PHD_NODE_METADATA_##id##_FORMAT); \
    printf(", \"args\": ["); \
    jlist(args); \
    printf("], \"meaning\": "); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_NODE_METADATA(X)
#undef X
    printf("\n  ],\n  \"relay\": {\n    \"worker_arguments\": ");
    jstr(PHD_WORKER_ARGUMENTS);
    printf(",\n    \"rules\": [");
    sep = "\n";
#define X(id, meaning) \
    printf("%s      {\"name\": \"" #id "\", \"meaning\": ", sep); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_RELAY(X)
#undef X
    printf("\n    ]\n  },\n  \"host_settings\": [");
    sep = "\n";
#define X(id, meaning) \
    printf("%s    {\"name\": \"" #id "\", \"meaning\": ", sep); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_HOST_SETTINGS(X)
#undef X
    printf("\n  ],\n  \"config\": [");
    sep = "\n";
#define X(key, size, def, env, meaning) \
    printf("%s    {\"key\": \"" #key "\", \"type\": \"string\", \"default\": ", sep); \
    jstr(def); \
    printf(", \"env\": "); \
    jstr(env); \
    printf(", \"meaning\": "); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_CONF_STRINGS(X)
#undef X
#define X(key, def, unit, meaning) \
    printf("%s    {\"key\": \"" #key "\", \"type\": \"int\", \"default\": %d, \"unit\": \"" unit "\", \"meaning\": ", sep, def); \
    jstr(meaning); \
    printf("}"); \
    sep = ",\n";
    PHD_CONF_INTS(X)
#undef X
    printf("\n  ]");
    failed = surface();
    printf("\n}\n");
    assert(failed == 0 || failed == 1);
    return failed;
}

/* ---------------------------------------------------------------- regions */

/* the host verb table: a row per verb, a column per profile */
static void region_host_verbs(void)
{
    printf("| verb | sent by");
#define X(id, name, meaning) printf(" | %s", name);
    PHD_HOST_PROFILES(X)
#undef X
    printf(" |\n|---|---");
#define X(id, name, meaning) printf("|---");
    PHD_HOST_PROFILES(X)
#undef X
    printf("|\n");
#define X(name, source, lv2, clap, console, zynthian) \
    printf("| `%s` | %s | %s | %s | %s | %s |\n", name, PHD_HOST_VERB_SOURCE_##source, PHD_LEVEL_##lv2, PHD_LEVEL_##clap, \
           PHD_LEVEL_##console, PHD_LEVEL_##zynthian);
    PHD_HOST_VERBS(X)
#undef X
    printf("\nThe profiles: ");
    {
        const char *sep = "";
#define X(id, name, meaning) printf("%s`%s`, %s", sep, name, meaning); sep = "; ";
        PHD_HOST_PROFILES(X)
#undef X
    }
    printf(". `%s` is answered as its grammar says; `%s` is answered, or refused with -902, and never misread; `%s` "
           "is refused on purpose, and no client of the profile may need it.\n", PHD_LEVEL_REQUIRED, PHD_LEVEL_OPTIONAL,
           PHD_LEVEL_ABSENT);
}

static const struct {
    const char *name;
    void (*emit)(void);
} REGIONS[] = {
    { "host-verbs", region_host_verbs },
};

static int splice(const char *path)
{
    char line[4096], name[64];
    FILE *file = fopen(path, "r");
    size_t n;
    int skipping = 0;

    if (!file)
    {
        perror(path);
        return 1;
    }
    while (fgets(line, sizeof(line), file))
    {
        const char *b = strstr(line, "BEGIN GENERATED protocol:"), *e = strstr(line, "END GENERATED protocol:");

        if (skipping)
        {
            if (!e)
                continue;
            skipping = 0;
        }
        else if (b)
        {
            b += strlen("BEGIN GENERATED protocol:");
            /* a name may hold '-': it ends at a space, a newline or the closing of a comment */
            for (n = 0; b[n] && b[n] != ' ' && b[n] != '\n' && n < sizeof(name) - 1; n++)
                name[n] = b[n];
            name[n] = '\0';
            for (n = 0; n < sizeof(REGIONS) / sizeof(*REGIONS); n++)
                if (!strcmp(name, REGIONS[n].name))
                    break;
            if (n == sizeof(REGIONS) / sizeof(*REGIONS))
            {
                fprintf(stderr, "%s: no generated region '%s'\n", path, name);
                return 1;
            }
            fputs(line, stdout);
            REGIONS[n].emit();
            skipping = 1;
            continue;
        }
        fputs(line, stdout);
    }
    fclose(file);
    if (skipping)
    {
        fprintf(stderr, "%s: a generated region is not closed\n", path);
        return 1;
    }
    return 0;
}

/** protocol-gen json | regions | splice FILE.
 * PRE: argv holds argc arguments.
 * POST: 0 done, 1 a failure named on stderr, 2 the usage. */
int main(int argc, char **argv)
{
    assert(argv != NULL && argc >= 1);
    if (argc == 2 && !strcmp(argv[1], "json"))
    {
        int rc = json();

        assert(rc == 0 || rc == 1);
        return rc;
    }
    if (argc == 3 && !strcmp(argv[1], "splice"))
        return splice(argv[2]);
    if (argc == 2 && !strcmp(argv[1], "regions"))
    {
        size_t n;

        for (n = 0; n < sizeof(REGIONS) / sizeof(*REGIONS); n++)
            puts(REGIONS[n].name);
        return 0;
    }
    fprintf(stderr, "usage: protocol-gen json | regions | splice FILE\n");
    return 2;
}
