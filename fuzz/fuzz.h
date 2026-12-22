/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Shared by the libFuzzer harnesses of this directory (fuzz/README.md). */
#ifndef FUZZ_H
#define FUZZ_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <plugin-hostd-protocol/utils.h>
#include <plugin-hostd-protocol/commands.h>

#define FUZZ_MAX_INPUT 8192

/* Where protocol_parse() answers: fuzz/socket_fuzz.c replaces src/socket.c in every harness, and its socket_send()
   appends each reply, with its NUL, to fuzz_reply. A harness empties it before an input and reads it after. */
#define FUZZ_REPLY_MAX 65536
extern char fuzz_reply[FUZZ_REPLY_MAX];
extern size_t fuzz_reply_len;
/* the last feedback line a harness sent, with the number a session granted seq puts before it */
extern char fuzz_feedback[FUZZ_REPLY_MAX];

/* the sender id to put in msg_t: any value but STDOUT_FILENO, which the parser writes to directly */
#define FUZZ_SENDER 7

static void fuzz_reply_clear(void)
{
    fuzz_reply_len = 0;
    fuzz_reply[0] = '\0';
}

/* The input as the NUL-terminated message the socket layer hands the parser (it cuts at the first NUL). */
static char *fuzz_message(const uint8_t *data, size_t size)
{
    char *copy = malloc(size + 1);
    /* not a property: the harness's own allocation failed */
    if (!copy)
        abort();
    memcpy(copy, data, size);
    copy[size] = '\0';
    return copy;
}

/* The words of a message by the protocol's quoting rule, as mod-host's parser reads them: trailing blanks go; a space
   outside quotes ends a word, and a run of them is one; a '"' opens a quoted run, in which a space belongs to the word
   and '""' stands for one '"'; the '"' that closes the run ends the word's text, and what follows it up to the next
   space is dropped; '\"' is a '"' anywhere, and inside a quoted run '\\' is a '\'. buf holds strlen(m) + 1 bytes and receives the words; words gets
   the first max of them. Answers how many words the message has, max or more. */
static inline unsigned fuzz_words(const char *m, char *buf, char **words, unsigned max)
{
    size_t len = strlen(m);
    unsigned n = 1;
    int quoted = 0, ended = 0;
    while (len > 0 && (m[len - 1] == ' ' || m[len - 1] == '\t' || m[len - 1] == '\r' || m[len - 1] == '\n'))
        len--;
    char *o = buf;
    if (max > 0)
        words[0] = o;
    for (size_t i = 0; i < len; i++)
    {
        const char c = m[i], next = i + 1 < len ? m[i + 1] : '\0';
        if (c == ' ' && !quoted)
        {
            *o++ = '\0';
            while (i + 1 < len && m[i + 1] == ' ')
                i++;
            if (n < max)
                words[n] = o;
            n++;
            ended = 0;
            continue;
        }
        if (c == '"' && !quoted)
        {
            quoted = 1;
            continue;
        }
        if (c == '"' && next != '"')
        {
            quoted = 0;
            ended = 1;
            continue;
        }
        if (c == '"' || (c == '\\' && (next == '"' || (quoted && next == '\\'))))
            i++;
        if (!ended)
            *o++ = m[i];
    }
    *o = '\0';
    return n;
}

/* a word the parser may take for a pattern's wildcard or its "...", which match more than the word itself */
static inline int fuzz_wildcard(const char *word)
{
    return strchr(word, '%') != NULL || strstr(word, "...") != NULL;
}

#endif
