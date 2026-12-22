/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The bounds of protocol.h's inline functions, under AddressSanitizer: a function given count words reads none past
 * them, and one given size bytes writes none past them (#71, #72). Each array is a heap block of exactly count words,
 * so a read past it stops the test; each buffer of size 0 is followed by a guard byte, so a write past it is seen. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <plugin-hostd-protocol/surface.h>

#define GUARD 'G'

static int g_failures;

static void check(int ok, const char *what)
{
    if (!ok)
        g_failures++;
    printf("%s %s\n", ok ? "ok" : "FAIL", what);
}

/* a heap block of exactly count words: the word after the last is not the caller's to read. For count 0 it is the end
 * of a block of one word, since malloc(0) may return NULL */
static char **g_block;

static char **words_of(const char *const *from, int count)
{
    size_t n = count > 0 ? (size_t)count : 1;

    g_block = malloc(sizeof(char *) * n);
    if (!g_block)
        abort();
    if (count == 0)
        return g_block + 1;
    memcpy(g_block, from, sizeof(char *) * n);
    return g_block;
}

/* #72: a buffer of size 0 takes no byte, not even the NUL of an empty path */
static void pin_path_size_zero(void)
{
    char out[2] = { GUARD, GUARD };
    int r;

    r = phd_pin_path_decode("", out, 0);
    check(r == -1, "phd_pin_path_decode of \"\" into size 0 is refused");
    check(out[0] == GUARD, "phd_pin_path_decode of \"\" into size 0 writes no byte");
    out[0] = GUARD;
    r = phd_pin_path_decode("a", out, 0);
    check(r == -1 && out[0] == GUARD, "phd_pin_path_decode of a path into size 0 is refused, no byte written");
    r = phd_pin_path_decode("", out, 1);
    check(r == 0 && out[0] == '\0' && out[1] == GUARD, "phd_pin_path_decode of \"\" into size 1 writes its NUL only");
    out[0] = GUARD;
    r = phd_pin_path_encode("", out, 0);
    check(r == -1 && out[0] == GUARD, "phd_pin_path_encode of \"\" into size 0 is refused, no byte written");
}

/* #71: no word is read before count covers it */
static void note_words(void)
{
    static const char *const on[] = { OMX_VERB_NOTE_ON, "3", "0", "60", "100" };
    static const char *const all_off[] = { OMX_VERB_ALL_NOTES_OFF, "3" };
    char **words;
    int count;

    words = words_of(on, 5);
    check(phd_note_valid(words, 5) == 1, "phd_note_valid takes a note_on line");
    free(g_block);
    words = words_of(all_off, 2);
    check(phd_note_valid(words, 2) == 1, "phd_note_valid takes an all_notes_off line");
    free(g_block);
    for (count = 4; count >= 0; count--)
    {
        char what[96];

        snprintf(what, sizeof(what), "phd_note_valid refuses the first %d words of a note_on line", count);
        words = words_of(on, count);
        check(phd_note_valid(words, count) == 0, what);
        free(g_block);
    }
}

/* the same two patterns in the functions beside them: each is held to its count and its size here */
static void neighbours(void)
{
    static const char *const info[] = { "track_info", "3", "Kick", "-", "bus" };
    static const char *const add[] = { "add", "clap:/x/Surge", "XT.clap#id" };
    char joined[2] = { GUARD, GUARD };
    char **words;
    unsigned next;
    int count;

    for (count = 5; count >= 0; count--)
    {
        char what[96];

        snprintf(what, sizeof(what), "phd_track_info_valid of the first %d words is %d", count, count >= 4);
        words = words_of(info, count);
        check(phd_track_info_valid(words, count) == (count >= 4), what);
        free(g_block);
    }
    for (count = 3; count >= 0; count--)
    {
        char what[96];
        const char *uri;

        snprintf(what, sizeof(what), "phd_add_uri of the first %d words joins into no size 0", count);
        words = words_of(add, count);
        uri = phd_add_uri(words, (unsigned)count, joined, 0, &next);
        check(uri == (count < 2 ? NULL : words[1]) && next == 2 && joined[0] == GUARD, what);
        free(g_block);
    }
}

/* one grammar of a name, the surface.h functions every reader of track_info calls: Unicode's class Cc (U+0000 to U+001F,
 * U+007F, U+0080 to U+009F) refused, the first code point past it and what a person writes accepted; RFC 3629 alone is
 * phd_utf8_valid, which refuses no control character and no length */
static void string_words(void)
{
    static const struct { const char *what, *text; int utf8, string; } row[] = {
        { "empty", "", 1, 1 },
        { "U+0001", "a\001b", 1, 0 },
        { "U+001F", "a\037b", 1, 0 },
        { "a space", "a b", 1, 1 },
        { "U+007E", "a~b", 1, 1 },
        { "U+007F", "a\177b", 1, 0 },
        { "U+0080", "a\302\200b", 1, 0 },
        { "U+009F", "a\302\237b", 1, 0 },
        { "U+00A0", "a\302\240b", 1, 1 },
        { "accented Latin", "Percussi\303\263 \303\240\303\247\303\261", 1, 1 },
        { "U+00DF, 9F as a tail", "Stra\303\237e", 1, 1 },
        { "U+20AC", "\342\202\254", 1, 1 },
        { "U+1F3B9", "\360\237\216\271", 1, 1 },
        { "a quote and a backslash", "a\"b\\c", 1, 1 },
        { "overlong C0 80", "\300\200", 0, 0 },
        { "overlong E0 80 80", "\340\200\200", 0, 0 },
        { "a surrogate", "\355\240\200", 0, 0 },
        { "past U+10FFFF", "\364\220\200\200", 0, 0 },
        { "a lone tail", "a\200", 0, 0 },
        { "a lead cut short", "a\303", 0, 0 },
    };
    char longest[PHD_STRING_MAX + 2];
    size_t i;

    for (i = 0; i < sizeof(row) / sizeof(row[0]); i++)
    {
        const char *words[] = { "track_info", "3", row[i].text, "-" };
        char **line = words_of(words, 4);
        char what[96];

        snprintf(what, sizeof(what), "phd_utf8_valid of %s is %d", row[i].what, row[i].utf8);
        check(!phd_utf8_valid(row[i].text) == !row[i].utf8, what);
        snprintf(what, sizeof(what), "phd_string_valid of %s is %d", row[i].what, row[i].string);
        check(!phd_string_valid(row[i].text) == !row[i].string, what);
        snprintf(what, sizeof(what), "phd_track_info_valid of a name of %s is %d", row[i].what, row[i].string);
        check(!phd_track_info_valid(line, 4) == !row[i].string, what);
        free(g_block);
    }
    memset(longest, 'n', sizeof(longest));
    longest[PHD_STRING_MAX + 1] = '\0';
    check(!phd_string_valid(longest) && phd_utf8_valid(longest), "a string of PHD_STRING_MAX + 1 bytes is UTF-8 and no string word");
    longest[PHD_STRING_MAX] = '\0';
    check(phd_string_valid(longest), "a string of PHD_STRING_MAX bytes is a string word");
}

int main(void)
{
    /* each line is out before a sanitizer stops the test */
    setvbuf(stdout, NULL, _IOLBF, 0);
    pin_path_size_zero();
    note_words();
    neighbours();
    string_words();
    printf("%s\n", g_failures ? "bounds test FAILED" : "bounds test ok");
    return g_failures ? 1 : 0;
}
