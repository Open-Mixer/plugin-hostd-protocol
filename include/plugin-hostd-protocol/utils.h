/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of mod-host.
 *
 * mod-host is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * mod-host is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with mod-host.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

/*
************************************************************************************************************************
*
************************************************************************************************************************
*/

/** @file utils.h
 * @brief The declarations of utils.h.
 */

#ifndef PLUGIN_HOSTD_PROTOCOL_UTILS_H
#define PLUGIN_HOSTD_PROTOCOL_UTILS_H


/*
************************************************************************************************************************
*           INCLUDE FILES
************************************************************************************************************************
*/

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include <math.h>
#include <float.h>


/*
************************************************************************************************************************
*           DO NOT CHANGE THESE DEFINES
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           CONFIGURATION DEFINES
************************************************************************************************************************
*/

/** @brief turns on the double quotes and their escapes in strarr_split
 *
 * The library is built with it defined; without it strarr_split knows no quote and cuts at the spaces alone.
 */
#define ENABLE_QUOTATION_MARKS


/*
************************************************************************************************************************
*           DATA TYPES
************************************************************************************************************************
*/

/** @brief one received line and the connection it came on, the argument of protocol_parse */
typedef struct MSG_T {
    /** the connection the line came on, a file descriptor; protocol_parse answers on it */
    int sender_id;
    /** the line, NUL-terminated; protocol_parse writes in it */
    char *data;
    /** the length of data in bytes, its NUL not counted; socket_run sets it and the library does not read it */
    size_t data_size;
} msg_t;


/*
************************************************************************************************************************
*           GLOBAL VARIABLES
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           MACRO'S
************************************************************************************************************************
*/

/** @brief the allocation the library makes its strings and arrays with: malloc(n) */
#define MALLOC(n)       malloc(n)
/** @brief the release of what MALLOC allocated: free(pv) */
#define FREE(pv)        free(pv)


/*
************************************************************************************************************************
*           FUNCTION PROTOTYPES
************************************************************************************************************************
*/

/** @brief cuts a line into its words, in place, and returns the array of them
 *
 * The blanks at the end of the line (space, tab, CR, LF) are cut off first. A word ends at a space, a run of spaces
 * counting as one; a tab ends none. A line that starts with a space has an empty first word, and an empty line is one
 * empty word.
 *
 * With ENABLE_QUOTATION_MARKS, a part in double quotes keeps its spaces and loses the quotes, so "" alone is an empty
 * word. Inside the quotes "" is one quote and \\\\ one backslash, and \\" is a quote inside them or outside. What
 * follows a closing quote, up to the next space, is dropped.
 *
 * The words point into str, which is written: the caller frees the array with FREE, not the words, and keeps str for
 * as long as it reads them.
 *
 * PRE: none; str may be NULL.
 * POST: the array ends in a NULL, inside the block allocated for the words counted.
 * @param[in,out] str the line, NUL-terminated, or NULL.
 * @return the array of words, ended by a NULL; NULL when str is NULL or there is no memory for the array.
 */
char** strarr_split(char *str);
/** @brief counts the strings of an array ended by a NULL
 *
 * @param[in] str_array the array, as strarr_split returns it, or NULL.
 * @return how many strings come before the NULL; 0 for NULL.
 */
uint32_t strarr_length(char **str_array);
/** @brief writes a string as one quoted word, the word strarr_split reads back byte for byte
 *
 * The word is in double quotes, with \\" for a quote and \\\\ for a backslash (grammar/core.abnf's quoted); every other
 * byte is written as it is. It is written whole or not at all: a word cut short would end in half an escape, or without
 * its closing quote, and take in the words after it.
 *
 * PRE: text is not NULL; buf is not NULL unless size is 0; the two do not overlap.
 * POST: a return below size is the length of the word in buf, NUL-terminated; else buf holds the empty string, or
 *     nothing when size is 0.
 * @param[out] buf where the word is written.
 * @param size the bytes buf has, the NUL included.
 * @param[in] text the string, NUL-terminated.
 * @return the length of the whole word, its NUL not counted, whether it was written or not.
 */
static inline
size_t phd_word_quoted(char *buf, size_t size, const char *text)
{
    size_t need = 2, pos = 0;
    const char *p;

    assert(text && (buf || size == 0));
    for (p = text; *p; p++)
        need += (*p == '"' || *p == '\\') ? 2 : 1;
    if (need >= size)
    {
        if (size > 0)
            buf[0] = '\0';
        return need;
    }
    buf[pos++] = '"';
    for (p = text; *p; p++)
    {
        if (*p == '"' || *p == '\\')
            buf[pos++] = '\\';
        buf[pos++] = *p;
    }
    buf[pos++] = '"';
    buf[pos] = '\0';
    assert(pos == need);
    return need;
}

/** @brief turns the words strarr_split cut back into one line, in place, and returns it
 *
 * The byte before each word after the first becomes a space. That byte is the NUL strarr_split wrote over a single
 * space; after a run of spaces it is the last space of the run, so the NUL over the first one stays, and the line
 * returned ends at the word before the run. A quoted word keeps the NUL over its closing quote, and the line ends
 * there too. The array is not freed.
 *
 * @param[in] str_array the array strarr_split returned, or NULL.
 * @return the first word, now the line; NULL when str_array is NULL.
 */
char* strarr_join(char** const str_array);
/** @brief copies a string into memory allocated with MALLOC
 *
 * PRE: str is not NULL.
 * POST: a copy that is returned holds the same bytes as str.
 * @param[in] str the string, NUL-terminated.
 * @return the copy, which the caller frees with FREE; NULL when there is no memory for it.
 */
char *str_duplicate(const char *str);

/** @brief tells two floats apart by more than rounding near 1
 *
 * @param a one value.
 * @param b the other.
 * @return true when |a - b| is FLT_EPSILON or more, an absolute difference whatever the values' size.
 */
static inline
bool floats_differ_enough(float a, float b)
{
    return fabsf(a - b) >= FLT_EPSILON;
}

/** @brief tells two doubles apart by more than rounding near 1
 *
 * @param a one value.
 * @param b the other.
 * @return true when |a - b| is DBL_EPSILON or more, an absolute difference whatever the values' size.
 */
static inline
bool doubles_differ_enough(double a, double b)
{
    return fabs(a - b) >= DBL_EPSILON;
}

/** @brief holds an int to a range
 *
 * @pre min <= max.
 * @param value the value.
 * @param min the lowest value returned.
 * @param max the highest value returned.
 * @return min when value is below it, max when value is above it, value otherwise.
 */
static inline
int clamp(int value, int min, int max)
{
    return value < min ? min : (value > max ? max : value);
}

/** @brief holds a float to a range
 *
 * @pre min <= max, neither a NaN.
 * @param value the value; a NaN is returned as it is.
 * @param min the lowest value returned.
 * @param max the highest value returned.
 * @return min when value is below it, max when value is above it, value otherwise.
 */
static inline
float clampf(float value, float min, float max)
{
    return value < min ? min : (value > max ? max : value);
}


/** @brief gives Qt a platform that needs no display, in a host that has none
 *
 * When neither DISPLAY nor WAYLAND_DISPLAY is set and not empty (phd_has_display), it sets QT_QPA_PLATFORM to
 * PHD_HEADLESS_QT_PLATFORM (plugin-hostd-protocol/surface.h), unless the environment already holds a QT_QPA_PLATFORM: without
 * one, a Qt-linked plugin aborts as it is instantiated. Not thread-safe: it writes the environment with setenv.
 *
 * PRE: none.
 * POST: QT_QPA_PLATFORM is set when the host has no display; the environment is unchanged otherwise.
 */
void phd_headless_qt(void);



/*
************************************************************************************************************************
*           CONFIGURATION ERRORS
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           END HEADER
************************************************************************************************************************
*/

#endif
