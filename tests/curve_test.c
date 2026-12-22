/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of plugin-hostd-protocol.
 *
 * The curve verbs (doc/protocol.md, Curves), through the library's own server on a real TCP socket, over a backend
 * whose parameters the test sets:
 *   - curve_points answers omx_curve_points over the values param_get reads and the rate the host gives, bit for bit
 *     as the reply writes them, for an EQ and a compressor; a value changed is read on the next curve_points;
 *   - a 32-band binding sent in three lines answers as the one request it makes;
 *   - a term of a role and index already bound replaces it, a line of another kind or family starts the binding again,
 *     clear drops it, and remove drops every binding of its instance (remove -1 every binding);
 *   - every term is checked before any is kept: a line refused keeps nothing of it;
 *   - each refusal by its code, and a malformed line of each shape -902;
 *   - a host that does not register the curve verbs answers both -902.
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */

#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <omx-dsp/curve.h>

#include <plugin-hostd-protocol/backend.h>
#include <plugin-hostd-protocol/surface.h>
#include <plugin-hostd-protocol/dispatch.h>
#include <plugin-hostd-protocol/errors.h>
#include <plugin-hostd-protocol/commands.h>
#include <plugin-hostd-protocol/socket.h>

#include "test-client.h"

#define CURVE_PORT_DEFAULT 15596
#define CURVE_RATE 96000.0
#define REPLY_MAX 8192

static int g_failures;
static volatile int g_running = 1;

/* instance 3 and instance 4 each have the parameters p0 .. p199; instance 3 runs at 96 kHz, 4 at 48 kHz */
#define PARAMS 200
static float g_params[2][PARAMS];

static float *param_of(int instance, const char *symbol, int *code)
{
    int n;
    char tail;

    *code = instance != 3 && instance != 4 ? ERR_INSTANCE_NON_EXISTS : SUCCESS;
    if (*code == SUCCESS && sscanf(symbol, "p%d%c", &n, &tail) == 1 && n >= 0 && n < PARAMS)
        return &g_params[instance - 3][n];
    if (*code == SUCCESS)
        *code = ERR_HOST_INVALID_PARAM_SYMBOL;
    return NULL;
}

static int b_param_get(int instance, const char *symbol, float *value)
{
    int code;
    float *p = param_of(instance, symbol, &code);

    if (p)
        *value = *p;
    return code;
}

static int b_param_set(int instance, const char *symbol, float value)
{
    int code;
    float *p = param_of(instance, symbol, &code);

    if (p)
        *p = value;
    return code;
}

static int g_removable = 1;
static int b_remove(int instance)
{
    return (instance == 3 || instance == 4 || instance == -1) && g_removable ? SUCCESS : ERR_INSTANCE_NON_EXISTS;
}

static int b_sample_rate(int instance, double *rate)
{
    if (instance != 3 && instance != 4)
        return ERR_INSTANCE_NON_EXISTS;
    *rate = instance == 3 ? CURVE_RATE : 48000.0;
    return SUCCESS;
}

/* p30 (instance 4, display 4's band_freq) is a corrector's band; every other symbol carries no origin */
static int b_param_origin(int instance, const char *symbol, int *origin)
{
    *origin = instance == 4 && strcmp(symbol, "p30") == 0 ? OMX_CURVE_ORIGINS_FBS_FIXED : OMX_CURVE_ORIGINS_USER;
    return SUCCESS;
}

static const host_backend_t g_backend = { .remove = b_remove, .param_set = b_param_set, .param_get = b_param_get,
                                           .param_origin = b_param_origin };
static const host_curve_t g_curve = { .sample_rate = b_sample_rate };

static void *server_thread(void *arg)
{
    (void)arg;
    while (g_running)
        socket_run(0);
    return NULL;
}

static void expect(conn_t *c, const char *what, const char *command, const char *want)
{
    static char got[REPLY_MAX];

    exchange(c, command, got, sizeof(got));
    if (strcmp(got, want) != 0)
    {
        printf("FAIL %s '%.120s': got '%.200s', want '%.200s'\n", what, command, got, want);
        g_failures++;
        return;
    }
    printf("ok   %s '%.80s' -> '%.80s'\n", what, command, got);
}

/* x to four significant digits, the way the verb writes it */
static void write_x(char *xs, size_t size, double x)
{
    int decimals = x == 0.0 ? -1 : 3 - (int)floor(log10(fabs(x)));
    double xv = x;

    if (decimals < 0 && x != 0.0)
        xv = round(x / pow(10.0, -decimals)) * pow(10.0, -decimals), decimals = 0;
    if (x == 0.0)
        snprintf(xs, size, "0");
    else
        snprintf(xs, size, "%.*f", decimals, xv);
}

/* the reply curve_points must give: omx_curve_points_marked over the request, written as the verb writes it: the count,
   the marks as one word (each <freq>,<depth>,<q>,<origin> joined by ';', or PHD_WORD_NONE), each point, then, when the
   request is a delay's, `stems <count> <t>,<level>,<shade>,<leg> ...` */
static void reply_of(const struct omx_curve_request *rq, char *out, size_t size)
{
    double x[OMX_CURVE_POINTS_MAX], y[OMX_CURVE_POINTS_MAX];
    struct omx_curve_stem stems[OMX_CURVE_TAPS_MAX];
    struct omx_curve_mark marks[OMX_CURVE_BANDS_MAX];
    struct omx_curve_extra ex;
    int code = -1;
    uint32_t n;
    size_t pos;

    memset(&ex, 0, sizeof(ex));
    ex.stems = stems;
    ex.stem_room = OMX_CURVE_TAPS_MAX;
    ex.marks = marks;
    ex.mark_room = OMX_CURVE_BANDS_MAX;
    n = omx_curve_points_marked(rq, x, y, OMX_CURVE_POINTS_MAX, &ex, &code);
    if (code != OMX_CURVE_OK)
    {
        snprintf(out, size, "omx_curve_points code %d", code);
        return;
    }
    pos = (size_t)snprintf(out, size, "resp 0 %u ", n);
    if (ex.nmarks == 0)
        pos += (size_t)snprintf(out + pos, size - pos, "%s", PHD_WORD_NONE);
    for (uint32_t i = 0; i < ex.nmarks; i++)
    {
        char xs[32];
        const struct omx_curve_mark *m = &ex.marks[i];

        write_x(xs, sizeof(xs), m->freq_hz);
        pos += (size_t)snprintf(out + pos, size - pos, "%s%s,%.2f,%.2f,%s", i ? ";" : "", xs,
                                fabs(m->depth_db) < 0.005 ? 0.0 : m->depth_db, m->q, OMX_CURVE_ORIGIN_WORDS[m->origin]);
    }
    for (uint32_t i = 0; i < n; i++)
    {
        char xs[32];

        write_x(xs, sizeof(xs), x[i]);
        pos += (size_t)snprintf(out + pos, size - pos, " %s,%.2f", xs, fabs(y[i]) < 0.005 ? 0.0 : y[i]);
    }
    if (ex.nstems)
    {
        pos += (size_t)snprintf(out + pos, size - pos, " stems %u", ex.nstems);
        for (uint32_t i = 0; i < ex.nstems; i++)
        {
            char xs[32];

            write_x(xs, sizeof(xs), stems[i].t_ms);
            pos += (size_t)snprintf(out + pos, size - pos, " %s,%.2f,%.3f,%s", xs,
                                    fabs(stems[i].level_db) < 0.005 ? 0.0 : stems[i].level_db, stems[i].shade,
                                    OMX_CURVE_LEG_WORDS[stems[i].leg]);
        }
    }
}

/* the marks word of a curve_points reply, the third, spelt out here and not by reply_of(): what a reader of the wire sees */
static void expect_marks(conn_t *c, const char *what, const char *command, const char *want)
{
    static char got[REPLY_MAX];
    char word[REPLY_MAX];

    exchange(c, command, got, sizeof(got));
    if (sscanf(got, "resp 0 %*u %s", word) != 1 || strcmp(word, want) != 0)
    {
        printf("FAIL %s '%.120s': got '%.200s', want its marks '%s'\n", what, command, got, want);
        g_failures++;
        return;
    }
    printf("ok   %s '%.80s' -> marks '%s'\n", what, command, word);
}

static void expect_curve(conn_t *c, const char *what, const char *command, const struct omx_curve_request *rq)
{
    static char want[REPLY_MAX];

    reply_of(rq, want, sizeof(want));
    expect(c, what, command, want);
}

static void set(int instance, int n, float v)
{
    g_params[instance - 3][n] = v;
}

int main(void)
{
    const char *env = getenv("CURVE_PORT");
    static char line[REPLY_MAX], got[REPLY_MAX];
    pthread_t thread;
    conn_t c;
    size_t pos;
    int b, k;

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    g_port = env ? atoi(env) : CURVE_PORT_DEFAULT;
    if (socket_start(g_port, g_port + 1, 8192) != 0)
    {
        printf("FAIL socket_start on ports %d and %d\n", g_port, g_port + 1);
        return 1;
    }
    socket_set_receive_cb(protocol_parse);
    pthread_create(&thread, NULL, server_thread, NULL);

    /* -- a host that does not register the curve verbs */
    protocol_remove_commands();
    host_dispatch_register(&g_backend);
    host_dispatch_register_unsupported();
    c = open_session();
    expect(&c, "no curve hook", "curve_bind 3 0 transfer_curve dynamics threshold=p0:dB ratio=p1:ratio", "resp -902");
    expect(&c, "no curve hook", "curve_points 3 0 8", "resp -902");
    close_session(&c);

    protocol_remove_commands();
    host_dispatch_register(&g_backend);
    host_dispatch_register_curve(&g_curve);
    host_dispatch_register_unsupported();
    c = open_session();

    /* -- a compressor: the reply is omx_curve_points over the values param_get reads, at the instance's rate */
    set(3, 0, -18.5f), set(3, 1, 4.0f), set(3, 2, 6.0f), set(3, 3, 2.5f);
    expect(&c, "bind a compressor", "curve_bind 3 0 transfer_curve dynamics threshold=p0:dBFS ratio=p1:ratio knee=p2:dB makeup=p3:dB", "resp 0");
    {
        struct omx_curve_term t[] = {
            {OMX_CURVE_ROLES_THRESHOLD, 0, -18.5f, OMX_CURVE_UNITS_DBFS, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_RATIO, 0, 4.0f, OMX_CURVE_UNITS_RATIO, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_KNEE, 0, 6.0f, OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_MAKEUP, 0, 2.5f, OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
        };
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_TRANSFER_CURVE, OMX_CURVE_FAMILIES_DYNAMICS, CURVE_RATE, 41u, 0, 0, 0, t, 4u, 0, 0.0};
        expect_curve(&c, "compressor points", "curve_points 3 0 41", &rq);
        /* a value changed on the instance is the one the next curve_points reads */
        set(3, 1, 2.0f);
        t[1].value = 2.0f;
        expect_curve(&c, "the ratio as the instance holds it now", "curve_points 3 0 41", &rq);
        rq.points = OMX_CURVE_POINTS_MAX;
        expect_curve(&c, "the most points", "curve_points 3 0 256", &rq);
        /* a term of a bound role replaces it */
        set(3, 4, -30.0f);
        expect(&c, "rebind the threshold", "curve_bind 3 0 transfer_curve dynamics threshold=p4:dB", "resp 0");
        t[0].value = -30.0f;
        t[0].unit = OMX_CURVE_UNITS_DB;
        rq.points = 9u;
        expect_curve(&c, "the threshold replaced, the rest kept", "curve_points 3 0 9", &rq);
    }

    /* -- an EQ with a band_type: the shape its value selects, the rate of instance 4 (48 kHz) */
    set(4, 0, 2.0f), set(4, 1, 1000.0f), set(4, 2, 2.0f), set(4, 3, 1.0f), set(4, 4, 1.0f);
    set(4, 5, 0.12f), set(4, 6, 24.0f);
    expect(&c, "bind an EQ",
           "curve_bind 4 1 eq_response eq band_type.0=p0@off|peaking|lowShelf|highShelf band_freq.0=p1:Hz band_gain.0=p2:coef "
           "band_q.0=p3:oct band_on.0=p4 hpf_freq=p5:kHz hpf_slope=p6:dB", "resp 0");
    {
        struct omx_curve_term t[] = {
            {OMX_CURVE_ROLES_BAND_TYPE, 0, 2.0f, OMX_CURVE_UNITS_NONE, OMX_CURVE_SHAPES_LOW_SHELF, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_FREQ, 0, 1000.0f, OMX_CURVE_UNITS_HZ, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_GAIN, 0, 2.0f, OMX_CURVE_UNITS_COEF, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_Q, 0, 1.0f, OMX_CURVE_UNITS_OCT, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_ON, 0, 1.0f, OMX_CURVE_UNITS_NONE, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_HPF_FREQ, 0, 0.12f, OMX_CURVE_UNITS_KHZ, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_HPF_SLOPE, 0, 24.0f, OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
        };
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_EQ_RESPONSE, OMX_CURVE_FAMILIES_EQ, 48000.0, 64u, 0, 0, 0, t, 7u, 0, 0.0};
        expect_curve(&c, "EQ points", "curve_points 4 1 64", &rq);
        set(4, 0, 1.0f);
        t[0].value = 1.0f;
        t[0].shape = OMX_CURVE_SHAPES_PEAKING;
        expect_curve(&c, "the band_type's value picks the peaking band", "curve_points 4 1 64", &rq);
        /* 256 points with three sections drawn: 256 - 9 grid points fit, one more does not */
        rq.points = OMX_CURVE_POINTS_MAX - 9u;
        expect_curve(&c, "247 grid points and nine anchors", "curve_points 4 1 247", &rq);
        expect(&c, "248 grid points and nine anchors", "curve_points 4 1 248", "resp -539");
        set(4, 0, 0.0f);
        t[0].value = 0.0f;
        t[0].shape = OMX_CURVE_SHAPES_OFF;
        rq.points = 248u;
        expect_curve(&c, "the band switched off by its type: the high-pass's six anchors only", "curve_points 4 1 248", &rq);
        set(4, 0, 7.0f);
        t[0].value = 7.0f;
        t[0].shape = OMX_CURVE_SHAPES_UNSHAPED;
        rq.points = 64u;
        expect_curve(&c, "a choice value past the shapes is a band not drawn (the high-pass alone)", "curve_points 4 1 64", &rq);
        set(4, 0, 1.0f);
        set(4, 6, 18.0f);
        expect(&c, "an 18 dBPerOct head filter", "curve_points 4 1 64", "resp -536");
        set(4, 6, 24.0f);
        set(4, 2, NAN);
        expect(&c, "a gain that is not a number", "curve_points 4 1 64", "resp -542");
        set(4, 2, 2.0f);
    }

    /* -- a band a corrector planted (param_origin names it) draws a mark; one it did not names none */
    set(4, 30, 1000.0f), set(4, 31, 6.0f), set(4, 32, 2.0f);
    expect(&c, "bind a band a corrector planted",
           "curve_bind 4 4 eq_response eq band_freq.0=p30:Hz@peaking band_gain.0=p31:dB band_q.0=p32", "resp 0");
    {
        struct omx_curve_term t[] = {
            {OMX_CURVE_ROLES_BAND_FREQ, 0, 1000.0f, OMX_CURVE_UNITS_HZ, OMX_CURVE_SHAPES_PEAKING, OMX_CURVE_ORIGINS_FBS_FIXED},
            {OMX_CURVE_ROLES_BAND_GAIN, 0, 6.0f, OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_Q, 0, 2.0f, OMX_CURVE_UNITS_NONE, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
        };
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_EQ_RESPONSE, OMX_CURVE_FAMILIES_EQ, 48000.0, 40u, 0, 0, 0, t, 3u, 0, 0.0};
        expect_curve(&c, "the corrector's band marked", "curve_points 4 4 40", &rq);
        expect_marks(&c, "the corrector's band, as the wire spells it", "curve_points 4 4 40", "1000,6.00,2.00,fbs-fixed");
        set(4, 30, 2000.0f);
        t[0].value = 2000.0f;
        expect_curve(&c, "the mark follows the band's frequency", "curve_points 4 4 40", &rq);
    }
    set(4, 33, 500.0f);
    expect(&c, "bind a band on p33: param_origin names it none",
           "curve_bind 4 5 eq_response eq band_freq.0=p33:Hz@peaking band_gain.0=p31:dB band_q.0=p32", "resp 0");
    {
        struct omx_curve_term t[] = {
            {OMX_CURVE_ROLES_BAND_FREQ, 0, 500.0f, OMX_CURVE_UNITS_HZ, OMX_CURVE_SHAPES_PEAKING, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_GAIN, 0, 6.0f, OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_Q, 0, 2.0f, OMX_CURVE_UNITS_NONE, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
        };
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_EQ_RESPONSE, OMX_CURVE_FAMILIES_EQ, 48000.0, 40u, 0, 0, 0, t, 3u, 0, 0.0};
        expect_curve(&c, "a plugin's own band draws no mark", "curve_points 4 5 40", &rq);
        expect_marks(&c, "no mark, as the wire spells it", "curve_points 4 5 40", "-");
    }

    /* -- a head filter's slope from its declared enumeration: the choice value picks the dB per octave */
    set(4, 20, 1000.0f), set(4, 21, 100.0f), set(4, 22, 1.0f);
    expect(&c, "bind a high-pass whose slope is a choice of 12 or 24",
           "curve_bind 4 2 eq_response eq band_freq.0=p20:Hz@peaking band_gain.0=p0:dB band_q.0=p3 hpf_freq=p21:Hz hpf_slope=p22@12|24", "resp 0");
    {
        set(4, 0, 2.0f), set(4, 3, 1.0f);
        struct omx_curve_term t[] = {
            {OMX_CURVE_ROLES_BAND_FREQ, 0, 1000.0f, OMX_CURVE_UNITS_HZ, OMX_CURVE_SHAPES_PEAKING, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_GAIN, 0, 2.0f, OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_BAND_Q, 0, 1.0f, OMX_CURVE_UNITS_NONE, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_HPF_FREQ, 0, 100.0f, OMX_CURVE_UNITS_HZ, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_HPF_SLOPE, 0, 24.0, OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
        };
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_EQ_RESPONSE, OMX_CURVE_FAMILIES_EQ, 48000.0, 40u, 0, 0, 0, t, 5u, 0, 0.0};
        expect_curve(&c, "choice 1 of 12|24 is 24 dB per octave", "curve_points 4 2 40", &rq);
        set(4, 22, 0.0f);
        t[4].value = 12.0;
        expect_curve(&c, "choice 0 of 12|24 is 12 dB per octave", "curve_points 4 2 40", &rq);
        set(4, 22, 2.0f);
        expect(&c, "a choice past the enumeration is no slope", "curve_points 4 2 40", "resp -537");
        expect(&c, "a slope with no enumeration and no dB unit", "curve_bind 4 3 eq_response eq hpf_freq=p21:Hz hpf_slope=p22", "resp 0");
        expect(&c, "is term-missing", "curve_points 4 3 40", "resp -537");
        expect(&c, "a slope enumeration of no number", "curve_bind 4 3 eq_response eq hpf_slope=p22@12|x", "resp -902");
        expect(&c, "a shape word on a slope", "curve_bind 4 3 eq_response eq hpf_slope=p22@peaking", "resp -902");
        set(4, 22, 1.0f);
    }

    /* -- a 32-band binding in three lines answers as the one request it makes */
    {
        static struct omx_curve_term t[160];
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_EQ_RESPONSE, OMX_CURVE_FAMILIES_EQ, CURVE_RATE, 32u, 0, 0, 0, t, 0u, 0, 0.0};
        for (b = 0; b < 32; b++)
        {
            set(3, 10 + 4 * b, 25.0f * powf(2.0f, (float)b / 3.2f));
            set(3, 11 + 4 * b, (float)((b * 7) % 25 - 12));
            set(3, 12 + 4 * b, 0.5f + (float)(b % 6));
            set(3, 13 + 4 * b, (float)(b % 3));
        }
        for (k = 0; k < 3; k++)
        {
            pos = (size_t)snprintf(line, sizeof(line), "curve_bind 3 2 eq_response eq");
            for (b = k * 11; b < 32 && b < (k + 1) * 11; b++)
                pos += (size_t)snprintf(line + pos, sizeof(line) - pos,
                                        " band_freq.%d=p%d:Hz band_gain.%d=p%d:dB band_q.%d=p%d band_type.%d=p%d@peaking|lowShelf|highShelf",
                                        b, 10 + 4 * b, b, 11 + 4 * b, b, 12 + 4 * b, b, 13 + 4 * b);
            expect(&c, "a third of a 32-band binding", line, "resp 0");
        }
        for (b = 0; b < 32; b++)
        {
            const int sh[3] = {OMX_CURVE_SHAPES_PEAKING, OMX_CURVE_SHAPES_LOW_SHELF, OMX_CURVE_SHAPES_HIGH_SHELF};
            t[rq.nterms++] = (struct omx_curve_term){OMX_CURVE_ROLES_BAND_FREQ, (uint32_t)b, g_params[0][10 + 4 * b], OMX_CURVE_UNITS_HZ, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER};
            t[rq.nterms++] = (struct omx_curve_term){OMX_CURVE_ROLES_BAND_GAIN, (uint32_t)b, g_params[0][11 + 4 * b], OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER};
            t[rq.nterms++] = (struct omx_curve_term){OMX_CURVE_ROLES_BAND_Q, (uint32_t)b, g_params[0][12 + 4 * b], OMX_CURVE_UNITS_NONE, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER};
            t[rq.nterms++] = (struct omx_curve_term){OMX_CURVE_ROLES_BAND_TYPE, (uint32_t)b, g_params[0][13 + 4 * b], OMX_CURVE_UNITS_NONE, sh[b % 3], OMX_CURVE_ORIGINS_USER};
        }
        expect_curve(&c, "a 32-band EQ, bound in three lines", "curve_points 3 2 32", &rq);
        expect(&c, "32 bands: 256 - 96 grid points fit, one more does not", "curve_points 3 2 161", "resp -539");
        /* the compressor of display 0 is still there beside it */
        exchange(&c, "curve_points 3 0 9", got, sizeof(got));
        if (strncmp(got, "resp 0 9 ", 9) != 0)
            printf("FAIL another display's binding: got '%.80s'\n", got), g_failures++;
        else
            printf("ok   another display's binding is kept beside it\n");
    }

    /* -- a line of another kind or family starts the binding again; clear drops it */
    expect(&c, "a gate where the compressor was", "curve_bind 3 0 transfer_curve gate threshold=p4:dB range=p5:dB", "resp 0");
    expect(&c, "the compressor's ratio is not the gate's", "curve_points 3 0 9", "resp -537");
    set(3, 7, 3.0f);
    expect(&c, "the gate's ratio", "curve_bind 3 0 transfer_curve gate ratio=p7:coef", "resp 0");
    exchange(&c, "curve_points 3 0 9", got, sizeof(got));
    if (strncmp(got, "resp 0 9 - -80.00,", 18) != 0)
        printf("FAIL the gate draws: got '%.80s'\n", got), g_failures++;
    else
        printf("ok   the gate draws once its terms are bound: '%.60s'\n", got);
    expect(&c, "clear", "curve_bind 3 0 clear", "resp 0");
    expect(&c, "cleared", "curve_points 3 0 9", "resp -537");
    expect(&c, "clear an unbound display", "curve_bind 3 5 clear", "resp 0");

    /* -- every term checked before any is kept */
    expect(&c, "bind", "curve_bind 3 0 transfer_curve dynamics threshold=p0:dB ratio=p1:ratio", "resp 0");
    expect(&c, "a refused term in the line", "curve_bind 3 0 transfer_curve dynamics threshold=p4:dB ratio=nope:ratio", "resp -103");
    set(3, 0, -10.0f), set(3, 1, 4.0f);
    {
        struct omx_curve_term t[] = {
            {OMX_CURVE_ROLES_THRESHOLD, 0, -10.0f, OMX_CURVE_UNITS_DB, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_RATIO, 0, 4.0f, OMX_CURVE_UNITS_RATIO, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
        };
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_TRANSFER_CURVE, OMX_CURVE_FAMILIES_DYNAMICS, CURVE_RATE, 5u, 0, 0, 0, t, 2u, 0, 0.0};
        expect_curve(&c, "the refused line kept nothing: p0 is still the threshold", "curve_points 3 0 5", &rq);
    }

    /* -- a time_response (omx-dsp 0.32): a reverb's decay envelope as points, a delay's taps as stems */
    set(4, 0, 0.5f), set(4, 1, 0.3f), set(4, 2, 1.0f), set(4, 3, 20.0f);
    expect(&c, "bind a reverb", "curve_bind 4 0 time_response reverb size=p0:coef mix=p1:coef algorithm=p2:none predelay=p3:ms", "resp 0");
    {
        struct omx_curve_term t[] = {
            {OMX_CURVE_ROLES_SIZE, 0, 0.5f, OMX_CURVE_UNITS_COEF, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_MIX, 0, 0.3f, OMX_CURVE_UNITS_COEF, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_ALGORITHM, 0, 1.0f, OMX_CURVE_UNITS_NONE, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_PREDELAY, 0, 20.0f, OMX_CURVE_UNITS_MS, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
        };
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_TIME_RESPONSE, OMX_CURVE_FAMILIES_REVERB, 48000.0, 32u, 0, 0, 0, t, 4u, 0, 0.0};
        expect_curve(&c, "the reverb's decay envelope", "curve_points 4 0 32", &rq);
        set(4, 1, 0.0f);
        t[1].value = 0.0f;
        expect_curve(&c, "a reverb at mix 0 draws nothing", "curve_points 4 0 32", &rq);
        expect(&c, "a reverb at mix 0", "curve_points 4 0 32", "resp 0 0 -");
    }
    set(3, 10, 250.0f), set(3, 11, 0.5f), set(3, 12, 0.3f), set(3, 13, 0.4f), set(3, 14, 1.0f), set(3, 15, 0.0f);
    expect(&c, "bind a delay", "curve_bind 3 1 time_response delay time=p10:ms feedback=p11:coef tone=p12:coef mix=p13:coef pingpong=p14:none sync=p15:none", "resp 0");
    {
        struct omx_curve_term t[] = {
            {OMX_CURVE_ROLES_TIME, 0, 250.0f, OMX_CURVE_UNITS_MS, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_FEEDBACK, 0, 0.5f, OMX_CURVE_UNITS_COEF, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_TONE, 0, 0.3f, OMX_CURVE_UNITS_COEF, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_MIX, 0, 0.4f, OMX_CURVE_UNITS_COEF, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_PINGPONG, 0, 1.0f, OMX_CURVE_UNITS_NONE, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
            {OMX_CURVE_ROLES_SYNC, 0, 0.0f, OMX_CURVE_UNITS_NONE, OMX_CURVE_NO_SHAPE, OMX_CURVE_ORIGINS_USER},
        };
        struct omx_curve_request rq = {OMX_CURVE_DISPLAYS_TIME_RESPONSE, OMX_CURVE_FAMILIES_DELAY, CURVE_RATE, 8u, 0, 0, 0, t, 6u, 0, 0.0};
        expect_curve(&c, "the delay's taps, ping-pong across the legs", "curve_points 3 1 8", &rq);
        set(3, 15, 1.0f);
        /* a synced delay needs the host's tempo, which this library is not given: a tempo is never guessed */
        expect(&c, "a synced delay has no tempo", "curve_points 3 1 8", "resp -537");
    }
    /* each display kind takes the families its model draws, and no other */
    expect(&c, "a time response of an EQ", "curve_bind 3 2 time_response eq band_freq.0=p0:Hz", "resp -536");
    expect(&c, "a time response of a compressor", "curve_bind 3 2 time_response dynamics threshold=p0:dB", "resp -536");
    expect(&c, "a transfer curve of a delay", "curve_bind 3 2 transfer_curve delay time=p10:ms", "resp -536");
    expect(&c, "an EQ response of a reverb", "curve_bind 3 2 eq_response reverb size=p0:coef", "resp -536");
    expect(&c, "a time role in a unit it does not take", "curve_bind 3 2 time_response delay time=p10:Hz", "resp -538");

    /* -- each refusal by its code */
    expect(&c, "no such instance", "curve_bind 9 0 transfer_curve dynamics threshold=p0:dB", "resp -3");
    expect(&c, "no such instance", "curve_points 9 0 9", "resp -3");
    expect(&c, "no such instance", "curve_bind 9 0 clear", "resp -3");
    expect(&c, "no such symbol", "curve_bind 3 0 transfer_curve dynamics threshold=nope:dB", "resp -103");
    expect(&c, "a time family on a transfer curve", "curve_bind 3 0 transfer_curve reverb threshold=p0:dB", "resp -536");
    expect(&c, "an EQ family on a transfer curve", "curve_bind 3 0 transfer_curve eq threshold=p0:dB", "resp -536");
    expect(&c, "a dynamics family on an EQ response", "curve_bind 3 0 eq_response dynamics band_freq=p0:Hz", "resp -536");
    expect(&c, "a unit the role does not take", "curve_bind 3 0 transfer_curve dynamics threshold=p0:Hz", "resp -538");
    expect(&c, "a unit no role takes", "curve_bind 3 0 transfer_curve dynamics threshold=p0:furlong", "resp -538");
    expect(&c, "the standard ids Hz and dB", "curve_bind 3 2 eq_response eq band_freq.0=p10:Hz band_gain.0=p11:dB", "resp 0");
    expect(&c, "the old spelling hz is no standard id", "curve_bind 3 2 eq_response eq band_freq.0=p10:hz band_gain.0=p11:dB", "resp -538");
    expect(&c, "the old spelling db is no standard id", "curve_bind 3 2 eq_response eq band_freq.0=p10:Hz band_gain.0=p11:db", "resp -538");
    expect(&c, "no unit where the role needs one", "curve_bind 3 0 transfer_curve dynamics threshold=p0", "resp -538");
    expect(&c, "no binding", "curve_points 3 7 9", "resp -537");
    expect(&c, "one point", "curve_points 3 0 1", "resp -539");
    expect(&c, "257 points", "curve_points 3 0 257", "resp -539");
    /* a malformed line of each shape */
    expect(&c, "no kind", "curve_bind 3 0", "few arguments");
    expect(&c, "a kind the grammar does not take", "curve_bind 3 0 bar_graph dynamics threshold=p0:dB", "resp -902");
    expect(&c, "a kind and no term", "curve_bind 3 0 transfer_curve dynamics", "resp -902");
    expect(&c, "clear with more", "curve_bind 3 0 clear threshold=p0:dB", "resp -902");
    expect(&c, "a term with no =", "curve_bind 3 0 transfer_curve dynamics threshold", "resp -902");
    expect(&c, "a role the curve does not read", "curve_bind 3 0 transfer_curve dynamics attack=p0:ms", "resp -902");
    expect(&c, "an index that is not a number", "curve_bind 3 0 eq_response eq band_freq.x=p0:Hz", "resp -902");
    expect(&c, "an empty index", "curve_bind 3 0 eq_response eq band_freq.=p0:Hz", "resp -902");
    expect(&c, "no symbol", "curve_bind 3 0 transfer_curve dynamics threshold=", "resp -902");
    expect(&c, "a host's own control is a symbol: :db with no unit", "curve_bind 3 0 transfer_curve dynamics threshold=:db", "resp -538");
    expect(&c, "a host's own control the instance does not have", "curve_bind 3 0 transfer_curve dynamics threshold=:db:dB", "resp -103");
    expect(&c, "an empty unit", "curve_bind 3 0 transfer_curve dynamics threshold=p0:", "resp -902");
    expect(&c, "a shape on a role with none", "curve_bind 3 0 transfer_curve dynamics threshold=p0:dB@peaking", "resp -902");
    expect(&c, "two fixed shapes", "curve_bind 3 0 eq_response eq band_freq.0=p0:Hz@peaking|notch", "resp -902");
    expect(&c, "a shape the grammar does not take", "curve_bind 3 0 eq_response eq band_type.0=p0@peaking|wobble", "resp -902");
    expect(&c, "an empty shape", "curve_bind 3 0 eq_response eq band_type.0=p0@peaking||notch", "resp -902");
    expect(&c, "a character no symbol has", "curve_bind 3 0 transfer_curve dynamics threshold=p0/x:dB", "resp -902");
    expect(&c, "points that are no number", "curve_points 3 0 many", "resp -902");
    expect(&c, "an instance that is no number", "curve_bind 3x 0 transfer_curve dynamics threshold=p0:dB", "resp -902");
    expect(&c, "curve_points with too many words", "curve_points 3 0 9 1", "many arguments");

    /* -- remove drops every binding of its instance */
    expect(&c, "bind 3", "curve_bind 3 0 transfer_curve dynamics threshold=p0:dB ratio=p1:ratio", "resp 0");
    expect(&c, "bind 4", "curve_bind 4 0 transfer_curve dynamics threshold=p0:dB ratio=p1:ratio", "resp 0");
    expect(&c, "remove 3", "remove 3", "resp 0");
    expect(&c, "3's binding went with it", "curve_points 3 0 9", "resp -537");
    expect(&c, "3's other display went with it", "curve_points 3 2 32", "resp -537");
    exchange(&c, "curve_points 4 0 9", got, sizeof(got));
    if (strncmp(got, "resp 0 9 ", 9) != 0)
        printf("FAIL 4's binding stays: got '%.80s'\n", got), g_failures++;
    else
        printf("ok   4's binding stays when 3 is removed\n");
    g_removable = 0;
    expect(&c, "a refused remove", "remove 4", "resp -3");
    exchange(&c, "curve_points 4 0 9", got, sizeof(got));
    if (strncmp(got, "resp 0 9 ", 9) != 0)
        printf("FAIL a refused remove keeps the binding: got '%.80s'\n", got), g_failures++;
    else
        printf("ok   a refused remove keeps the binding\n");
    g_removable = 1;
    expect(&c, "remove every instance", "remove -1", "resp 0");
    expect(&c, "4's binding went with remove -1", "curve_points 4 0 9", "resp -537");
    close_session(&c);

    g_running = 0;
    printf("%s: %d failure(s)\n", g_failures ? "FAIL" : "ok", g_failures);
    return g_failures ? 1 : 0;
}
