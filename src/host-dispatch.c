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
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host-curve.h"
#include <plugin-hostd-protocol/dispatch.h>
#include <plugin-hostd-protocol/errors.h>
#include <plugin-hostd-protocol/mod_host.h>
#include <plugin-hostd-protocol/numbers.h>
#include "session.h"
#include <plugin-hostd-protocol/socket.h>
// the bulk verbs, declared with the protocol's own (contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json)
#include <plugin-hostd-protocol/host_verbs.h>
#include <plugin-hostd-protocol/surface.h>
#include <plugin-hostd-protocol/utils.h>


/*
************************************************************************************************************************
*           LOCAL GLOBAL VARIABLES
************************************************************************************************************************
*/

static const host_backend_t *g_backend;
static int (*g_monitor_output)(int instance, const char *symbol);
static int (*g_monitor_output_off)(int instance, const char *symbol);

/* the outputs the connection monitors: monitor_output_off ends one, and the connection's end ends what is left */
typedef struct MONITOR_T {
    int instance;
    char *symbol;
    struct MONITOR_T *next;
} monitor_t;
static monitor_t *g_monitors;
static const host_plugin_info_t *g_plugin_info;


/*
************************************************************************************************************************
*           LOCAL FUNCTIONS
************************************************************************************************************************
*/

static monitor_t **monitor_find(int instance, const char *symbol)
{
    monitor_t **m;
    for (m = &g_monitors; *m; m = &(*m)->next)
        if ((*m)->instance == instance && strcmp((*m)->symbol, symbol) == 0)
            return m;
    return NULL;
}

static void monitor_drop(monitor_t **m)
{
    monitor_t *gone = *m;
    *m = gone->next;
    free(gone->symbol);
    free(gone);
}

/* an instance that is removed (-1: every instance) took its monitors with it; the backend has nothing to end */
static void monitors_forget(int instance)
{
    monitor_t **m = &g_monitors;
    while (*m)
    {
        if (instance == -1 || (*m)->instance == instance)
            monitor_drop(m);
        else
            m = &(*m)->next;
    }
}

/* a monitor ends with the connection that set it: socket_run() calls this as the connection ends */
static void monitors_end(void)
{
    while (g_monitors)
    {
        if (g_monitor_output_off)
            g_monitor_output_off(g_monitors->instance, g_monitors->symbol);
        monitor_drop(&g_monitors);
    }
}

static void add_cb(proto_t *proto)
{
    int resp;
    char joined[PATH_MAX + 256];
    unsigned next;
    /* the uri whole, a clap: uri split at the spaces of its path joined again (phd_add_uri); the word after it is the
       instance, and the optional client name the "..." tail in EFFECT_ADD lets through follows */
    const char *uri = phd_add_uri(proto->list, proto->list_count, joined, sizeof(joined), &next);
    const char *client_name = (proto->list_count > next + 1) ? proto->list[next + 1] : NULL;
    if (g_backend->add && proto->list_count > next)
        resp = g_backend->add(uri, atoi(proto->list[next]), client_name);
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

static void remove_cb(proto_t *proto)
{
    int resp;
    if (g_backend->remove)
        resp = g_backend->remove(atoi(proto->list[1]));
    else
        resp = ERR_INVALID_OPERATION;
    /* an instance's curve bindings go with it */
    if (resp >= 0)
    {
        host_curve_forget(atoi(proto->list[1]));
        monitors_forget(atoi(proto->list[1]));
    }
    protocol_response_int(resp, proto);
}

static void preset_load_cb(proto_t *proto)
{
    int resp;
    if (g_backend->preset_load)
        resp = g_backend->preset_load(atoi(proto->list[1]), proto->list[2]);
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

static void connect_cb(proto_t *proto)
{
    int resp;
    if (g_backend->connect)
        resp = g_backend->connect(proto->list[1], proto->list[2]);
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

static void disconnect_cb(proto_t *proto)
{
    int resp;
    if (g_backend->disconnect)
        resp = g_backend->disconnect(proto->list[1], proto->list[2]);
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

static void bypass_cb(proto_t *proto)
{
    int resp;
    if (g_backend->bypass)
        resp = g_backend->bypass(atoi(proto->list[1]), atoi(proto->list[2]));
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

/** param_set <instance> <symbol> <value>: the value goes to the backend. A word that is no number, "0,5" or "half", is
 * refused as param_set_many refuses it: read as far as it goes it would set the control to 0
 * PRE: proto is a line of EFFECT_PARAM_SET's form: the verb and three words.
 * POST: one reply is sent. */
static void param_set_cb(proto_t *proto)
{
    int resp = ERR_INVALID_OPERATION;
    char *end;

    assert(proto && proto->list_count >= 4);
    if (g_backend->param_set)
    {
        const float value = (float)phd_number_read(proto->list[3], &end);

        if (end != proto->list[3] && *end == '\0')
            resp = g_backend->param_set(atoi(proto->list[1]), proto->list[2], value);
    }
    protocol_response_int(resp, proto);
    assert(proto->response);
}

/** param_get <instance> <symbol>: the value with four decimals, or the backend's refusal
 * PRE: proto is a line of EFFECT_PARAM_GET's form: the verb and two words.
 * POST: one reply is sent, whole. */
static void param_get_cb(proto_t *proto)
{
    int resp;
    float value;

    assert(proto && proto->list_count >= 3);
    if (g_backend->param_get)
        resp = g_backend->param_get(atoi(proto->list[1]), proto->list[2], &value);
    else
        resp = ERR_INVALID_OPERATION;

    char buffer[128];
    int length;
    if (resp >= 0)
        length = phd_number_print(buffer, sizeof(buffer), "resp %i %.04f", resp, value);
    else
        length = snprintf(buffer, sizeof(buffer), "resp %i", resp);

    assert(length > 0 && (size_t)length < sizeof(buffer));
    protocol_response(buffer, proto);
}

/** param_get_many <instance> <symbol> ...: every value as param_get writes it, in the order asked; the first refusal
 * refuses the whole line, with no value
 * PRE: proto is a line of the verb's form: the verb, the instance and one symbol or more.
 * POST: one reply is sent, every value of it whole. */
static void param_get_many_cb(proto_t *proto)
{
    char *buffer;
    size_t size, pos;
    uint32_t j;
    float value;
    int resp, instance;

    assert(proto && proto->list_count >= 3);
    instance = atoi(proto->list[1]);
    if (!g_backend->param_get)
    {
        protocol_response_int(ERR_INVALID_OPERATION, proto);
        return;
    }
    /* "resp 0", then at most 1 + 48 bytes a value: a float written %.04f is shorter than that */
    size = 8 + (size_t)(proto->list_count - 2) * 49;
    buffer = malloc(size);
    if (!buffer)
    {
        protocol_response_int(ERR_MEMORY_ALLOCATION, proto);
        return;
    }
    pos = (size_t)snprintf(buffer, size, "resp 0");
    for (j = 2; j < proto->list_count; j++)
    {
        resp = g_backend->param_get(instance, proto->list[j], &value);
        if (resp < SUCCESS)
        {
            free(buffer);
            protocol_response_int(resp, proto);
            return;
        }
        pos += (size_t)phd_number_print(buffer + pos, size - pos, " %.04f", value);
        assert(pos < size);
    }
    protocol_response(buffer, proto);
    free(buffer);
}

/* resp <code> <position>: the pair of param_set_many that refused the line, from 1 */
static void refuse_pair(proto_t *proto, int code, uint32_t position)
{
    char buffer[48];

    snprintf(buffer, sizeof(buffer), "resp %d %u", code, position);
    protocol_response(buffer, proto);
}

/** param_set_many <instance> <symbol> <value> ...: all or nothing. Every pair is checked before any value is set, its
 * symbol by the backend's param_get, which reads the value it holds, and its value a number; the first pair that fails
 * refuses the line with its code and position, and nothing is set. Then each value is set in order; a value the backend
 * refuses as it sets it sets the ones before it back to what they held, and refuses the line the same way
 * PRE: proto is a line of the verb's form: the verb, the instance and one word or more.
 * POST: one reply is sent. */
static void param_set_many_cb(proto_t *proto)
{
    uint32_t pairs, k, j;
    int instance, checked, set;
    float *held;
    char *end;

    assert(proto && proto->list_count >= 3);
    pairs = (proto->list_count - 2) / 2;
    instance = atoi(proto->list[1]);
    if (!g_backend->param_set || !g_backend->param_get)
    {
        protocol_response_int(ERR_INVALID_OPERATION, proto);
        return;
    }
    held = malloc((pairs + 1) * sizeof(*held));
    if (!held)
    {
        protocol_response_int(ERR_MEMORY_ALLOCATION, proto);
        return;
    }
    for (k = 0; k < pairs; k++)
    {
        const char *value = proto->list[3 + 2 * k];

        checked = g_backend->param_get(instance, proto->list[2 + 2 * k], &held[k]);
        if (checked < SUCCESS)
        {
            free(held);
            refuse_pair(proto, checked, k + 1);
            return;
        }
        (void)phd_number_read(value, &end);
        if (*value == '\0' || *end != '\0')
        {
            free(held);
            refuse_pair(proto, ERR_INVALID_OPERATION, k + 1);
            return;
        }
    }
    /* a symbol with no value after it */
    if ((proto->list_count - 2) % 2)
    {
        free(held);
        refuse_pair(proto, ERR_INVALID_OPERATION, pairs + 1);
        return;
    }
    for (k = 0; k < pairs; k++)
    {
        set = g_backend->param_set(instance, proto->list[2 + 2 * k], (float)phd_number_read(proto->list[3 + 2 * k], NULL));
        if (set < SUCCESS)
        {
            for (j = k; j-- > 0;)
                g_backend->param_set(instance, proto->list[2 + 2 * j], held[j]);
            free(held);
            refuse_pair(proto, set, k + 1);
            return;
        }
    }
    free(held);
    protocol_response_int(SUCCESS, proto);
    assert(proto->response);
}

static void state_load_cb(proto_t *proto)
{
    int resp;
    if (g_backend->state_load)
        resp = g_backend->state_load(proto->list[1]);
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

static void state_save_cb(proto_t *proto)
{
    int resp;
    if (g_backend->state_save)
        resp = g_backend->state_save(proto->list[1]);
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

/* mod-host answers 1 once the output is monitored and 0 when it cannot be */
static void monitor_output_cb(proto_t *proto)
{
    int resp;
    if (g_monitor_output)
    {
        int instance = atoi(proto->list[1]);
        int monitored = g_monitor_output(instance, proto->list[2]);
        resp = !monitored;
        /* kept while the connection lasts, so monitor_output_off can end it and the connection's end does */
        if (monitored == 0 && g_monitor_output_off && !monitor_find(instance, proto->list[2]))
        {
            monitor_t *m = calloc(1, sizeof(*m));
            if (m)
                m->symbol = strdup(proto->list[2]);
            if (!m || !m->symbol)
            {
                free(m);
                g_monitor_output_off(instance, proto->list[2]);
                resp = ERR_MEMORY_ALLOCATION;
            }
            else
            {
                m->instance = instance;
                m->next = g_monitors;
                g_monitors = m;
            }
        }
    }
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

/* only an output this connection monitored is ended; the backend's answer is the verb's */
static void monitor_output_off_cb(proto_t *proto)
{
    int resp = OMX_REPLY_PLUGIN_HOSTD_OUTPUT_NOT_MONITORED_RESP;
    int instance = 0;
    monitor_t **m = NULL;

    /* an instance that is no whole number is a line of no shape of the verb */
    if (host_whole_number(proto->list[1], &instance) < 0)
        resp = ERR_INVALID_OPERATION;
    else
        m = monitor_find(instance, proto->list[2]);

    if (m && g_monitor_output_off)
    {
        resp = g_monitor_output_off(instance, proto->list[2]);
        if (resp == SUCCESS)
            monitor_drop(m);
    }
    protocol_response_int(resp, proto);
}

/** track_info <instance> <name> <colour> [<kind>]: the words phd_track_info_valid takes go to the host, any other are -902
 * PRE: proto is a line of TRACK_INFO's form: the verb and three words at least.
 * POST: the host saw only words of the grammar, and one reply is sent. */
static void track_info_cb(proto_t *proto)
{
    const char *kind = proto->list_count > 4 ? proto->list[4] : NULL;
    int resp;

    assert(proto && proto->list_count >= 4);
    if (!phd_track_info_valid(proto->list, (int)proto->list_count))
        resp = ERR_INVALID_OPERATION;
    else if (g_plugin_info && g_plugin_info->track_info)
    {
        resp = g_plugin_info->track_info(atoi(proto->list[1]), proto->list[2], proto->list[3], kind);
        assert(proto->list_count <= 5);
    }
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

static void remote_pages_cb(proto_t *proto)
{
    int resp;
    if (g_plugin_info && g_plugin_info->remote_pages)
        resp = g_plugin_info->remote_pages(atoi(proto->list[1]));
    else
        resp = ERR_INVALID_OPERATION;
    protocol_response_int(resp, proto);
}

/** remote_page_get <instance> <page>: the page as one line, its section and name quoted words, its empty slots "-"
 * PRE: proto is a line of REMOTE_PAGE_GET's form: the verb and two words.
 * POST: one reply is sent: the whole page, or the host's error. */
static void remote_page_get_cb(proto_t *proto)
{
    host_remote_page_t page;
    char buffer[SOCKET_MSG_BUFFER_SIZE * 4];
    size_t pos;
    int resp, i;

    assert(proto && proto->list_count >= 3);
    memset(&page, 0, sizeof(page));
    if (g_plugin_info && g_plugin_info->remote_page_get)
        resp = g_plugin_info->remote_page_get(atoi(proto->list[1]), atoi(proto->list[2]), &page);
    else
        resp = ERR_INVALID_OPERATION;

    if (resp < 0)
    {
        protocol_response_int(resp, proto);
        return;
    }

    pos = snprintf(buffer, sizeof(buffer), "resp 0 %u", page.id);
    /* a section and a name are HOST_INFO_STRING_SIZE bytes, so both fit however many of them take an escape */
    buffer[pos++] = ' ';
    pos += phd_word_quoted(buffer + pos, sizeof(buffer) - pos, page.section);
    buffer[pos++] = ' ';
    pos += phd_word_quoted(buffer + pos, sizeof(buffer) - pos, page.name);
    for (i = 0; i < HOST_REMOTE_PAGE_SLOTS; i++)
        pos += snprintf(buffer + pos, sizeof(buffer) - pos, " %s", page.slots[i][0] ? page.slots[i] : "-");
    assert(pos < sizeof(buffer));
    protocol_response(buffer, proto);
}

/** the shortest decimal that reads back to the same double, written as ECMAScript's Number toString does
 * (no exponent from 1e-6 up to 1e21); -0 is written 0, and NaN and the infinities NaN, Infinity and -Infinity
 * PRE: buf has the 27 bytes of the longest one, its NUL included.
 * POST: the digits written read back to value. */
static void format_number(char *buf, size_t size, double value)
{
    char tmp[40], digits[20];
    int precision, exponent, n, i;
    size_t pos = 0;

    assert(buf && size > 26);
    if (value == 0.0)
    {
        snprintf(buf, size, "0");
        return;
    }
    if (isnan(value) || isinf(value))
    {
        snprintf(buf, size, "%s", isnan(value) ? "NaN" : value < 0 ? "-Infinity" : "Infinity");
        return;
    }
    for (precision = 0; precision < 17; precision++)
    {
        phd_number_print(tmp, sizeof(tmp), "%.*e", precision, value);
        if (phd_number_read(tmp, NULL) == value)
            break;
    }
    assert(precision < 17);

    /* tmp is [-]d[.ddd]e<exp>: split the digits and the exponent */
    n = 0;
    for (i = (tmp[0] == '-'); tmp[i] != 'e'; i++)
        if (tmp[i] != '.')
            digits[n++] = tmp[i];
    digits[n] = '\0';
    exponent = atoi(tmp + i + 1);
    while (n > 1 && digits[n - 1] == '0')
        digits[--n] = '\0';

    /* at most 26 bytes: a sign, "0.", six zeros and 17 digits */
    if (value < 0)
        buf[pos++] = '-';
    if (exponent >= 21 || exponent < -6)
    {
        buf[pos++] = digits[0];
        if (n > 1)
            pos += snprintf(buf + pos, size - pos, ".%s", digits + 1);
        snprintf(buf + pos, size - pos, "e%c%d", exponent < 0 ? '-' : '+', abs(exponent));
        return;
    }
    if (exponent < 0)
    {
        buf[pos++] = '0';
        buf[pos++] = '.';
        for (i = -1; i > exponent; i--)
            buf[pos++] = '0';
        snprintf(buf + pos, size - pos, "%s", digits);
        return;
    }
    for (i = 0; i < n || i <= exponent; i++)
    {
        if (i == exponent + 1)
            buf[pos++] = '.';
        buf[pos++] = i < n ? digits[i] : '0';
    }
    buf[pos] = '\0';
}

static void param_info_cb(proto_t *proto)
{
    host_param_info_t info;
    char numbers[4][64];
    char buffer[SOCKET_MSG_BUFFER_SIZE];
    int resp;

    memset(&info, 0, sizeof(info));
    if (g_plugin_info && g_plugin_info->param_info)
        resp = g_plugin_info->param_info(atoi(proto->list[1]), proto->list[2], &info);
    else
        resp = ERR_INVALID_OPERATION;

    if (resp < 0)
    {
        protocol_response_int(resp, proto);
        return;
    }

    format_number(numbers[0], sizeof(numbers[0]), info.min);
    format_number(numbers[1], sizeof(numbers[1]), info.max);
    format_number(numbers[2], sizeof(numbers[2]), info.def);
    format_number(numbers[3], sizeof(numbers[3]), info.step);
    if (snprintf(buffer, sizeof(buffer), "resp 0 %s %s %s %s %s %s %s", info.unit, info.scale,
                 numbers[0], numbers[1], numbers[2], numbers[3], info.stable_symbol) >= (int)sizeof(buffer))
        protocol_response_int(ERR_INVALID_OPERATION, proto);
    else
        protocol_response(buffer, proto);
}


/*
************************************************************************************************************************
*           GLOBAL FUNCTIONS
************************************************************************************************************************
*/

void host_dispatch_register(const host_backend_t *backend)
{
    g_backend = backend;
    host_curve_set_backend(backend);

    protocol_add_command(EFFECT_ADD, add_cb);
    protocol_add_command(EFFECT_REMOVE, remove_cb);
    protocol_add_command(EFFECT_PRESET_LOAD, preset_load_cb);
    protocol_add_command(EFFECT_CONNECT, connect_cb);
    protocol_add_command(EFFECT_DISCONNECT, disconnect_cb);
    protocol_add_command(EFFECT_BYPASS, bypass_cb);
    protocol_add_command(EFFECT_PARAM_SET, param_set_cb);
    protocol_add_command(EFFECT_PARAM_GET, param_get_cb);
    protocol_add_command(OMX_VERB_PARAM_GET_MANY_FMT, param_get_many_cb);
    protocol_add_command(OMX_VERB_PARAM_SET_MANY_FMT, param_set_many_cb);
    protocol_add_command(STATE_LOAD, state_load_cb);
    protocol_add_command(STATE_SAVE, state_save_cb);
}

void host_dispatch_register_monitor_output(int (*monitor_output)(int instance, const char *symbol))
{
    g_monitor_output = monitor_output;

    protocol_add_command(MONITOR_OUTPUT, monitor_output_cb);
}

void host_dispatch_register_monitor_output_off(int (*monitor_output_off)(int instance, const char *symbol))
{
    g_monitor_output_off = monitor_output_off;
    socket_session_end = monitors_end;

    protocol_add_command(OMX_VERB_MONITOR_OUTPUT_OFF_FMT, monitor_output_off_cb);
}

void host_dispatch_register_plugin_info(const host_plugin_info_t *info)
{
    g_plugin_info = info;

    protocol_add_command(TRACK_INFO, track_info_cb);
    protocol_add_command(REMOTE_PAGES, remote_pages_cb);
    protocol_add_command(REMOTE_PAGE_GET, remote_page_get_cb);
    protocol_add_command(PARAM_INFO, param_info_cb);
}

/* Every other command of mod-host.h but cpu_load, help and quit, which a host answers itself, answers
   ERR_INVALID_OPERATION, so a client that speaks the whole protocol to a host with only the backend table behind it
   never reads a grammar error. */
void host_dispatch_register_unsupported(void)
{
    static const char *const commands[] = {
        EFFECT_PRESET_SAVE, EFFECT_PRESET_SHOW, EFFECT_PARAM_MON, EFFECT_PATCH_GET, EFFECT_PATCH_SET,
        EFFECT_LICENSEE, EFFECT_SET_BPM, EFFECT_SET_BPB, MONITOR_ADDR_SET, MONITOR_OUTPUT, OMX_VERB_MONITOR_OUTPUT_OFF_FMT,
        MONITOR_MIDI_PROGRAM, MIDI_LEARN, MIDI_MAP, MIDI_UNMAP, CC_MAP, CC_VALUE_SET, CC_UNMAP, CV_MAP,
        CV_UNMAP, HMI_MAP, HMI_UNMAP, LOAD_COMMANDS, SAVE_COMMANDS, BUNDLE_ADD, BUNDLE_REMOVE,
        STATE_TMPDIR, FEATURE_ENABLE, TRANSPORT, TRANSPORT_SYNC, SHOW_EXTERNAL_UI, OUTPUT_DATA_READY,
        TRACK_INFO, REMOTE_PAGES, REMOTE_PAGE_GET, PARAM_INFO, OMX_VERB_CURVE_BIND_FMT, OMX_VERB_CURVE_POINTS_FMT,
        OMX_VERB_HIDE_EXTERNAL_UI_FMT,
        NULL
    };
    const char *const *command;

    for (command = commands; *command; command++)
        protocol_add_command(*command, host_dispatch_unsupported_cb);
}

void host_dispatch_unsupported_cb(proto_t *proto)
{
    protocol_response_int(ERR_INVALID_OPERATION, proto);
}

/** the feedback line output_set, its value with a decimal point (dispatch.h)
 * PRE: symbol is not NULL.
 * POST: -1 when nothing was sent whole, else a positive number. */
int host_dispatch_output_set(int instance, const char *symbol, float value)
{
    char buffer[SOCKET_MSG_BUFFER_SIZE];
    int len, sent;

    assert(symbol);
    len = phd_number_print(buffer, sizeof(buffer), OUTPUT_SET, instance, symbol, value);
    if (len < 0 || len >= (int)sizeof(buffer))
        return -1;

    sent = socket_send_feedback(buffer);
    assert(sent == -1 || sent > 0);
    return sent;
}

int host_dispatch_remote_pages_changed(int instance)
{
    char buffer[64];

    snprintf(buffer, sizeof(buffer), REMOTE_PAGES_CHANGED, instance);
    return socket_send_feedback(buffer);
}
