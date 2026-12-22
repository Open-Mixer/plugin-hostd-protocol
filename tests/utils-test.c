/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Checks that strarr_split() stays inside the string it splits, whatever it holds.
 *
 * Each string is copied into an allocation of exactly its size, so AddressSanitizer reports any byte read or
 * written outside it. Build and run with "make test-utils".
 */

#include "../src/utils.c"

#include <stdio.h>

static int g_failures;

static void check(const char *input, const char *first)
{
    size_t size = strlen(input) + 1;
    char *str = malloc(size);
    char **list;

    memcpy(str, input, size);
    list = strarr_split(str);

    if (list != NULL && strcmp(list[0], first) == 0)
    {
        printf("ok      \"%s\"\n", input);
    }
    else
    {
        printf("FAILED  \"%s\": expected first token \"%s\", got \"%s\"\n", input, first, list ? list[0] : "(null)");
        g_failures++;
    }

    free(list);
    free(str);
}

/* every token of `input`, NULL-terminated in `want`: a quoted-escaped value (\" a quote, \\ a backslash) arrives as its
 * bytes, the delimiting quotes gone and nothing else of it touched (the property verbs' values, doc/protocol.md) */
static void check_all(const char *input, const char *const *want)
{
    const size_t size = strlen(input) + 1;
    char *str = malloc(size), **list;
    uint32_t i;
    int ok;

    memcpy(str, input, size);
    list = strarr_split(str);
    ok = list != NULL;
    for (i = 0; ok && want[i]; i++)
        ok = list[i] && strcmp(list[i], want[i]) == 0;
    ok = ok && list[i] == NULL;
    if (ok)
        printf("ok      '%s'\n", input);
    else
    {
        printf("FAILED  '%s': token %u is '%s', expected '%s'\n", input, i ? i - 1 : 0, list && list[i ? i - 1 : 0] ? list[i ? i - 1 : 0] : "(null)",
               want[i ? i - 1 : 0] ? want[i ? i - 1 : 0] : "(end)");
        g_failures++;
    }
    free(list);
    free(str);
}

/* phd_word_quoted writes what strarr_split reads: the word comes back byte for byte with a word after it, the length is the
 * one it returned, and in one byte less nothing is written but the empty string */
static void check_round_trip(const char *word)
{
    const size_t need = phd_word_quoted(NULL, 0, word), size = need + 1;
    char *buf = malloc(size), *tight = malloc(need), *line = malloc(size + 6), **list;
    int ok = buf && tight && line;

    ok = ok && phd_word_quoted(buf, size, word) == need && strlen(buf) == need;
    ok = ok && phd_word_quoted(tight, need, word) == need && tight[0] == '\0';
    if (ok)
    {
        snprintf(line, size + 6, "v %s end", buf);
        list = strarr_split(line);
        ok = strarr_length(list) == 3 && !strcmp(list[1], word) && !strcmp(list[2], "end");
        free(list);
    }
    printf("%s round trip of '%s' as '%s'\n", ok ? "ok     " : "FAILED ", word, buf ? buf : "");
    g_failures += !ok;
    free(line);
    free(tight);
    free(buf);
}

/* every word of up to six of the characters the quoting turns on, silent unless one does not come back */
static void check_every_short_word(void)
{
    static const char of[] = { 'a', ' ', '"', '\\' };
    unsigned length, i, k, left, words = 0, lost = 0;

    for (length = 0; length <= 6; length++)
        for (i = 0; i < 1u << (2 * length); i++, words++)
        {
            char word[7], line[32] = "v ", **list;
            size_t end;

            for (k = 0, left = i; k < length; k++, left >>= 2)
                word[k] = of[left & 3];
            word[length] = '\0';
            end = 2 + phd_word_quoted(line + 2, sizeof(line) - 2, word);
            strcpy(line + end, " end");
            list = strarr_split(line);
            lost += strarr_length(list) != 3 || strcmp(list[1], word) != 0 || strcmp(list[2], "end") != 0;
            free(list);
        }
    printf("%s %u words of up to six of a, space, quote and backslash: %u do not come back\n", lost ? "FAILED " : "ok     ", words, lost);
    g_failures += lost != 0;
}

int main(void)
{
    /* line by line, so the results are out before a sanitizer report ends the process */
    setvbuf(stdout, NULL, _IOLBF, 0);

    check("cpu_load", "cpu_load");
    check("cpu_load   ", "cpu_load");
    check("param_get 0 gain", "param_get");
    check("", "");
    check("   ", "");
    check(" \t\r\n", "");

    {
        static const char *const set[] = { "property_set", "3", "label", "a \"b\" \\c", NULL };
        static const char *const path[] = { "property_set", "3", "gainfile", "/var/lib/omx/a file.txt", NULL };
        static const char *const empty[] = { "property_set", "3", "label", "", NULL };
        static const char *const utf8[] = { "property_set", "3", "label", "Sala gran \xc3\xa0 \xe2\x9c\x93", NULL };
        static const char *const bare[] = { "param_set", "0", "gain", "0.5", NULL };
        static const char *const lone[] = { "property_set", "3", "label", "C:\\dir", NULL };
        /* "" inside quotes stands for one ", as mod-host's tokenizer reads it, and a raw control byte is a byte: the
         * escapes are written in place, never as marker bytes a line could carry (fuzz/fuzz.h's fuzz_words) */
        static const char *const doubled[] = { "label", "x\"y", NULL };
        static const char *const run[] = { "state_save\"\"\"\"", "b", NULL };
        static const char *const raw[] = { "label", "a\x01\"b", NULL };

        check_all("property_set 3 label \"a \\\"b\\\" \\\\c\"", set);
        check_all("property_set 3 gainfile \"/var/lib/omx/a file.txt\"", path);
        check_all("property_set 3 label \"\"", empty);
        check_all("property_set 3 label \"Sala gran \xc3\xa0 \xe2\x9c\x93\"", utf8);
        check_all("param_set 0 gain 0.5", bare);
        check_all("property_set 3 label \"C:\\\\dir\"", lone);
        check_all("label \"x\"\"y\"", doubled);
        check_all("state_save\"\"\"\"\"\"\"\"\"\"b \"b\"", run);
        check_all("label \"a\x01\"\"b\"", raw);
    }

    check_round_trip("");
    check_round_trip("Kick");
    check_round_trip("two words");
    check_round_trip("back\\slash");
    check_round_trip("back slash\\");
    check_round_trip("\\\\server\\a share");
    check_round_trip("a \"quote\"");
    check_round_trip("\"");
    check_round_trip("\\");
    check_round_trip("\\\"");
    check_round_trip("\"\\");
    check_round_trip("both \\\" and \"\\ here");
    check_round_trip("tab\tline\n");
    check_round_trip("Percussi\303\263");
    check_every_short_word();

    if (g_failures)
    {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }

    printf("all checks passed\n");
    return EXIT_SUCCESS;
}
