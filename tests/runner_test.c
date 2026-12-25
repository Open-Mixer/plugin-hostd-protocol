/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of plugin-hostd-protocol.
 *
 * The scenario runner and "not found": a declared verb not required of the host under test (hello, which no host is
 * required to answer; worker_list, which only plugin-hostd is) is a verb that host does not serve, and the lines it
 * guards are skipped; a declared verb required of the host fails, and does not skip what it guards. With no host
 * named, a verb required of any host fails. A host answers from a fixed list here, so nothing but the runner is tested.
 *
 * The runner and "resp -902": a verb that is refused before it was ever answered is not served, and what it guards is
 * skipped; a verb that was answered before is served, and what it guards is sent. Then the reader without memory, a
 * command registered without memory and the exchange with a host that went away: each says -1. The Makefile links this test's malloc, realloc and strdup
 * through the __wrap_ functions below.
 *
 * The refusals are the demonstration, so they are ASSERTED, never printed as failures: the runner's output is captured
 * around each run, and each refusal the run expects ("FAIL '<line>': not found, and <verb> is required of <host>") is
 * an "ok   host <host>: refused ..." line; a run whose counts differ from what it expects prints the runner's lines as
 * they are, FAIL at column 0, and fails. RUNNER_TEST_SABOTAGE=unexpected-refusal makes plugin-hostd's run expect no
 * failure, so its refusal is unexpected and must fail (tests/runner-quiet.sh).
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

#include <plugin-hostd-protocol/commands.h>
#include <plugin-hostd-protocol/scenario.h>

static int g_failures;
static int g_sent_guarded;

/* the allocations until one fails, 0 for none; the allocator stays without memory for that one call */
static int g_allocations_left;

static int allocation_fails(void)
{
    return g_allocations_left > 0 && --g_allocations_left == 0;
}

void *__real_malloc(size_t size);
void *__real_realloc(void *old, size_t size);
char *__real_strdup(const char *text);
void *__wrap_malloc(size_t size) { return allocation_fails() ? NULL : __real_malloc(size); }
void *__wrap_realloc(void *old, size_t size) { return allocation_fails() ? NULL : __real_realloc(old, size); }
char *__wrap_strdup(const char *text) { return allocation_fails() ? NULL : __real_strdup(text); }

/* the host: it knows neither worker_list nor hello; it serves curve_points and refuses one line of it; it knows
   preset_save and does not serve it */
static int exchange(void *ctx, const char *command, char *reply, size_t size)
{
    (void)ctx;
    if (strcmp(command, "remove 3") == 0 || strcmp(command, "remove 4") == 0)
        g_sent_guarded++;
    if (strcmp(command, "curve_points 3 0 3") == 0 || strncmp(command, "remove", 6) == 0)
        snprintf(reply, size, "resp 0");
    else if (strncmp(command, "curve_points ", 13) == 0 || strncmp(command, "preset_save ", 12) == 0)
        snprintf(reply, size, "resp -902");
    else
        snprintf(reply, size, "not found");
    return 0;
}

/* the runner's stdout during one run, in a temporary file: the captured text, or NULL */
static char *captured_run(host_scenario_list_t *list, int *failures)
{
    FILE *tmp = tmpfile();
    int saved;
    long size;
    char *text;

    fflush(stdout);
    saved = dup(STDOUT_FILENO);
    if (!tmp || saved < 0 || dup2(fileno(tmp), STDOUT_FILENO) < 0)
    {
        *failures = host_scenario_run(list, exchange, NULL, NULL);
        if (tmp)
            fclose(tmp);
        if (saved >= 0)
            close(saved);
        return NULL;
    }
    *failures = host_scenario_run(list, exchange, NULL, NULL);
    fflush(stdout);
    dup2(saved, STDOUT_FILENO);
    close(saved);
    size = ftell(tmp);
    text = calloc(1, size > 0 ? (size_t)size + 1 : 1);
    if (text && size > 0)
    {
        rewind(tmp);
        if (fread(text, 1, (size_t)size, tmp) != (size_t)size)
            text[0] = '\0';
    }
    fclose(tmp);
    return text;
}

static void run(const char *path, const char *host, int want_failures, int want_guarded)
{
    host_scenario_list_t list;
    int failures;
    char refusal[160];
    char *text, *line, *next;
    int refused = 0;

    if (host_scenario_load(path, NULL, 0, &list) <= 0)
    {
        printf("FAIL cannot load %s\n", path);
        g_failures++;
        return;
    }
    host_scenario_set_host(host);
    g_sent_guarded = 0;
    text = captured_run(&list, &failures);
    host_scenario_free(&list);
    snprintf(refusal, sizeof(refusal), "FAIL 'worker_list': not found, and worker_list is required of %s",
             host ? host : "a host");
    if (failures != want_failures || g_sent_guarded != want_guarded)
    {
        /* not what the demonstration expects: the runner's lines as they are, FAIL at column 0 */
        if (text)
            fputs(text, stdout);
        printf("FAIL host %s: %d failures and %d guarded lines sent, want %d and %d\n", host ? host : "(none)",
               failures, g_sent_guarded, want_failures, want_guarded);
        free(text);
        g_failures++;
        return;
    }
    for (line = text; line && *line; line = next)
    {
        next = strchr(line, '\n');
        if (next)
            *next++ = '\0';
        else
            next = line + strlen(line);
        if (want_failures > 0 && strcmp(line, refusal) == 0)
        {
            printf("ok   host %s: refused %s\n", host ? host : "(none)", line + strlen("FAIL "));
            refused++;
        }
        else if (strncmp(line, "FAIL", 4) == 0)
        {
            printf("%s\n", line);
            printf("FAIL host %s: a failure the demonstration does not expect\n", host ? host : "(none)");
            g_failures++;
        }
        else
            printf("%s\n", line);
    }
    free(text);
    if (refused != want_failures)
    {
        printf("FAIL host %s: %d refusals named, want %d\n", host ? host : "(none)", refused, want_failures);
        g_failures++;
        return;
    }
    printf("ok   host %s: %d failures, %d guarded lines sent\n", host ? host : "(none)", failures, g_sent_guarded);
}

static void check(int cond, const char *what)
{
    printf("%s %s\n", cond ? "ok  " : "FAIL", what);
    if (!cond)
        g_failures++;
}

/* the scenarios in a new file, whose name goes to path: 0, or -1 when it cannot be written */
static int scenario_file(char *path, const char *scenarios)
{
    int fd = mkstemp(path);
    const int written = fd >= 0 && write(fd, scenarios, strlen(scenarios)) == (ssize_t)strlen(scenarios);

    if (fd >= 0)
        close(fd);
    if (!written)
    {
        printf("FAIL cannot write %s\n", path);
        g_failures++;
    }
    return written ? 0 : -1;
}

/* every allocation of the reader fails once: the file is refused and nothing is left behind (the address sanitizer
   counts it at the end); with none failing it is read. LONG is there more often than the first estimate of the text's
   length has room for, so the text grows on the way */
static void the_reader_without_memory(void)
{
    static const host_scenario_var_t vars[] = { { "LONG", "a value that is longer than its name" } };
    char path[] = "/tmp/runner-test-XXXXXX";
    host_scenario_list_t list;
    int k, n, refused = 0;

    if (scenario_file(path, "add $LONG$LONG$LONG$LONG$LONG$LONG$LONG$LONG$LONG 3 => resp 3\n@add remove 3 => resp 0\n") != 0)
        return;
    for (k = 1; k < 100; k++)
    {
        g_allocations_left = k;
        n = host_scenario_load(path, vars, 1, &list);
        if (g_allocations_left > 0)
            break;
        if (n != -1 || list.count != 0)
        {
            printf("FAIL allocation %d of the reader fails: it returns %d with %d lines, want -1 with none\n", k, n,
                   list.count);
            g_failures++;
            host_scenario_free(&list);
            break;
        }
        refused++;
    }
    /* six at the least: two commands, two replies, a guard and the growth */
    check(refused >= 6, "each allocation of the reader that fails refuses the file");
    check(g_allocations_left > 0 && n == 2, "with the memory it reads its two lines");
    g_allocations_left = 0;
    host_scenario_free(&list);
    unlink(path);
}

/* a command there is no memory for is not registered: the copy of its line fails first, then the list of its words */
static void a_command_without_memory(void)
{
    g_allocations_left = 1;
    check(protocol_add_command("remove %i", NULL) == -1, "a command whose line cannot be copied is not registered");
    g_allocations_left = 2;
    check(protocol_add_command("remove %i", NULL) == -1, "a command whose words have no list is not registered");
    g_allocations_left = 0;
    check(protocol_add_command("remove %i", NULL) == 0, "with the memory it is registered");
    protocol_remove_commands();
}

/* the exchange over a socket whose host went away says -1; a signal would end the program that runs the scenarios */
static void a_host_that_went_away(void)
{
    char reply[HOST_SCENARIO_REPLY_SIZE];
    int fd[2];

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fd) != 0)
    {
        check(0, "a pair of sockets");
        return;
    }
    close(fd[1]);
    check(host_scenario_socket_exchange(&fd[0], "remove 3", reply, sizeof(reply)) == -1,
          "a command to a host that went away is answered -1");
    close(fd[0]);
}

int main(void)
{
    char path[] = "/tmp/runner-test-XXXXXX", refusals[] = "/tmp/runner-test-XXXXXX";
    const char *sab = getenv("RUNNER_TEST_SABOTAGE");
    int sabotage = sab && strcmp(sab, "unexpected-refusal") == 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    if (scenario_file(path,
        "worker_list => resp 0 | not found\n"
        "@worker_list remove 3 => resp 0\n"
        "hello 1 => resp 0 1 | not found\n"
        "@hello remove 4 => resp 0\n") != 0)
        return 1;

    /* plugin-hostd is required to answer worker_list: a failure, and its guarded line is sent */
    run(path, "plugin-hostd", sabotage ? 0 : 1, 1);
    /* mod-host is not: worker_list and hello are verbs it does not serve, and both guarded lines are skipped */
    run(path, "mod-host", 0, 0);
    /* no host named: required of one host is required */
    run(path, NULL, 1, 1);
    unlink(path);

    /* curve_points was answered before one line of it is refused: remove 3 is sent. preset_save was not: remove 4 is
       skipped */
    if (scenario_file(refusals,
        "curve_points 3 0 3 => resp 0\n"
        "curve_points 3 0 x => resp -902\n"
        "@curve_points remove 3 => resp 0\n"
        "preset_save 3 a => resp -902\n"
        "@preset_save remove 4 => resp 0\n") == 0)
        run(refusals, "mod-host", 0, 1);
    unlink(refusals);

    the_reader_without_memory();
    a_command_without_memory();
    a_host_that_went_away();

    printf("%s\n", g_failures == 0 ? "runner ok" : "runner FAILED");
    return g_failures == 0 ? 0 : 1;
}
