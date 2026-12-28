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

#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/socket.h>
#include <sys/select.h>
#include <poll.h>
#include <errno.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#ifdef __linux__
#include <netinet/tcp.h>
#include <linux/netlink.h>
#include <linux/sock_diag.h>
#include <linux/inet_diag.h>
#endif
#define closesocket close
#define INVALID_SOCKET -1
typedef int SOCKET;
#endif

#include <plugin-hostd-protocol/socket.h>
#include "session.h"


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

static unsigned long g_bind_address = INADDR_LOOPBACK;  // in host order
static SOCKET g_serverfd = INVALID_SOCKET;
static SOCKET g_fbserverfd = INVALID_SOCKET;
static SOCKET g_clientfd = INVALID_SOCKET;
static SOCKET g_fbclientfd = INVALID_SOCKET;

static int g_buffer_size;
static void (*g_receive_cb)(msg_t *msg);
static void (*g_idle_cb)(void);
static int g_idle_interval_ms;
static int g_wake_fd = -1;
static int (*g_next_due_ms)(void);

/* the further users served on a loopback port (socket_serve_user) */
static unsigned int g_users[SOCKET_USERS_MAX];
static int g_nusers;

// called as each controller connects, and asked for what a feedback line starts with (session.h)
void (*socket_session_start)(void);
void (*socket_session_end)(void);
size_t (*socket_feedback_prefix)(char *buf, size_t size);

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


/*
************************************************************************************************************************
*           GLOBAL FUNCTIONS
************************************************************************************************************************
*/

int socket_set_bind_address(const char *address)
{
    unsigned long parsed;

    if (address == NULL)
        return -1;
#ifdef _WIN32
    parsed = inet_addr(address);
    if (parsed == INADDR_NONE)
        return -1;
#else
    struct in_addr in;

    if (inet_pton(AF_INET, address, &in) != 1)
        return -1;
    parsed = in.s_addr;
#endif
    g_bind_address = ntohl(parsed);
    return 0;
}


#ifdef __linux__
/* the kernel's own table of the IPv4 TCP sockets, for a kernel without sock_diag */
#ifndef TCP_TABLE
#define TCP_TABLE "/proc/net/tcp"
#endif

/* what ask_diag was told */
enum { DIAG_SOCKET, DIAG_NO_SOCKET, DIAG_ABSENT, DIAG_FAILED };


/** the user of a socket the kernel describes by its uid and its inode, in a sock_diag answer or in a row of its table
 * PRE: user is not NULL
 * POST: after 0 user is uid; -1 when the two name nobody: a kernel may say user 0 of a socket no process holds any more,
 *       and says it of every one in TIME_WAIT */
static int owner_user(unsigned int uid, unsigned long inode, unsigned int *user)
{
    assert(user != NULL);
    const int named = uid != 0 || inode != 0;

    if (named)
        *user = uid;
    assert(!named || *user == uid);
    return named ? 0 : -1;
}


/** asks the kernel by sock_diag for the socket of a TCP connection whose own address is `own` and whose other end is `other`
 * PRE: own and other are IPv4 addresses and said is not NULL
 * POST: DIAG_SOCKET with said, the kernel's answer; DIAG_NO_SOCKET when it answers that there is none, which is also what
 *       it says of every TCP socket when it was built without INET_DIAG; DIAG_ABSENT when it has no sock_diag to ask;
 *       else DIAG_FAILED */
static int ask_diag(const struct sockaddr_in *own, const struct sockaddr_in *other, struct inet_diag_msg *said)
{
    struct { struct nlmsghdr head; struct inet_diag_req_v2 ask; } out;
    union { struct nlmsghdr head; char bytes[4096]; } in;
    ssize_t n = -1;
    int diag;

    assert(own != NULL && other != NULL && said != NULL);
    assert(own->sin_family == AF_INET && other->sin_family == AF_INET);
    memset(&out, 0, sizeof(out));
    out.head.nlmsg_len = sizeof(out);
    out.head.nlmsg_type = SOCK_DIAG_BY_FAMILY;
    out.head.nlmsg_flags = NLM_F_REQUEST;
    out.ask.sdiag_family = AF_INET;
    out.ask.sdiag_protocol = IPPROTO_TCP;
    out.ask.idiag_states = ~0U;
    out.ask.id.idiag_sport = own->sin_port;
    out.ask.id.idiag_dport = other->sin_port;
    out.ask.id.idiag_src[0] = own->sin_addr.s_addr;
    out.ask.id.idiag_dst[0] = other->sin_addr.s_addr;
    out.ask.id.idiag_cookie[0] = out.ask.id.idiag_cookie[1] = INET_DIAG_NOCOOKIE;
    diag = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_SOCK_DIAG);
    if (diag < 0)
        return errno == EPFNOSUPPORT || errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT ? DIAG_ABSENT : DIAG_FAILED;
    /* the kernel answers inside the send */
    if (send(diag, &out, sizeof(out), 0) == (ssize_t) sizeof(out))
        n = recv(diag, &in, sizeof(in), MSG_DONTWAIT);
    close(diag);
    if (n >= (ssize_t) NLMSG_LENGTH(sizeof(struct nlmsgerr)) && in.head.nlmsg_type == NLMSG_ERROR)
        return ((const struct nlmsgerr *) NLMSG_DATA(&in.head))->error == -ENOENT ? DIAG_NO_SOCKET : DIAG_FAILED;
    if (n < (ssize_t) NLMSG_LENGTH(sizeof(*said)) || in.head.nlmsg_type != SOCK_DIAG_BY_FAMILY)
        return DIAG_FAILED;
    memcpy(said, NLMSG_DATA(&in.head), sizeof(*said));
    /* with no such connection the kernel answers for a socket that listens on the port */
    if (said->id.idiag_sport != own->sin_port || said->id.idiag_dport != other->sin_port)
        return DIAG_FAILED;
    return DIAG_SOCKET;
}


/** sets the user the kernel's table names for the socket of a TCP connection whose own address is `own` and whose other end
 * is `other`. The table is read row by row in one buffer, up to the connection's row
 * PRE: path is not NULL, own and other are IPv4 addresses and uid is not NULL
 * POST: 0 with the uid, as the user namespace of this process numbers it (the kernel prints it for the one that opened the
 *       table), or -1 with no table, no such row, a row cut short or not of the known form, or one that names nobody */
static int table_user(const char *path, const struct sockaddr_in *own, const struct sockaddr_in *other, unsigned int *uid)
{
    char row[512];
    FILE *table;
    int told = -1;

    assert(path != NULL && own != NULL && other != NULL && uid != NULL);
    assert(own->sin_family == AF_INET && other->sin_family == AF_INET);
    table = fopen(path, "re");
    if (table == NULL)
        return -1;
    /* the first row is the heading */
    if (fgets(row, sizeof(row), table) != NULL)
        while (fgets(row, sizeof(row), table) != NULL)
        {
            unsigned int from, from_port, to, to_port, user;
            unsigned long inode;

            if (strchr(row, '\n') == NULL ||
                sscanf(row, " %*d: %8X:%4X %8X:%4X %*2X %*8X:%*8X %*2X:%*X %*X %u %*d %lu ",
                       &from, &from_port, &to, &to_port, &user, &inode) != 6)
                break;
            /* the address is printed as it lies in memory, the port as the number it is */
            if (from == own->sin_addr.s_addr && from_port == ntohs(own->sin_port) &&
                to == other->sin_addr.s_addr && to_port == ntohs(other->sin_port))
            {
                told = owner_user(user, inode, uid);
                break;
            }
        }
    fclose(table);
    assert(told == 0 || told == -1);
    return told;
}
#endif


/** sets the user of the process at the other end of a TCP connection this machine made to itself, asked of the kernel by
 * the connection's two addresses: by sock_diag, and in the table of its TCP sockets where the kernel has no sock_diag. What
 * sock_diag does answer stands, a user it does not name too. No name is looked up and nothing is waited for
 * PRE: fd is a connected IPv4 socket and uid is not NULL
 * POST: 0 with the uid, as this process's user namespace numbers it, or -1 when the kernel does not say */
static int peer_user(int fd, unsigned int *uid)
{
#ifdef __linux__
    struct sockaddr_in here, there;
    struct tcp_info info;
    struct inet_diag_msg said;
    socklen_t len = sizeof(here);
    int asked, told = -1;

    assert(fd >= 0 && uid != NULL);
    if (getsockname(fd, (struct sockaddr *) &here, &len) != 0 || here.sin_family != AF_INET)
        return -1;
    len = sizeof(there);
    if (getpeername(fd, (struct sockaddr *) &there, &len) != 0)
        return -1;

    /* the other end's socket, so its address is the source */
    asked = ask_diag(&there, &here, &said);
    /* this end is there: a kernel that does not find it either looks for no TCP socket at all */
    if (asked == DIAG_NO_SOCKET && ask_diag(&here, &there, &(struct inet_diag_msg) { 0 }) == DIAG_NO_SOCKET)
        asked = DIAG_ABSENT;
    if (asked == DIAG_SOCKET)
        told = owner_user(said.idiag_uid, said.idiag_inode, uid);
    else if (asked == DIAG_ABSENT)
        told = table_user(TCP_TABLE, &there, &here, uid);
    /* the answer was about this connection only if it is still up: a reset one frees its addresses for another user's */
    len = sizeof(info);
    if (getsockopt(fd, IPPROTO_TCP, TCP_INFO, &info, &len) != 0 || info.tcpi_state == TCP_CLOSE)
        return -1;
    assert(told == 0 || told == -1);
    return told;
#else
    (void) fd;
    (void) uid;
    return -1;
#endif
}


/** whether connections to a listening socket are held to the served users: one bound to a loopback address, on Linux,
 * where the kernel says who is at the other end: 1 or 0, and 1 when its address cannot be read
 * PRE: listen_fd is a bound IPv4 socket
 * POST: none */
static int holds_to_users(SOCKET listen_fd)
{
#ifdef __linux__
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);

    assert(listen_fd >= 0);
    if (getsockname(listen_fd, (struct sockaddr *) &addr, &len) != 0)
        return 1;
    return ntohl(addr.sin_addr.s_addr) >> 24 == IN_LOOPBACKNET;
#else
    (void) listen_fd;
    return 0;
#endif
}


/** says once per user that a connection was refused; the users past the table's end are refused without a line
 * PRE: none
 * POST: none */
static void say_refused(int known, unsigned int uid)
{
#ifndef _WIN32
    static unsigned int said[SOCKET_USERS_MAX];
    static int nsaid, said_unknown;
    int i;

    if (!known)
    {
        if (!said_unknown)
            fprintf(stderr, "socket: a connection was closed: the system does not say which user made it\n");
        said_unknown = 1;
        return;
    }
    for (i = 0; i < nsaid; i++)
        if (said[i] == uid)
            return;
    if (nsaid == SOCKET_USERS_MAX)
        return;
    said[nsaid++] = uid;
    fprintf(stderr, "socket: a connection of user %u was closed: this port serves user %u, root and the users it was told "
            "to serve\n", uid, (unsigned int) geteuid());
#else
    (void) known;
    (void) uid;
#endif
}


/** whether what a connection sent first is an HTTP request: a method in capitals and, on the same line, " HTTP/": 1 or 0
 * PRE: bytes holds size bytes
 * POST: none */
static int is_http_request(const char *bytes, size_t size)
{
    static const char version[] = " HTTP/";
    size_t i = 0;

    assert(bytes != NULL);
    while (i < size && bytes[i] >= 'A' && bytes[i] <= 'Z')
        i++;
    if (i == 0 || i == size || bytes[i] != ' ')
        return 0;
    for (; i + sizeof(version) - 1 <= size && bytes[i] != '\n' && bytes[i] != '\0'; i++)
        if (memcmp(bytes + i, version, sizeof(version) - 1) == 0)
            return 1;
    return 0;
}


/** the next connection to a listening socket that is served: past a refused one it waits for the next where the socket
 * waits, and answers INVALID_SOCKET where it does not, so the caller does its own work in between. What is no listening
 * socket (one socket_finish just closed) is accept's error
 * PRE: none
 * POST: none */
static SOCKET accept_served(SOCKET listen_fd)
{
    SOCKET fd = socket_accept(listen_fd);

#ifndef _WIN32
    while (fd == INVALID_SOCKET && errno == EACCES && !(fcntl(listen_fd, F_GETFL) & O_NONBLOCK))
        fd = socket_accept(listen_fd);
#endif
    return fd;
}


/** 0 when a receive buffer of that size can hold a byte and its end, -1 with a line on stderr when it cannot: with 0
 * socket_run would allocate nothing and let recv write as much as the peer sends
 * PRE: none
 * POST: none */
static int buffer_size_check(int buffer_size)
{
    if (buffer_size >= 1)
        return 0;
    fprintf(stderr, "a receive buffer of %d bytes holds no command\n", buffer_size);
    return -1;
}


int socket_start(int socket_port, int feedback_port, int buffer_size)
{
    if (buffer_size_check(buffer_size) != 0)
        return -1;

#ifdef _WIN32
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
    {
        perror("WSAStartup");
        return -1;
    }

    if (LOBYTE(wsaData.wVersion) != 2 || HIBYTE(wsaData.wVersion) != 2)
    {
        WSACleanup();
        perror("WSAStartup  version");
        return -1;
    }
#endif

    g_clientfd = g_fbclientfd = INVALID_SOCKET;
    g_serverfd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (g_serverfd == INVALID_SOCKET)
    {
        perror("g_serverfd socket error");
        return -1;
    }

    if (feedback_port != 0)
    {
        g_fbserverfd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

        if (g_fbserverfd == INVALID_SOCKET)
        {
            perror("g_fbserverfd socket error");
            return -1;
        }
    }
    else
    {
        g_fbserverfd = INVALID_SOCKET;
    }

#ifndef _WIN32
    /* a port the daemon before left in TIME_WAIT is taken again at once; a port another daemon listens on is not:
     * SO_REUSEADDR, never SO_REUSEPORT, which would let a second daemon listen beside the first and the kernel split
     * the controllers between them */
    int value = 1;
    setsockopt(g_serverfd, SOL_SOCKET, SO_REUSEADDR, &value, sizeof(value));
    if (feedback_port != 0)
        setsockopt(g_fbserverfd, SOL_SOCKET, SO_REUSEADDR, &value, sizeof(value));

    /* increase socket size */
    value = 131071;
    setsockopt(g_serverfd, SOL_SOCKET, SO_RCVBUF, &value, sizeof(value));
    if (feedback_port != 0)
        setsockopt(g_fbserverfd, SOL_SOCKET, SO_RCVBUF, &value, sizeof(value));
#endif

    /* Startup the socket struct */
    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(g_bind_address);

    /* Try assign the server address */
    serv_addr.sin_port = htons(socket_port);
    if (bind(g_serverfd, (struct sockaddr *) &serv_addr, sizeof(serv_addr)) < 0)
    {
        perror("bind error");
        return -1;
    }

    if (feedback_port != 0)
    {
        /* Try assign the receiver address */
        serv_addr.sin_port = htons(feedback_port);
        if (bind(g_fbserverfd, (struct sockaddr *) &serv_addr, sizeof(serv_addr)) < 0)
        {
            perror("bind error");
            return -1;
        }
    }

    /* Start listen the sockets */
    if (listen(g_serverfd, -1) < 0)
    {
        perror("listen error");
        return -1;
    }

    if (feedback_port != 0 && listen(g_fbserverfd, -1) < 0)
    {
        perror("listen error");
        return -1;
    }

    g_receive_cb = NULL;
    g_buffer_size = buffer_size;

    assert(g_buffer_size >= 1);
    return 0;
}


int socket_adopt(int socket_fd, int feedback_fd, int buffer_size)
{
    struct sockaddr_in addr;
    socklen_t len;
    int type, i;
    const int fds[2] = { socket_fd, feedback_fd };

    if (buffer_size_check(buffer_size) != 0)
        return -1;

    /* each fd a bound TCP socket: a stream socket whose address names a port */
    for (i = 0; i < 2; i++)
    {
        if (i == 1 && fds[i] < 0)
            continue;
        len = sizeof(type);
        if (fds[i] < 0 || getsockopt(fds[i], SOL_SOCKET, SO_TYPE, &type, &len) != 0 || type != SOCK_STREAM)
            return -1;
        len = sizeof(addr);
        memset(&addr, 0, sizeof(addr));
        if (getsockname(fds[i], (struct sockaddr *) &addr, &len) != 0 || addr.sin_family != AF_INET || addr.sin_port == 0)
            return -1;
    }

    g_clientfd = g_fbclientfd = INVALID_SOCKET;
    g_serverfd = socket_fd;
    g_fbserverfd = feedback_fd >= 0 ? feedback_fd : INVALID_SOCKET;

#ifndef _WIN32
    /* the caller's options stand, SO_REUSEPORT among them; only the receive buffer is socket_start's */
    int value = 131071;
    setsockopt(g_serverfd, SOL_SOCKET, SO_RCVBUF, &value, sizeof(value));
    if (g_fbserverfd != INVALID_SOCKET)
        setsockopt(g_fbserverfd, SOL_SOCKET, SO_RCVBUF, &value, sizeof(value));
#endif

    /* listen again is no error on a socket already listening */
    if (listen(g_serverfd, -1) < 0 || (g_fbserverfd != INVALID_SOCKET && listen(g_fbserverfd, -1) < 0))
    {
        perror("listen error");
        g_serverfd = g_fbserverfd = INVALID_SOCKET;
        return -1;
    }

    g_receive_cb = NULL;
    g_buffer_size = buffer_size;

    assert(g_buffer_size >= 1);
    return 0;
}


void socket_finish(void)
{
    if (g_serverfd == INVALID_SOCKET)
        return;

    // make local copies so that we can invalidate these vars first
    const SOCKET serverfd   = g_serverfd;
    const SOCKET fbserverfd = g_fbserverfd;
    g_serverfd = g_fbserverfd = INVALID_SOCKET;

    // shutdown clients, but don't close them
    if (g_fbclientfd != INVALID_SOCKET)
        shutdown(g_fbclientfd, SHUT_RDWR);
    shutdown(g_clientfd, SHUT_RDWR);

    // shutdown and close servers
    if (fbserverfd != INVALID_SOCKET)
    {
        shutdown(fbserverfd, SHUT_RDWR);
        closesocket(fbserverfd);
    }

    shutdown(serverfd, SHUT_RDWR);
    closesocket(serverfd);

#ifdef _WIN32
    WSACleanup();
#endif
}


void socket_set_receive_cb(void (*receive_cb)(msg_t *msg))
{
    g_receive_cb = receive_cb;
}

void socket_set_idle_cb(void (*idle_cb)(void))
{
    g_idle_cb = idle_cb;
}

void socket_set_idle_interval(int interval_ms)
{
    g_idle_interval_ms = interval_ms;
}

void socket_set_wake(int wake_fd, int (*next_due_ms)(void))
{
    g_wake_fd = wake_fd < 0 ? -1 : wake_fd;
    g_next_due_ms = next_due_ms;
}

#ifndef _WIN32
/* the host's wait (socket_set_wake): 1 when the command connection is readable, 0 when the idle callback ran (a wake,
 * a deadline passed) or a signal cut the wait short, so the caller looks again */
static int wait_for_work(SOCKET clientfd)
{
    struct pollfd p[2];
    const int timeout = g_next_due_ms ? g_next_due_ms() : -1;
    nfds_t n = 1;
    int ready;

    p[0].fd = clientfd;
    p[0].events = POLLIN;
    p[0].revents = 0;
    if (g_wake_fd >= 0)
    {
        p[1].fd = g_wake_fd;
        p[1].events = POLLIN;
        p[1].revents = 0;
        n = 2;
    }
    ready = poll(p, n, timeout < 0 ? -1 : timeout);
    if (ready < 0)
        return errno == EINTR ? 0 : 1;      // any other failure: the read that follows says it
    // a command waiting goes first: the idle callback runs after it is read, as it always does
    if (p[0].revents)
        return 1;
    if (g_idle_cb) g_idle_cb();
    return 0;
}
#endif


int socket_serve_user(unsigned int uid)
{
    int i;

    for (i = 0; i < g_nusers; i++)
        if (g_users[i] == uid)
            return 0;
    if (g_nusers == SOCKET_USERS_MAX)
        return -1;
    g_users[g_nusers++] = uid;
    assert(g_nusers <= SOCKET_USERS_MAX);
    return 0;
}


int socket_accept(int listen_fd)
{
#ifdef __linux__
    const SOCKET fd = accept4(listen_fd, NULL, NULL, SOCK_CLOEXEC);
#else
    const SOCKET fd = accept(listen_fd, NULL, NULL);
#endif

#ifndef _WIN32
    unsigned int uid = 0;
    int known, served, i;

    if (fd == INVALID_SOCKET || !holds_to_users(listen_fd))
        return fd;
    known = peer_user(fd, &uid) == 0;
    served = known && (uid == 0 || uid == (unsigned int) geteuid());
    for (i = 0; known && !served && i < g_nusers; i++)
        served = g_users[i] == uid;
    if (!served)
    {
        say_refused(known, uid);
        closesocket(fd);
        errno = EACCES;
        return -1;
    }
    assert(served);
#endif
    return fd;
}


int socket_send(int destination, const char *buffer, int size)
{
    int ret = -1;

    while (size > 0)
    {
        /* a client that went away must not end the host with SIGPIPE */
#ifdef MSG_NOSIGNAL
        ret = send(destination, buffer, size, MSG_NOSIGNAL);
#else
        ret = send(destination, buffer, size, 0);
#endif
        if (ret < 0)
        {
            perror("send error");
            break;
        }
        size -= ret;
        buffer += ret;
    }

    return ret;
}


int socket_send_feedback(const char *buffer)
{
    char prefix[32], small[1024], *line;
    size_t n, size;
    int ret;

    if (g_fbclientfd == INVALID_SOCKET) return -1;

    /* in a session granted seq the line goes out after its number, in one send */
    n = socket_feedback_prefix ? socket_feedback_prefix(prefix, sizeof(prefix)) : 0;
    if (n == 0)
        return socket_send(g_fbclientfd, buffer, strlen(buffer)+1);

    size = n + strlen(buffer) + 1;
    line = size <= sizeof(small) ? small : malloc(size);
    /* with no memory for the line it is not sent: its number is missing, which is what a client is told */
    if (line == NULL) return -1;
    memcpy(line, prefix, n);
    memcpy(line + n, buffer, size - n);
    ret = socket_send(g_fbclientfd, line, size);
    if (line != small) free(line);
    return ret;
}


void socket_run(int exit_on_failure)
{
    SOCKET clientfd, fbclientfd;
    int count;
    char *buffer, *newbuffer, *command, *scan, *end;
    size_t buffer_size, new_size, used;
    int first = 1;      // until the connection's first line is known not to be an HTTP request
    msg_t msg;

    assert(g_buffer_size >= 1);
    /* Allocates memory to receive buffer */
    buffer_size = g_buffer_size;
    used = 0;
    buffer = malloc(buffer_size);
    if (buffer == NULL)
    {
        if (! exit_on_failure)
            return;

        perror("malloc error");
        exit(EXIT_FAILURE);
    }

    /* Wait for client connection */
    clientfd = accept_served(g_serverfd);
    if (clientfd == INVALID_SOCKET)
    {
        free(buffer);

        if (! exit_on_failure)
            return;

        perror("accept error");
        exit(EXIT_FAILURE);
    }

    if (g_fbserverfd != INVALID_SOCKET)
    {
        fbclientfd = accept_served(g_fbserverfd);
        if (fbclientfd == INVALID_SOCKET)
        {
            free(buffer);
            closesocket(clientfd);

            if (! exit_on_failure)
                return;

            perror("accept error");
            exit(EXIT_FAILURE);
        }
    }
    else
    {
        fbclientfd = INVALID_SOCKET;
    }

    g_clientfd = clientfd;
    g_fbclientfd = fbclientfd;

    /* a new controller: nothing an earlier one's hello granted holds for it */
    if (socket_session_start) socket_session_start();

    while (g_serverfd != INVALID_SOCKET)
    {
#ifndef _WIN32
        /* a host that says when it has work: the idle callback runs for that work, and for nothing else */
        if (g_wake_fd >= 0 || g_next_due_ms)
        {
            if (!wait_for_work(clientfd))
                continue;
        }
        /* with an idle interval, call the idle callback when no message arrives in it */
        else if (g_idle_interval_ms > 0)
        {
            fd_set readfds;
            struct timeval timeout;

            FD_ZERO(&readfds);
            FD_SET(clientfd, &readfds);
            timeout.tv_sec = g_idle_interval_ms / 1000;
            timeout.tv_usec = (g_idle_interval_ms % 1000) * 1000;

            if (select(clientfd + 1, &readfds, NULL, NULL, &timeout) == 0)
            {
                if (g_idle_cb) g_idle_cb();
                continue;
            }
        }
#endif

        /* Commands end with a NUL byte. A read can hold several of them, or only part of one:
         * the buffer keeps the unfinished tail for the next read, and one spare byte for a terminator */
        if (used == buffer_size - 1)
        {
            /* the limit below keeps the tail shorter than SOCKET_MSG_MAX_SIZE: this never goes past twice that */
            new_size = buffer_size * 2;
            newbuffer = realloc(buffer, new_size);
            if (newbuffer == NULL)
            {
                if (! exit_on_failure)
                    break;

                perror("realloc error");
                exit(EXIT_FAILURE);
            }

            buffer = newbuffer;
            buffer_size = new_size;
        }

        count = recv(clientfd, buffer + used, buffer_size - 1 - used, 0);

        if (count > 0) /* Data received */
        {
            /* the kept tail has no terminator, look only at the new bytes */
            command = buffer;
            scan = buffer + used;
            used += count;
            buffer[used] = '\0';

            /* a web page a browser shows can send a request to this port, commands in its body: nothing of it is run */
            if (first && (memchr(scan, '\n', count) != NULL || memchr(scan, '\0', count) != NULL))
            {
                if (is_http_request(buffer, used))
                {
                    fprintf(stderr, "socket error: an HTTP request, closing the connection\n");
                    break;
                }
                first = 0;
            }

            /* hand over each complete command */
            while ((end = memchr(scan, '\0', buffer + used - scan)) != NULL)
            {
                /* too long: left in the tail, which the limit below refuses */
                if (end - command >= SOCKET_MSG_MAX_SIZE)
                    break;

                msg.sender_id = clientfd;
                msg.data = command;
                msg.data_size = end - command;
                if (g_receive_cb) g_receive_cb(&msg);

                command = scan = end + 1;
            }

            /* keep the unfinished tail */
            used -= command - buffer;
            memmove(buffer, command, used);
            buffer[used] = '\0';

            /* a command that reaches the limit, finished or not, is refused, not read on without end */
            if (used >= SOCKET_MSG_MAX_SIZE)
            {
                fprintf(stderr, "socket error: command longer than %d bytes, closing the connection\n",
                        SOCKET_MSG_MAX_SIZE);
                break;
            }

            if (g_idle_cb) g_idle_cb();
        }
        else if (count < 0) /* Error */
        {
            if (! exit_on_failure)
                break;

            perror("read error");
            exit(EXIT_FAILURE);
        }
        else /* Client disconnected */
        {
            /* a last command the client did not terminate is still run, as a client that sends no NUL expects */
            if (used > 0 && !(first && is_http_request(buffer, used)))
            {
                msg.sender_id = clientfd;
                msg.data = buffer;
                msg.data_size = used;
                if (g_receive_cb) g_receive_cb(&msg);
            }
            break;
        }
    }

    /* what the controller set for the length of its connection ends with it */
    if (socket_session_end) socket_session_end();

    if (fbclientfd != INVALID_SOCKET)
    {
        g_fbclientfd = INVALID_SOCKET;
        closesocket(fbclientfd);
    }

    g_clientfd = INVALID_SOCKET;
    closesocket(clientfd);

    free(buffer);
}
