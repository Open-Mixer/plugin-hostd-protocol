#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# hello and request tags (tests/hello_test.c), and the scenario runner's reading of "not found" (tests/runner_test.c):
# each arm breaks one rule in a scratch copy of the sources, and the test built over that copy must fail on each.
#
#   hello-sabotage.sh "<cc>" "<cflags>"
set -eu
cc=$1
cflags=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failed=0

# <what> <file> <the code, as sed matches it> <a mutant> [<test>, hello_test by default]
sabotage() {
    what=$1 file=$2 fixed=$3 mutant=$4 prog=${5:-hello_test}
    rm -rf "$work/tree"
    mkdir -p "$work/tree"
    cp -r src include tests "$work/tree/"
    grep -qF "$(printf '%s' "$fixed" | sed 's/\\//g')" "$work/tree/$file" || { echo "FAIL $what: the code is not in $file"; failed=1; return; }
    sed -i "s/$fixed/$mutant/" "$work/tree/$file"
    wrap=
    [ "$prog" = runner_test ] && wrap=$RUNNER_WRAP
    # shellcheck disable=SC2086
    (cd "$work/tree" && $cc $cflags -o "$prog" "tests/$prog.c" src/*.c $wrap -lpthread -lm) \
        || { echo "FAIL $what: the sabotaged tree does not build"; failed=1; return; }
    if (cd "$work/tree" && "./$prog") >"$work/log" 2>&1; then
        echo "FAIL $what: $prog passes"
        failed=1
    else
        echo "ok   $what: $prog fails ($(grep -m1 '^FAIL' "$work/log" | head -c 120))"
    fi
}

sabotage "a new connection keeps the grant" src/socket.c 'if (socket_session_start) socket_session_start();' ''
sabotage "a tag is read without the grant" src/protocol.c \
    "if (data\[0\] == '@' \&\& granted(OMX_PLUGIN_HOSTD_PROTOCOL_EXTENSIONS_TAGS))" "if (data[0] == '@' \&\& (granted(OMX_PLUGIN_HOSTD_PROTOCOL_EXTENSIONS_TAGS) || 1))"
sabotage "the answer drops the tag" src/protocol.c 'line = MALLOC(tag_size + 1 + size);' 'line = NULL;'
sabotage "hello grants what it was not asked for" src/protocol.c 'want\[i\] = 0;' 'want[i] = 1;'
sabotage "a refused hello drops the grant" src/protocol.c \
    'protocol_response_int(ERR_INVALID_OPERATION, proto);' 'memset(g_granted, 0, sizeof(g_granted)); protocol_response_int(ERR_INVALID_OPERATION, proto);'
sabotage "a tag takes an @" src/protocol.c "c == '.';" "c == '.' || c == '@';"
sabotage "an empty line is answered" src/protocol.c 'const int blank = data\[strspn(' 'const int blank = 0 \&\& data[strspn('
sabotage "a line whose first word is empty is not answered" src/protocol.c \
    'if (proto.list_count == 0 || blank)' 'if (proto.list_count == 0 || blank || !*data)'
sabotage "an error word without the grant" src/protocol.c \
    'if (granted(OMX_PLUGIN_HOSTD_PROTOCOL_EXTENSIONS_ERRORS))' 'if (granted(OMX_PLUGIN_HOSTD_PROTOCOL_EXTENSIONS_ERRORS) || 1)'
sabotage "an error word after a reply with values" src/protocol.c 'if (strcmp(bare, proto->response) != 0)' 'if (0)'
sabotage "a feedback line numbered without the grant" src/protocol.c \
    'if (!granted(OMX_PLUGIN_HOSTD_PROTOCOL_EXTENSIONS_SEQ))' 'if (0)'
sabotage "a hello that grants seq does not start again at 1" src/protocol.c \
    '(void)__atomic_exchange_n(\&g_seq, 0, __ATOMIC_SEQ_CST);' ''
sabotage "param_set_many sets before it checks" src/host-dispatch.c 'if (checked < SUCCESS)' 'if (0)'
sabotage "param_set_many sets nothing back" src/host-dispatch.c \
    'g_backend->param_set(instance, proto->list\[2 + 2 \* j\], held\[j\]);' ';'
sabotage "a required verb not found is a verb not served" src/host-scenario.c 'if (level == VERB_REQUIRED)' 'if (0)' \
    runner_test
sabotage "the host named is not read" src/host-scenario.c '(!g_host || strcmp(hosts\[h\], g_host) == 0)' '(!g_host || hosts[h] != NULL)' runner_test
sabotage "any not found is a verb not served" src/host-scenario.c \
    'level = strcmp(reply, "not found") == 0 ? verb_level(verb) : VERB_UNDECLARED;' \
    'level = strcmp(reply, "not found") == 0 ? ((void)verb_level(verb), VERB_NOT_REQUIRED) : VERB_UNDECLARED;' runner_test

sabotage "one refused line makes a served verb absent" src/host-scenario.c '!verb_was_answered(list, answered, i, verb))' \
    '((void)verb_was_answered(list, answered, i, verb), 1))' \
    runner_test
sabotage "a refused verb is never absent" src/host-scenario.c '!verb_was_answered(list, answered, i, verb))' \
    '((void)verb_was_answered(list, answered, i, verb), 0))' runner_test
sabotage "a line without its text is kept" src/host-scenario.c 'if (!sc->command || !sc->reply || (guard \&\& !sc->guard))' 'if (0)' \
    runner_test
# only LeakSanitizer sees this one: where it is switched off (an emulated build, whose ptrace it cannot use), the arm is said not judged
case ":${ASAN_OPTIONS:-}:" in
*:detect_leaks=0:*) echo "not judged   the text that cannot grow is left behind: the leak check is off (ASAN_OPTIONS)" ;;
*) sabotage "the text that cannot grow is left behind" src/host-scenario.c '        free(out);' '        (void)out;' runner_test ;;
esac
sabotage "a command without its words is registered" src/protocol.c '    if (!list)' '    if (0)' runner_test
sabotage "a line that cannot be copied is written" src/utils.c '    if (copy)' '    if (1)' runner_test
sabotage "a host that went away is a signal" src/host-scenario.c 'MSG_NOSIGNAL' '0' runner_test

# the curve verbs (tests/curve_test.c)
sabotage "remove keeps the instance's curve bindings" src/host-dispatch.c 'host_curve_forget(atoi(proto->list\[1\]));' '(void)proto;' curve_test
sabotage "a line of another family keeps the old terms" src/host-curve.c '        b->nterms = 0;' '        (void)b;' curve_test
sabotage "a refused term keeps the line's other terms" src/host-curve.c '        if (code < 0)' '        if (code < 0 \&\& i == 0)' curve_test
sabotage "a band_type's value is not read" src/host-curve.c 't->shapes\[(uint32_t)c\]' 't->shapes[0]' curve_test
sabotage "the instance's rate is not read" src/host-curve.c 'rq.sample_rate = rate;' 'rq.sample_rate = 48000.0;' curve_test
sabotage "a slope's enumeration is not read" src/host-curve.c 'rqt\[i\].value = t->slopes\[(uint32_t)c\], rqt\[i\].unit = OMX_CURVE_UNITS_DB;' 'rqt[i].unit = OMX_CURVE_UNITS_DB;' curve_test
sabotage "a unit read from a lower-case copy of the PARAM_UNITS ids" src/host-curve.c 'word_in(OMX_CURVE_UNIT_WORDS, OMX_CURVE_UNITS_COUNT, p, end)' \
    'word_in((const char *const[]){"hz", "khz", "db", "dbfs", "dbu", "lufs", "coef", "oct", "none", "ratio", "percent", "ms", "s"}, OMX_CURVE_UNITS_COUNT, p, end)' curve_test
sabotage "a value that is not finite answered -902" src/host-curve.c 'case OMX_CURVE_VALUE_NOT_FINITE: return OMX_REPLY_PLUGIN_HOSTD_CURVE_VALUE_NOT_FINITE_RESP;' '' curve_test
sabotage "y written to 0.1 dB" src/host-curve.c ' %s,%.2f' ' %s,%.1f' curve_test
sabotage "a host without the hook answers not found" src/host-dispatch.c ' OMX_VERB_CURVE_BIND_FMT, OMX_VERB_CURVE_POINTS_FMT,' '' curve_test

# monitor_output_off (tests/monitor_test.c)
sabotage "a monitor outlives its connection" src/socket.c 'if (socket_session_end) socket_session_end();' '' monitor_test
sabotage "an output this connection did not monitor is ended" src/host-dispatch.c 'int resp = OMX_REPLY_PLUGIN_HOSTD_OUTPUT_NOT_MONITORED_RESP;' 'int resp = SUCCESS;' monitor_test
sabotage "remove keeps the instance's monitors" src/host-dispatch.c 'monitors_forget(atoi(proto->list\[1\]));' 'if (0) monitors_forget(0);' monitor_test
sabotage "remove -1 keeps the monitors of the other instances" src/host-dispatch.c 'if (instance == -1 || (\*m)->instance == instance)' 'if ((*m)->instance == instance)' monitor_test
sabotage "an ended monitor stays" src/host-dispatch.c '        if (resp == SUCCESS)' '        if (0)' monitor_test
sabotage "a refused monitor is kept" src/host-dispatch.c 'if (monitored == 0 \&\& g_monitor_output_off' 'if (g_monitor_output_off' monitor_test
sabotage "a monitor asked for twice is kept twice" src/host-dispatch.c '\&\& !monitor_find(instance, proto->list\[2\]))' ')' monitor_test
sabotage "the backend's refusal of the end is not answered" src/host-dispatch.c 'resp = g_monitor_output_off(instance, proto->list\[2\]);' 'g_monitor_output_off(instance, proto->list[2]); resp = SUCCESS;' monitor_test
sabotage "an instance that is no number is read as its prefix" src/host-dispatch.c 'if (host_whole_number(proto->list\[1\], \&instance) < 0)' 'if (((instance = atoi(proto->list[1])), 0))' monitor_test
sabotage "the verb is left out of the dispatch table" src/host-dispatch.c 'protocol_add_command(OMX_VERB_MONITOR_OUTPUT_OFF_FMT, monitor_output_off_cb);' 'if (0) protocol_add_command(OMX_VERB_MONITOR_OUTPUT_OFF_FMT, monitor_output_off_cb);' monitor_test
sabotage "a host without the hook answers not found" src/host-dispatch.c ' OMX_VERB_MONITOR_OUTPUT_OFF_FMT,' '' monitor_test

[ "$failed" = 0 ] && echo "hello sabotage ok" || { echo "hello sabotage FAILED"; exit 1; }
