/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * This file is part of plugin-hostd-protocol.
 *
 * who the two ports serve: on a loopback address the process's own user, root and the users of socket_serve_user, and
 * nobody else, whose commands are not run; on another address anyone; and an HTTP request never. The clients of other
 * users are children of this test, so those arms need root (a container's is enough); without it they are skipped.
 * A kernel without sock_diag must serve the same users by its table of TCP sockets.
 *
 * Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
 */
#include <errno.h>
#include <arpa/inet.h>
#include <linux/inet_diag.h>
#include <linux/netlink.h>
#include <string.h>
#include <sys/socket.h>

/* the kernels the library may meet. NO_FAMILY has no sock_diag, as an emulated machine; NO_TCP one built without
 * INET_DIAG: the request goes to the real kernel for a protocol it cannot have, so the answer is its own; NOT_FOUND asks
 * for a socket that does not exist where the library asks for the other end */
enum { AS_IT_IS, NO_FAMILY, NO_TCP, NOT_FOUND };
static int g_kernel, g_asked;
static const char *g_table = "/proc/net/tcp";

static int kernel_socket(int domain, int type, int protocol)
{
    if (domain == AF_NETLINK && g_kernel == NO_FAMILY)
    {
        errno = EPFNOSUPPORT;
        return -1;
    }
    return socket(domain, type, protocol);
}

static ssize_t kernel_send(int fd, const void *bytes, size_t size, int flags)
{
    struct { struct nlmsghdr head; struct inet_diag_req_v2 ask; } out;
    socklen_t len = sizeof(int);
    int domain = 0;

    getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &domain, &len);
    if (domain != AF_NETLINK || size != sizeof(out))
        return send(fd, bytes, size, flags);
    memcpy(&out, bytes, sizeof(out));
    if (g_kernel == NO_TCP)
        out.ask.sdiag_protocol = 253;
    if (g_kernel == NOT_FOUND && g_asked++ == 0)
        out.ask.id.idiag_sport = htons(1);
    return send(fd, &out, sizeof(out), flags);
}

#define socket(domain, type, protocol) kernel_socket(domain, type, protocol)
#define send(fd, bytes, size, flags) kernel_send(fd, bytes, size, flags)
#define TCP_TABLE g_table
#include "../src/socket.c"
#undef socket
#undef send

#include <grp.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>

#include "limit.h"

enum { OWN = 61001, FURTHER = 61002, STRANGER = 61003 };

static int g_failures;
/* on which kernel the checks run, said after each */
static const char *g_on = "";
static uint16_t g_port, g_fbport;
static struct { volatile int commands; char last[256]; } *g_seen;

static void check(int ok, const char *what)
{
    char next[160];

    printf("%s   %s%s\n", ok ? "ok" : "FAILED", what, g_on);
    fflush(stdout);
    g_failures += !ok;
    snprintf(next, sizeof(next), "the check after \"%s\"", what);
    limit(next);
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
        prctl(PR_SET_PDEATHSIG, SIGKILL);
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
    unsigned int uid = 7;
    const int none = owner_user(0, 0, &uid) == -1 && uid == 7;

    check(none && owner_user(0, 1, &uid) == 0 && uid == 0, "user 0 of a socket no process holds is not taken for root");
#endif
}

#ifdef __linux__
/* the row of a socket in the kernel's table: with one of its ports or addresses another's, and with no inode when rest is NULL */
static void row(FILE *table, const struct sockaddr_in *own, const struct sockaddr_in *other, int port_off, int address_off,
                unsigned int uid, unsigned long inode, const char *rest)
{
    fprintf(table, "   0: %08X:%04X %08X:%04X 01 00000000:00000000 00:00000000 00000000 %5u",
            own->sin_addr.s_addr ^ (address_off == 1 ? 1U << 31 : 0), ntohs(own->sin_port) ^ (port_off == 1),
            other->sin_addr.s_addr ^ (address_off == 2 ? 1U << 31 : 0), ntohs(other->sin_port) ^ (port_off == 2), uid);
    if (rest)
        fprintf(table, "        0 %lu%s", inode, rest);
    else
        fputc('\n', table);
}

/* what the library makes of one connection of this process: on each kernel, and by tables made for the purpose */
static void peer_arms(void)
{
    static const char rest[] = " 1 0000000000000000 20 4 30 10 -1\n", heading[] = "  sl  local_address rem_address   st\n";
    char path[] = "/tmp/users-test-XXXXXX";
    struct sockaddr_in here, there;
    socklen_t len = sizeof(here);
    const int fd = listening("127.0.0.1", &g_port), c = connected(g_port), s = accept(fd, NULL, NULL);
    const int file = mkstemp(path);
    struct inet_diag_msg said;
    unsigned int uid;
    FILE *table;
    int i;

    if (s < 0 || file < 0)
        exit(99);
    getsockname(s, (struct sockaddr *) &here, &len);
    getpeername(s, (struct sockaddr *) &there, &len);
    for (g_kernel = AS_IT_IS; g_kernel <= NO_TCP; g_kernel++)
    {
        static const char *const on[] = { "", " (no sock_diag)", " (no TCP in sock_diag)" };

        g_on = on[g_kernel];
        uid = 7;
        check(peer_user(s, &uid) == 0 && uid == geteuid(), "the user at the other end is named");
    }
    g_on = "";
    g_kernel = AS_IT_IS;
    if (ask_diag(&there, &here, &said) == DIAG_SOCKET)
    {
        g_kernel = NOT_FOUND;
        check(peer_user(s, &uid) == -1, "a socket sock_diag does not find is not looked for in the table");
    }
    else
        printf("SKIP the arm of a sock_diag that does not find a socket: this kernel finds none\n");

    g_kernel = NO_FAMILY;
    g_table = path;
#define TABLE(...) (table = fopen(path, "w"), fputs(heading, table), __VA_ARGS__, fclose(table), uid = 7, peer_user(s, &uid))
    check(TABLE(row(table, &here, &there, 0, 0, 1000, 5, rest)) == -1, "this end's own row does not name the other end's user");
    for (i = 1; i <= 4; i++)
    {
        static const char *const what[] = { "a row with another port of the client is another connection's", "a row with another port of the server is another connection's",
                                            "a row with another address of the client is another connection's", "a row with another address of the server is another connection's" };

        check(TABLE(row(table, &there, &here, i <= 2 ? i : 0, i > 2 ? i - 2 : 0, 1000, 5, rest),
                    row(table, &there, &here, 0, 0, 1234, 6, rest)) == 0 && uid == 1234, what[i - 1]);
    }
    check(TABLE(row(table, &there, &here, 0, 0, 0, 0, rest)) == -1, "a row no process owns names nobody");
    check(TABLE(row(table, &there, &here, 0, 0, 1234, 6, "")) == -1, "a row cut short names nobody");
    check(TABLE(row(table, &there, &here, 0, 0, 1234, 6, NULL)) == -1, "a row without its inode names nobody");
#undef TABLE
    unlink(path);
    check(peer_user(s, &uid) == -1, "a missing table names nobody");
    g_table = "/proc/net/tcp";
    g_kernel = AS_IT_IS;
    close(file);
    close(s);
    close(c);
    close(fd);
}
#endif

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
    limit("the first check");
    http_arms();
#ifdef __linux__
    peer_arms();
#endif
    if (geteuid() == 0)
    {
        user_arms();
        g_on = " (no sock_diag)";
        g_kernel = NO_FAMILY;
        user_arms();
        g_on = "";
        g_kernel = AS_IT_IS;
    }
    else
        printf("SKIP the arms with a second user: they need root\n");
    orphan_arm();
    table_arm();
    return g_failures != 0;
}
