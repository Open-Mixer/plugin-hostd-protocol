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

/*
************************************************************************************************************************
*           INCLUDE FILES
************************************************************************************************************************
*/

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include <plugin-hostd-protocol/scenario.h>
#include <plugin-hostd-protocol/dispatch.h>
#include <plugin-hostd-protocol/errors.h>
#include <plugin-hostd-protocol/commands.h>
#include <plugin-hostd-protocol/socket.h>
#include <plugin-hostd-protocol/utils.h>
// the declared verbs and what each host owes them (contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json)
#include <plugin-hostd-protocol/host_verbs.h>


/*
************************************************************************************************************************
*           LOCAL FUNCTIONS
************************************************************************************************************************
*/

static char *trim(char *s)
{
    char *end;

    while (*s == ' ' || *s == '\t')
        s++;
    end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\n' || end[-1] == '\r'))
        *--end = '\0';
    return s;
}

/** out with room for cap bytes. Without the memory the old text is freed, so a caller has nothing left to free
 * PRE: out is a block of malloc's, cap is 1 or more.
 * POST: none */
static char *grown(char *out, size_t cap)
{
    char *more;

    assert(out && cap > 0);
    more = realloc(out, cap);
    if (!more)
        free(out);
    return more;
}

/** Replaces every $NAME of 'vars' in 'text'. An unknown $NAME is left as it is. NULL without the memory
 * PRE: text is not NULL, vars holds var_count variables.
 * POST: the text that is returned ends within the memory it was given. */
static char *substitute(const char *text, const host_scenario_var_t *vars, int var_count)
{
    size_t cap, len = 0;
    char *out;
    int i;

    assert(text && (vars || var_count <= 0));
    cap = strlen(text) + 1;
    for (i = 0; i < var_count; i++)
        cap += strlen(vars[i].value) * 4;
    out = malloc(cap);
    if (!out)
        return NULL;

    while (*text)
    {
        if (*text == '$')
        {
            for (i = 0; i < var_count; i++)
            {
                size_t n = strlen(vars[i].name);
                if (strncmp(text + 1, vars[i].name, n) == 0)
                {
                    size_t v = strlen(vars[i].value);
                    if (len + v >= cap)
                    {
                        cap = (len + v) * 2;
                        out = grown(out, cap);
                        if (!out)
                            return NULL;
                    }
                    memcpy(out + len, vars[i].value, v);
                    len += v;
                    text += 1 + n;
                    break;
                }
            }
            if (i < var_count)
                continue;
        }
        if (len + 1 >= cap)
        {
            cap *= 2;
            out = grown(out, cap);
            if (!out)
                return NULL;
        }
        out[len++] = *text++;
    }
    assert(len < cap);
    out[len] = '\0';
    return out;
}

/* the host whose levels decide a verb answered "not found" (OMX_HOST_VERB_HOSTS_INIT), or NULL for every host */
static const char *g_host;

enum { VERB_UNDECLARED, VERB_REQUIRED, VERB_NOT_REQUIRED };

/* what the host owes a declared verb: required of it (of any host, with none named), or not; or not declared, as
   mod-host's own verbs and a word that is no verb are not */
static int verb_level(const char *verb)
{
    static const char *const hosts[] = OMX_HOST_VERB_HOSTS_INIT;
    const struct omx_host_verb *v = plugin_hostd_protocol_host_verb_find(verb);
    unsigned h;

    if (!v)
        return VERB_UNDECLARED;
    for (h = 0; h < OMX_HOST_VERB_HOST_COUNT; h++)
        if ((!g_host || strcmp(hosts[h], g_host) == 0) && v->level[h] == OMX_HOST_VERB_REQUIRED)
            return VERB_REQUIRED;
    return VERB_NOT_REQUIRED;
}

static const char *verb_of(const char *command, char *verb, size_t size)
{
    size_t n = strcspn(command, " ");

    if (n >= size)
        n = size - 1;
    memcpy(verb, command, n);
    verb[n] = '\0';
    return verb;
}

/** 1 when one of the first count lines has the verb and was answered with something else than a refusal of the verb
 * PRE: list has at least count lines and answered a mark for each; verb is not NULL.
 * POST: none */
static int verb_was_answered(const host_scenario_list_t *list, const char *answered, int count, const char *verb)
{
    char other[32];
    int i;

    assert(list && answered && verb && count <= list->count);
    for (i = 0; i < count; i++)
        if (answered[i] && strcmp(verb_of(list->lines[i].command, other, sizeof(other)), verb) == 0)
            return 1;
    return 0;
}

static int reply_accepted(const char *alternatives, const char *reply)
{
    const char *p = alternatives;

    while (*p)
    {
        const char *bar = strchr(p, '|');
        size_t n = bar ? (size_t)(bar - p) : strlen(p);
        while (n > 0 && p[n - 1] == ' ')
            n--;
        while (n > 0 && *p == ' ')
            p++, n--;
        if (strlen(reply) == n && strncmp(p, reply, n) == 0)
            return 1;
        if (!bar)
            break;
        p = bar + 1;
    }
    return 0;
}

/* The table's entry for a verb of the ten, or NULL for a verb outside the table. */
static int table_serves(const host_backend_t *table, const char *verb, int *in_table)
{
    *in_table = 1;
    if (strcmp(verb, "add") == 0) return table->add != NULL;
    if (strcmp(verb, "remove") == 0) return table->remove != NULL;
    if (strcmp(verb, "bypass") == 0) return table->bypass != NULL;
    if (strcmp(verb, "param_set") == 0) return table->param_set != NULL;
    if (strcmp(verb, "param_get") == 0) return table->param_get != NULL;
    if (strcmp(verb, "preset_load") == 0) return table->preset_load != NULL;
    if (strcmp(verb, "state_save") == 0) return table->state_save != NULL;
    if (strcmp(verb, "state_load") == 0) return table->state_load != NULL;
    if (strcmp(verb, "connect") == 0) return table->connect != NULL;
    if (strcmp(verb, "disconnect") == 0) return table->disconnect != NULL;
    *in_table = 0;
    return 0;
}

static int read_reply(int fd, char *buf, size_t size)
{
    size_t got = 0;

    while (got < size - 1)
    {
        ssize_t n = recv(fd, buf + got, 1, 0);
        if (n <= 0)
            return -1;
        if (buf[got] == '\0')
            return 0;
        got++;
    }
    buf[got] = '\0';
    return -1;
}


/*
************************************************************************************************************************
*           GLOBAL FUNCTIONS
************************************************************************************************************************
*/

int host_scenario_load(const char *path, const host_scenario_var_t *vars, int var_count, host_scenario_list_t *list)
{
    FILE *fp;
    char line[1024];

    assert(path && list && (vars || var_count <= 0));
    fp = fopen(path, "r");
    memset(list, 0, sizeof(*list));
    if (!fp)
        return -1;

    while (fgets(line, sizeof(line), fp))
    {
        char *text = trim(line);
        char *arrow, *guard = NULL;
        host_scenario_t *sc;

        if (*text == '\0' || *text == '#')
            continue;
        arrow = strstr(text, "=>");
        if (!arrow)
            goto refused;
        *arrow = '\0';
        if (list->count >= HOST_SCENARIO_MAX_LINES)
            goto refused;
        if (*text == '@')
        {
            char *space = strchr(text, ' ');
            if (!space)
                goto refused;
            *space = '\0';
            guard = text + 1;
            text = space + 1;
        }
        sc = &list->lines[list->count++];
        sc->command = substitute(trim(text), vars, var_count);
        sc->reply = substitute(trim(arrow + 2), vars, var_count);
        sc->guard = guard ? strdup(guard) : NULL;
        if (!sc->command || !sc->reply || (guard && !sc->guard))
            goto refused;
    }
    fclose(fp);
    assert(list->count >= 0 && list->count <= HOST_SCENARIO_MAX_LINES);
    return list->count;

refused:
    fclose(fp);
    host_scenario_free(list);
    return -1;
}

void host_scenario_free(host_scenario_list_t *list)
{
    int i;

    for (i = 0; i < list->count; i++)
    {
        free(list->lines[i].command);
        free(list->lines[i].reply);
        free(list->lines[i].guard);
    }
    list->count = 0;
}

int host_scenario_run(const host_scenario_list_t *list, host_scenario_exchange_t exchange, void *ctx,
                      const host_backend_t *table)
{
    char absent[HOST_SCENARIO_MAX_ABSENT][32];
    char answered[HOST_SCENARIO_MAX_LINES] = {0};
    int absent_count = 0;
    int failures = 0;
    int i, j, level, refused;

    assert(list && exchange && list->count <= HOST_SCENARIO_MAX_LINES);
    for (i = 0; i < list->count; i++)
    {
        const host_scenario_t *sc = &list->lines[i];
        char reply[HOST_SCENARIO_REPLY_SIZE];
        char verb[32];

        if (sc->guard)
        {
            for (j = 0; j < absent_count; j++)
            {
                if (strcmp(absent[j], sc->guard) == 0)
                    break;
            }
            if (j < absent_count)
            {
                printf("skip '%s' (%s not served)\n", sc->command, sc->guard);
                continue;
            }
        }

        if (exchange(ctx, sc->command, reply, sizeof(reply)) != 0)
        {
            printf("FAIL '%s': no reply\n", sc->command);
            return -1;
        }

        /* a verb the host does not serve: refused with -902, or one it does not know that it is not required to
           (as mod-host answers hello); a required verb it does not know is a failure. A verb that got another answer
           before is served: its -902 refuses this one command, and says nothing of the lines after it */
        verb_of(sc->command, verb, sizeof(verb));
        level = strcmp(reply, "not found") == 0 ? verb_level(verb) : VERB_UNDECLARED;
        if (level == VERB_REQUIRED)
        {
            printf("FAIL '%s': not found, and %s is required of %s\n", sc->command, verb, g_host ? g_host : "a host");
            failures++;
            continue;
        }
        refused = strcmp(reply, "resp -902") == 0;
        answered[i] = !refused && strcmp(reply, "not found") != 0;
        if ((refused || level == VERB_NOT_REQUIRED) && absent_count < HOST_SCENARIO_MAX_ABSENT &&
            !verb_was_answered(list, answered, i, verb))
        {
            for (j = 0; j < absent_count; j++)
            {
                if (strcmp(absent[j], verb) == 0)
                    break;
            }
            if (j == absent_count)
                snprintf(absent[absent_count++], sizeof(absent[0]), "%s", verb);
        }

        if (!reply_accepted(sc->reply, reply))
        {
            printf("FAIL '%s': got '%s', want '%s'\n", sc->command, reply, sc->reply);
            failures++;
            continue;
        }
        if (table)
        {
            int in_table;
            int served = table_serves(table, verb, &in_table);

            if (in_table && served == refused)
            {
                printf("FAIL '%s': the table %s %s but the host answered '%s'\n", sc->command,
                       served ? "serves" : "leaves NULL", verb, reply);
                failures++;
                continue;
            }
        }
        printf("ok   '%s' -> '%s'\n", sc->command, reply);
    }
    assert(failures <= list->count);
    return failures;
}

void host_scenario_set_host(const char *host)
{
    g_host = host;
}

int host_scenario_socket_open(const char *host, int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr;

    if (fd < 0)
        return -1;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1)
    {
        close(fd);
        return -1;
    }
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0)
    {
        close(fd);
        return -1;
    }
    return fd;
}

int host_scenario_socket_exchange(void *ctx, const char *command, char *reply, size_t size)
{
    int fd, rc;
    size_t left;

    assert(ctx && command && reply && size > 0);
    fd = *(int *)ctx;
    left = strlen(command) + 1;
    /* a host that went away is an answer, not a signal that ends the test's process */
    while (left > 0)
    {
        const ssize_t sent = send(fd, command, left, MSG_NOSIGNAL);

        if (sent < 0 && errno == EINTR)
            continue;
        if (sent <= 0)
            return -1;
        command += sent;
        left -= (size_t)sent;
    }
    rc = read_reply(fd, reply, size);
    assert(rc != 0 || memchr(reply, '\0', size) != NULL);
    return rc;
}

int host_scenario_direct_open(host_scenario_direct_t *direct, const host_backend_t *backend)
{
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, direct->fd) < 0)
        return -1;
    direct->backend = backend;
    host_dispatch_register(backend);
    host_dispatch_register_unsupported();
    protocol_add_hello();
    return 0;
}

int host_scenario_direct_exchange(void *ctx, const char *command, char *reply, size_t size)
{
    host_scenario_direct_t *direct = ctx;
    char *copy = strdup(command);
    msg_t msg;

    if (!copy)
        return -1;
    msg.sender_id = direct->fd[0];
    msg.data = copy;
    msg.data_size = strlen(copy);
    protocol_parse(&msg);
    free(copy);
    return read_reply(direct->fd[1], reply, size);
}

void host_scenario_direct_close(host_scenario_direct_t *direct)
{
    protocol_remove_commands();
    close(direct->fd[0]);
    close(direct->fd[1]);
    direct->fd[0] = direct->fd[1] = -1;
}
