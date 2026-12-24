/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What numbers.h promises beside the numbers themselves, which the golden transcript holds in a language with a decimal
 * point and in one with a comma: the process and the thread keep the language they had, so that a plugin's own numbers stay
 * in the user's, and nothing is allocated. tests/decimal-point.sh runs it in the language tools/comma-language.sh makes. */

#include <errno.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <plugin-hostd-protocol/numbers.h>

extern void *__libc_malloc(size_t size);

static unsigned g_mallocs;
static int g_failures;

/* the program's own malloc, which the C library calls too: every allocation is counted */
void *malloc(size_t size)
{
    g_mallocs++;
    return __libc_malloc(size);
}

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_failures += !ok;
}

/* a number read and one printed as a plugin's window does it, in the language it finds */
static int own_numbers_have_a_comma(void)
{
    char text[16];

    snprintf(text, sizeof(text), "%.2f", 0.25);
    return strtod("0,5", NULL) == 0.5 && strcmp(text, "0,25") == 0;
}

static int numbers_have_a_point(void)
{
    char text[16];

    return phd_number_read("0.5", NULL) == 0.5 && phd_number_print(text, sizeof(text), "%.2f", 0.25) == 4 &&
           strcmp(text, "0.25") == 0;
}

int main(void)
{
    char text[4], *end;
    unsigned before, i;
    locale_t mine;
    int all;

    setlocale(LC_ALL, "");
    fprintf(stderr, "decimal sign %s\n", localeconv()->decimal_point);
    check(own_numbers_have_a_comma() && numbers_have_a_point() && own_numbers_have_a_comma(),
          "the numbers have a point, and a plugin's own a comma, before them and after them");

    /* a thread with a language of its own, while the process has the "C" one */
    mine = newlocale(LC_NUMERIC_MASK, "", (locale_t)0);
    setlocale(LC_ALL, "C");
    uselocale(mine);
    check(own_numbers_have_a_comma() && numbers_have_a_point() && own_numbers_have_a_comma(),
          "a thread's own language is there again after them");
    uselocale(LC_GLOBAL_LOCALE);
    freelocale(mine);

    check(phd_number_read("0.5 rest", &end) == 0.5 && strcmp(end, " rest") == 0, "a number ends where its text goes on");
    check(phd_number_read("word", &end) == 0.0 && strcmp(end, "word") == 0, "a text that begins with no number is 0 and ends where it begins");
    errno = 0;
    check(phd_number_read("0.5", NULL) == 0.5 && errno == 0 && phd_number_read("1e999", &end) == HUGE_VAL && errno == ERANGE && *end == '\0',
          "a number no double holds is told by errno, as strtod tells it");
    check(phd_number_print(text, sizeof(text), "%.3f", 0.25) == 5 && strcmp(text, "0.2") == 0, "a text too long is cut, its whole length returned");

    before = g_mallocs;     // the C library's own for the languages above are among them
    for (i = 0, all = 1; i < 1000u; i++)
        all &= numbers_have_a_point();
    check(all && before > 0 && g_mallocs == before, "a thousand numbers read and printed allocate nothing");
    return g_failures != 0;
}
