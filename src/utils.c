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
*           INCLUDE FILES
************************************************************************************************************************
*/

#include <plugin-hostd-protocol/utils.h>
#include <plugin-hostd-protocol/surface.h>
#include <assert.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>


/*
************************************************************************************************************************
*           LOCAL DEFINES
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           LOCAL CONSTANTS
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           LOCAL DATA TYPES
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           LOCAL MACROS
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           LOCAL GLOBAL VARIABLES
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           LOCAL FUNCTION PROTOTYPES
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           LOCAL CONFIGURATION ERRORS
************************************************************************************************************************
*/


/*
************************************************************************************************************************
*           LOCAL FUNCTIONS
************************************************************************************************************************
*/

static void trim_spaces(char *str)
{
    char *pstr = str + strlen(str);
    char c;

    /* stop at the start: an empty or all-blank string has nothing before it to look at */
    while (pstr > str)
    {
        c = *(pstr - 1);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') *(--pstr) = 0;
        else break;
    }
}

/*
************************************************************************************************************************
*           GLOBAL FUNCTIONS
************************************************************************************************************************
*/

char** strarr_split(char *str)
{
    uint32_t count, total;
    char *pstr, *out, **list = NULL;
    const char token = ' ';
    uint8_t quote, closed;

    if (!str) return list;

    trim_spaces(str);

    // count the tokens
    pstr = str;
    quote = 0;
    count = 1;
    while (*pstr)
    {
        if (*pstr == token && quote == 0)
        {
            count++;
            while (*(pstr + 1) && (*(pstr + 1) == token))
                pstr++;
        }
#ifdef ENABLE_QUOTATION_MARKS
        else if (*pstr == '\\' && (*(pstr+1) == '"' || (quote && *(pstr+1) == '\\')))
        {
            // an escaped quote, or inside quotes an escaped backslash: one character, never a delimiter
            pstr++;
        }
        else if (*pstr == '"')
        {
            if (quote == 0)
            {
                quote = 1;
            }
            else
            {
                if (*(pstr+1) == '"')
                    pstr++;
                else
                    quote = 0;
            }
        }
#endif
        pstr++;
    }

    // allocates memory to list
    list = MALLOC((count + 1) * sizeof(char *));
    if (list == NULL) return NULL;

    // fill the list: each word is written down over itself, its quotes and the backslash of each escape left out
    quote = 0;
    closed = 0;
    list[0] = out = str;
    total = count;
    count = 0;
    for (pstr = str; *pstr; pstr++)
    {
        if (*pstr == token && quote == 0)
        {
            *out = '\0';
            *pstr = '\0';
            while (*(pstr + 1) && (*(pstr + 1) == token))
                pstr++;
            list[++count] = out = pstr + 1;
            closed = 0;
            continue;
        }
#ifdef ENABLE_QUOTATION_MARKS
        if (*pstr == '\\' && (*(pstr+1) == '"' || (quote && *(pstr+1) == '\\')))
        {
            // an escape: the character after the backslash is kept, whatever stands before it
            pstr++;
        }
        else if (*pstr == '"')
        {
            if (quote == 0)
            {
                quote = 1;
                continue;
            }
            if (*(pstr+1) != '"')
            {
                // the word ends at its closing quote: what follows it, up to the next space, is dropped
                quote = 0;
                closed = 1;
                continue;
            }
            pstr++;
        }
#endif
        if (!closed)
            *out++ = *pstr;
    }
    *out = '\0';

    list[++count] = NULL;
    assert(count <= total);

    return list;
}


uint32_t strarr_length(char** const str_array)
{
    uint32_t count = 0;

    if (str_array) while (str_array[count]) count++;
    return count;
}


char* strarr_join(char **str_array)
{
    uint32_t i, len = strarr_length(str_array);

    if (!str_array) return NULL;

    for (i = 1; i < len; i++)
    {
        (*(str_array[i] - 1)) = ' ';
    }

    return (*str_array);
}

char *str_duplicate(const char *str)
{
    char *copy;

    assert(str);
    copy = MALLOC(strlen(str) + 1);
    if (copy)
        strcpy(copy, str);
    assert(!copy || strcmp(copy, str) == 0);
    return copy;
}

void phd_headless_qt(void)
{
    if (!phd_has_display())
        setenv("QT_QPA_PLATFORM", PHD_HEADLESS_QT_PLATFORM, 0);
    assert(phd_has_display() || getenv("QT_QPA_PLATFORM") != NULL);
}
