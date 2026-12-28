/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of plugin-hostd-protocol.
 *
 * who the two ports serve: on a loopback address the process's own user, root and the users of socket_serve_user, and
 * nobody else, whose commands are not run; on another address anyone; and an HTTP request never. The clients of other
 * users are children of this test, so those arms need root (a container's is enough); without it they are skipped.
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */
#include "../src/socket.c"

#include <grp.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>

enum { OWN = 61001, FURTHER = 61002, STRANGER = 61003 };

static int g_failures;
static uint16_t g_port, g_fbport;
static struct { volatile int commands; char last[256]; } *g_seen;

static void check(int ok, const char *what)
{
    printf("%s   %s\n", ok ? "ok" : "FAILED", what);
    fflush(stdout);
    g_failures += !ok;
}

static void echo_cb(msg_t *msg)
{
    g_seen->commands++;
    snprintf(g_seen->last, sizeof(g_seen->last), "%s", msg->data);
    socket_send_feedback("event");
    socket_send(msg->sender_id, "resp", 5);
}

static void become(unsigned int uid)
{
    if (uid != geteuid() && (setgroups(0, NULL) != 0 || setresgid(uid, uid, uid) != 0 || setresuid(uid, uid, uid) != 0))
        _exit(99);
}

static int listening(const char *address, uint16_t *port)
{
    struct sockaddr_in addr = { .sin_family = AF_INET };
    socklen_t len = sizeof(addr);
    const int fd = socket(AF_INET, SOCK_STREAM, 0);

    inet_pton(AF_INET, address, &addr.sin_addr);
    if (fd < 0 || bind(fd, (struct sockaddr *) &addr, sizeof(addr)) != 0 || listen(fd, 8) != 0)
        exit(99);
    getsockname(fd, (struct sockaddr *) &addr, &len);
    *port = ntohs(addr.sin_port);
    return fd;
}

static int connected_from(uint16_t port, uint16_t from)
{
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(port) };
    const struct timeval limit = { 5, 0 };
    struct sockaddr_in own = { .sin_family = AF_INET, .sin_port = htons(from) };
    const int fd = socket(AF_INET, SOCK_STREAM, 0), one = 1;

    addr.sin_addr.s_addr = own.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (from && bind(fd, (struct sockaddr *) &own, sizeof(own)) != 0)
        _exit(98);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
    if (fd < 0 || connect(fd, (struct sockaddr *) &addr, sizeof(addr)) != 0)
        _exit(98);
    return fd;
}

static int connected(uint16_t port)
{
    return connected_from(port, 0);
}

/* the server, as user uid: it runs the sessions of the two listening sockets until it is killed */
static pid_t serve(unsigned int uid, int fd, int fbfd)
{
    const pid_t pid = fork();

    if (pid == 0)
    {
        become(uid);
        signal(SIGPIPE, SIG_IGN);
        if (socket_adopt(fd, fbfd, 1024) != 0 || socket_serve_user(FURTHER) != 0)
            _exit(97);
        socket_set_receive_cb(echo_cb);
        for (;;)
            socket_run(0);
    }
    return pid;
}

static void end(pid_t pid)
{
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
}

/* what a client of user uid gets on a port after sending bytes: 1 an answer, 0 the end of the connection, 2 neither */
static int client(unsigned int uid, uint16_t port, const char *bytes, size_t size, int pieces)
{
    const pid_t pid = fork();
    int status, i;

    if (pid == 0)
    {
        char got[16];
        ssize_t n;
        int fd;

        become(uid);
        signal(SIGPIPE, SIG_IGN);
        fd = connected(port);
        for (i = 0; i < pieces; i++)
        {
            const size_t from = size * i / pieces, to = size * (i + 1) / pieces;

            if (i)
                usleep(30000);
            if (to > from)
                send(fd, bytes + from, to - from, MSG_NOSIGNAL);
        }
        n = recv(fd, got, sizeof(got), 0);
        _exit(n > 0 ? 1 : n == 0 || errno == ECONNRESET ? 0 : 2);
    }
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

#define ADD "add x 1"
#define CLIENT(uid) client(uid, g_port, ADD, sizeof(ADD), 1)
#define SENT(bytes, pieces) client(geteuid(), g_port, bytes, sizeof(bytes), pieces)

static void http_arms(void)
{
    static const char post[] = "POST / HTTP/1.1\r\nHost: localhost\r\n\r\n\0add x 1\0";
    static const char put[] = "PUT /a?b=c HTTP/1.1\r\n\r\nadd x 1\n";
    const int fd = listening("127.0.0.1", &g_port);
    const pid_t server = serve(geteuid(), fd, -1);
    pid_t pid;

    g_seen->commands = 0;
    check(SENT(post, 1) == 0 && g_seen->commands == 0, "an HTTP request is closed and the command in its body not run");
    check(SENT(post, 7) == 0 && g_seen->commands == 0, "an HTTP request that comes in pieces is closed too");
    check(SENT(put, 1) == 0 && g_seen->commands == 0, "so is one whose command ends in a newline");
    pid = fork();
    if (pid == 0)
    {
        const int c = connected(g_port);
        char got;

        send(c, "GET / HTTP/1.1", 14, 0);
        shutdown(c, SHUT_WR);
        _exit(recv(c, &got, 1, 0) > 0);
    }
    waitpid(pid, NULL, 0);
    check(g_seen->commands == 0, "a request line its client ends there is not run as a last command");
    check(SENT("add http://x/ HTTP/ 1", 1) == 1 && !strcmp(g_seen->last, "add http://x/ HTTP/ 1"),
          "a command that names HTTP is a command");
    check(SENT(ADD "\n", 3) == 1 && g_seen->commands == 2, "a command that ends in a newline is served, in pieces too");
    end(server);
    close(fd);
}

static void user_arms(void)
{
    char got[16];
    int fd = listening("127.0.0.1", &g_port), fbfd, c, fb, before;
    pid_t server = serve(OWN, fd, -1), pid;
    const struct linger reset = { 1, 0 };
    uint16_t from;

    g_seen->commands = 0;
    check(CLIENT(STRANGER) == 0 && g_seen->commands == 0, "another user's connection is closed and its command not run");
    check(client(STRANGER, g_port, "", 0, 1) == 0, "another user who sends nothing is closed, so nobody waits for him");
    check(CLIENT(OWN) == 1, "the process's own user is served");
    check(CLIENT(0) == 1, "root is served");
    check(CLIENT(FURTHER) == 1, "a user of socket_serve_user is served");
    end(server);

    /* the client is gone before its connection is looked at */
    before = g_seen->commands;
    pid = fork();
    if (pid == 0)
    {
        become(STRANGER);
        c = connected(g_port);
        send(c, ADD, sizeof(ADD), 0);
        _exit(0);
    }
    waitpid(pid, NULL, 0);
    server = serve(OWN, fd, -1);
    check(CLIENT(OWN) == 1 && g_seen->commands == before + 1, "another user who sends and leaves at once has nothing run");
    end(server);

    /* the same, and the own user's connection has its very addresses by then */
    close(listening("127.0.0.1", &from));
    pid = fork();
    if (pid == 0)
    {
        become(STRANGER);
        c = connected_from(g_port, from);
        setsockopt(c, SOL_SOCKET, SO_LINGER, &reset, sizeof(reset));
        send(c, ADD, sizeof(ADD), 0);
        _exit(0);
    }
    waitpid(pid, NULL, 0);
    before = g_seen->commands;
    pid = fork();
    if (pid == 0)
    {
        become(OWN);
        c = connected_from(g_port, from);
        _exit(recv(c, got, 1, 0) != -1);
    }
    usleep(200000);
    server = serve(OWN, fd, -1);
    usleep(300000);
    check(g_seen->commands == before && waitpid(pid, NULL, WNOHANG) == 0,
          "another user's reset connection is not taken for the own user's from the same port");
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    end(server);

    /* the socket is told not to wait: a refusal comes back to the caller */
    fcntl(fd, F_SETFL, O_NONBLOCK);
    pid = fork();
    if (pid == 0)
    {
        become(STRANGER);
        c = connected(g_port);
        _exit(recv(c, got, 1, 0) != 0);
    }
    usleep(200000);
    alarm(10);
    if (fork() == 0)
    {
        become(OWN);
        c = socket_accept(fd) == -1 && errno == EACCES;
        _exit(!(c && socket_accept(fd) == -1 && errno == EAGAIN));
    }
    c = 1;
    waitpid(-1, &before, 0);
    c = WIFEXITED(before) && WEXITSTATUS(before) == 0;
    waitpid(-1, &before, 0);
    check(c && WIFEXITED(before) && WEXITSTATUS(before) == 0, "on a socket that does not wait a refusal is EACCES");
    alarm(0);
    close(fd);

    /* the feedback port */
    fd = listening("127.0.0.1", &g_port);
    fbfd = listening("127.0.0.1", &g_fbport);
    server = serve(OWN, fd, fbfd);
    c = connected(g_port);
    check(client(STRANGER, g_fbport, "", 0, 1) == 0, "another user's feedback connection is closed");
    fb = connected(g_fbport);
    send(c, ADD, sizeof(ADD), 0);
    check(recv(fb, got, sizeof(got), 0) == 6 && !strcmp(got, "event"), "the feedback lines go to the user who is served");
    close(c);
    close(fb);
    end(server);
    close(fd);
    close(fbfd);

    fd = listening("0.0.0.0", &g_port);
    server = serve(OWN, fd, -1);
    check(CLIENT(STRANGER) == 1, "on an address that is not loopback any user is served");
    end(server);
    close(fd);
}

static void orphan_arm(void)
{
#ifdef __linux__
    struct inet_diag_msg said = { .idiag_uid = 0, .idiag_inode = 0 };
    unsigned int uid = 7;
    const int none = diag_user(&said, &uid) == -1 && uid == 7;

    said.idiag_inode = 1;
    check(none && diag_user(&said, &uid) == 0 && uid == 0, "user 0 of a socket no process holds is not taken for root");
#endif
}

static void table_arm(void)
{
    int i, ok = 1;

    for (i = 0; i < SOCKET_USERS_MAX; i++)
        ok &= socket_serve_user(70000 + i) == 0;
    check(ok && socket_serve_user(70000) == 0 && socket_serve_user(1) == -1,
          "SOCKET_USERS_MAX users are taken, one twice is one, and the next is refused");
}

int main(void)
{
    g_seen = mmap(NULL, sizeof(*g_seen), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (g_seen == MAP_FAILED)
        return 99;
    http_arms();
    if (geteuid() == 0)
        user_arms();
    else
        printf("SKIP the arms with a second user: they need root\n");
    orphan_arm();
    table_arm();
    return g_failures != 0;
}
