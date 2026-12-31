/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of plugin-hostd-protocol.
 *
 * The smallest server over socket_run(): it answers "cpu_load", with or without trailing spaces, "resp 0", and any other
 * command "resp 1", so a command cut in the wrong place or run twice is told from the right one by its answer. It writes
 * "ready" on stdout once it listens. tests/socket_conformance.py is run against it (make test-socket-conformance):
 * the script holds the framing of the library, so what answers must be nothing but the library.
 *
 *     socket-server <port>
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */
#include "../src/socket.c"

#include <signal.h>

void effects_idle_external_uis(void)
{
}

/** @brief the receive callback: "resp 0" for the harmless command, "resp 1" for what is not it */
static void answer(msg_t *msg)
{
    const char *end = msg->data + strlen(msg->data);

    while (end > msg->data && end[-1] == ' ')
        end--;

    if (end - msg->data == (ptrdiff_t) strlen("cpu_load") && memcmp(msg->data, "cpu_load", end - msg->data) == 0)
        socket_send(msg->sender_id, "resp 0", sizeof("resp 0"));
    else
        socket_send(msg->sender_id, "resp 1", sizeof("resp 1"));
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        fprintf(stderr, "usage: %s <port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);

    if (socket_start(atoi(argv[1]), 0, 1024) != 0)
        return EXIT_FAILURE;
    socket_set_receive_cb(answer);
    printf("ready\n");

    for (;;)
        socket_run(0);
}
