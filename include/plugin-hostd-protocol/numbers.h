/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */

/** @file numbers.h
 * @brief The numbers of a host's own texts, read and written with a decimal point whatever language the process speaks.
 *
 * strtod and snprintf follow the language of the process, and a host runs strangers' plugins in its process: one with a
 * Qt or a GTK window calls setlocale(LC_ALL, ""), and on a desktop with a decimal comma "0.5" is then read as 0 and 0.5
 * written "0,5" (param_set, param_get, a preset, a state). So a number that the protocol, a file or a state spells is read
 * by phd_number_read and printed by phd_number_print, never by strtod, atof or sscanf, or by a printf with %f, %e, %g or
 * %a: tools/numbers-ratchet.py refuses one by file and line, here and in every host that runs it.
 *
 * Both give the calling thread the "C" language for one call of the C library, and then its own back. The process keeps
 * its language: a plugin's texts, and a number typed in its window, stay in the user's. The "C" language is an object the
 * C library holds by itself, so neither function makes one, allocates memory or takes a lock.
 */

#ifndef PLUGIN_HOSTD_PROTOCOL_NUMBERS_H
#define PLUGIN_HOSTD_PROTOCOL_NUMBERS_H

#include <assert.h>
#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

/** @brief reads the number a text begins with, its decimal sign a point: strtod in the "C" language
 *
 * PRE: text is not NULL.
 * POST: the thread's language is the one it had; *end, when end is not NULL, is the byte of text behind the number, or
 *     text itself when it begins with none; errno is as strtod leaves it, ERANGE for a number no double holds.
 * @param[in] text the text, NUL-terminated.
 * @param[out] end where the number ends, or NULL.
 * @return the number; 0 when the text begins with none.
 */
static inline double phd_number_read(const char *text, char **end)
{
    const locale_t point = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    const locale_t was = uselocale(point);
    char *stop = NULL;
    double value;

    assert(text && point);
    value = strtod(text, &stop);
    (void)uselocale(was);
    assert(stop >= text && uselocale((locale_t)0) == was);
    if (end)
        *end = stop;
    return value;
}

/** @brief makes the compiler check the arguments of each call against the format at argument @p f
 *
 * It stands before a declaration, where doxygen (which the Doxyfile tells it is empty) reads the function whole; after the
 * declarator doxygen reads the attribute as a function of its own.
 * @param f the position of the format among the arguments, counted from 1.
 * @param a the position of the first argument the format takes.
 */
#define PHD_PRINTF_FORMAT(f, a) __attribute__((format(printf, f, a)))

/** @brief prints a text with numbers in it, their decimal sign a point: snprintf in the "C" language
 *
 * PRE: fmt is not NULL; buf is not NULL unless size is 0.
 * POST: the thread's language is the one it had; buf is NUL-terminated unless size is 0 or the return is negative.
 * @param[out] buf where the text is written.
 * @param size the bytes buf has, the NUL included.
 * @param[in] fmt the format, its arguments after it, as printf's.
 * @return the length of the whole text, its NUL not counted, whether it fitted or not; negative on an error.
 */
PHD_PRINTF_FORMAT(3, 4) static inline int phd_number_print(char *buf, size_t size, const char *fmt, ...)
{
    const locale_t point = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    const locale_t was = uselocale(point);
    va_list ap;
    int length;

    assert(fmt && (buf || size == 0) && point);
    va_start(ap, fmt);
    length = vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    (void)uselocale(was);
    assert(uselocale((locale_t)0) == was);
    assert(length < 0 || size == 0 || buf[(size_t)length < size ? (size_t)length : size - 1] == '\0');
    return length;
}

#endif
