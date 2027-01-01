# SPDX-License-Identifier: GPL-3.0-or-later
"""The plugin-hostd line protocol from Python, the one client every test of plugin-hostd, omx-clap-host and the
controllers imports: a command is one line ended by a NUL, a reply is one NUL-ended line. The protocol's owner ships it:
the package python3-plugin-hostd-client (make install-python), importable as plugin_hostd_client; in this tree it is
clients/python/plugin_hostd_client. It carries the transport only; the codec of the declared commands and replies is
plugin_hostd_protocol (plugin-hostd-protocol issue 46 moves it here too). command() and reply() speak through that codec,
so this package needs python3-plugin-hostd-protocol of the same version beside it.

    c = Client(sock)            a connected socket, or Client.connect(port)
    c.send(line)                the reply; ConnectionError when the peer closes, socket.timeout when none comes in time: the
                                connection is then closed, as a late reply would answer the next line
    c.try_send(line, timeout)   (reply, None), or (None, 'closed' | 'timeout' | 'oserror <why>'): a test that expects a death
    c.expect(line, wanted)      the reply, AssertionError when it is not wanted
    c.command(verb, *args)      send(), its line built by plugin_hostd_protocol's Protocol().encode(verb, args)
    c.reply(line)               Protocol().parse(line): a reply already read, structured
    find()                      which daemon has the sound server of this environment, and its ports: a FindResult
"""  # noqa: D205
import contextlib
import errno
import os
import re
import signal
import socket
import subprocess
import time
from typing import NamedTuple, Optional

import plugin_hostd_protocol


_protocol = None


def protocol():
    """Return plugin_hostd_protocol.Protocol(), built once: the codec every command() and reply() goes through."""
    global _protocol
    if _protocol is None:
        _protocol = plugin_hostd_protocol.Protocol()
    return _protocol


class FindResult(NamedTuple):
    """What find() says: status is a word, and the daemon's numbers are None unless it is 'found'.

    'found'        a daemon has the sound server
    'none'         no daemon has it
    'again'        its daemon is starting or ending: ask again
    'unsupported'  no plugin-hostd with --find: the program is missing, may not be run, or is older than --find
    'error'        the program failed, or gave no answer in time
    """

    status: str
    pid: Optional[int] = None  # None also for a daemon whose process cannot be seen, as in another container
    port: Optional[int] = None  # the command port
    feedback: Optional[int] = None  # None also for a daemon with no feedback port
    message: str = ""  # the program's stderr, with 'found' a warning to pass on; else why, for a status but 'found'


_FIND_LINE = re.compile(rb"([0-9]{1,10}) ([0-9]{1,5}) ([0-9]{1,5})\n")
_NO_PROGRAM = (errno.ENOENT, errno.ENOTDIR, errno.EACCES, errno.ENOEXEC)


def find(program="plugin-hostd", env=None, timeout=5.0):
    """Ask plugin-hostd --find which daemon has the sound server that a client with this environment would open.

    It starts no daemon and does not ask twice. A connection refused after 'found' is an 'again' too: the daemon writes its
    port before it listens.

    PRE: timeout is above 0, in seconds; program is a path, or a name looked for in env's PATH; env is the program's whole
    environment, the caller's own when None.
    POST: a FindResult, with a port when it is 'found' and only then; within the timeout: at its end the program is killed,
    and what it started with it.
    """
    assert timeout > 0, "PRE: timeout is above 0"
    try:
        p = subprocess.Popen([program, "--find"], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             env=env, start_new_session=True)
    except OSError as e:
        return FindResult("unsupported" if e.errno in _NO_PROGRAM else "error",
                          message="%s cannot be run: %s" % (program, errno.errorcode.get(e.errno, e.errno)))
    try:
        out, err = p.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        return FindResult("error", message="%s --find gave no answer in %g s" % (program, timeout))
    finally:
        if p.returncode is None:
            _kill_group(p)
    result = _read_find(program, p.returncode, out, err.decode(errors="replace").strip())
    assert (result.status == "found") == (result.port is not None), "POST: a port with 'found' and only then"
    return result


def _kill_group(p):
    """End a program and all it started: a child left alone would hold its output open.

    PRE: p leads its own process group, its output is piped, and it is not waited for yet.
    POST: the group is killed and the pipes are closed; p is waited for, for 1 s at most.
    """
    assert p.returncode is None, "PRE: p is not waited for yet"
    with contextlib.suppress(OSError):
        os.killpg(p.pid, signal.SIGKILL)
    p.stdout.close()
    p.stderr.close()
    with contextlib.suppress(subprocess.TimeoutExpired):
        p.wait(1)
    assert p.stdout.closed and p.stderr.closed, "POST: the pipes are closed"


def _read_find(program, status, out, said):
    """Read what plugin-hostd --find answered.

    PRE: status is its returncode, below 0 when a signal ended it; out its stdout, bytes; said its stderr, trimmed.
    POST: 'found' only for status 0 and the one line with a port that can be connected.
    """
    assert status is not None, "PRE: the program has ended"
    line = _FIND_LINE.fullmatch(out)
    pid, port, feedback = map(int, line.groups()) if line else (0, 0, 0)
    if status == 0 and 0 < port <= 65535 and feedback <= 65535:
        result = FindResult("found", pid or None, port, feedback or None, said)
    elif status == 0 or (status == 1 and out):  # an older one prints its usage on stdout and ends with 1
        result = FindResult("unsupported", message="%s has no --find: plugin-hostd has it from the first release after "
                            "0.31.0" % program)
    else:
        ended = "was ended by a signal" if status < 0 else "ended with status %d" % status
        # 126 and 127 are a shell's words for a program it cannot run
        word = {69: "none", 75: "again", 126: "unsupported", 127: "unsupported"}.get(status, "error")
        result = FindResult(word, message=said or "%s --find %s" % (program, ended))
    assert result.status != "found" or (status == 0 and result.port), "POST: 'found' only for status 0 and a port"
    return result


class Client:  # noqa: D101
    def __init__(self, sock, timeout=10.0):
        """Speak over a connected socket.

        PRE: timeout is above 0: the seconds send() waits for a reply when it is given none.
        POST: none
        """
        assert timeout > 0, "PRE: timeout is above 0"
        self.sock = sock
        self.timeout = timeout
        self.buf = b""
        self.given_up = None  # the line no reply came to in time

    @classmethod
    def connect(cls, port, host="127.0.0.1", timeout=10.0):  # noqa: D102
        return cls(socket.create_connection((host, port), timeout=timeout), timeout)

    def send(self, line, timeout=None):
        """Send one command line and return its reply.

        When no reply comes in time the connection is closed: a late one would be read as the next line's.

        PRE: none (a line that holds a NUL, the protocol's line end, is a ValueError).
        POST: the reply without its NUL; or socket.timeout with the connection closed, or ConnectionError when the peer
        closed or an earlier line was given up.
        """
        if "\0" in line:  # one command would be two and every reply after it the wrong one's
            raise ValueError("a command line holds a NUL, the protocol's line end: %r" % line)
        if self.given_up is not None:
            raise ConnectionError("closed: no reply came in time to %r" % self.given_up)
        end = time.monotonic() + (self.timeout if timeout is None else timeout)
        try:
            self.sock.settimeout(self.timeout if timeout is None else timeout)
            self.sock.sendall(line.encode() + b"\0")
            while b"\0" not in self.buf:
                left = end - time.monotonic()
                if left <= 0:
                    raise socket.timeout("no reply to %r" % line)
                self.sock.settimeout(left)
                chunk = self.sock.recv(65536)
                if not chunk:
                    raise ConnectionError("the peer closed on " + line)
                self.buf += chunk
        except socket.timeout:
            self.given_up = line
            self.close()
            raise
        reply, self.buf = self.buf.split(b"\0", 1)
        assert b"\0" not in reply, "POST: the reply without its NUL"
        return reply.decode(errors="replace")

    def try_send(self, line, timeout=None):  # noqa: D102
        try:
            return self.send(line, timeout), None
        except socket.timeout:
            return None, "timeout"
        except ConnectionError:
            return None, "closed"
        except OSError as e:
            return None, "oserror %s" % e

    def expect(self, line, wanted):  # noqa: D102
        reply = self.send(line)
        if reply != wanted:
            raise AssertionError("%s -> %r, wanted %r" % (line, reply, wanted))
        return reply

    def command(self, verb, *args, tag=None, timeout=None):
        """Send the line protocol().encode builds for verb and args; the reply, as send returns it."""
        return self.send(protocol().encode(verb, args, tag), timeout)

    def reply(self, line):
        """A reply already read, structured as protocol().parse gives it."""
        return protocol().parse(line)

    def close(self):  # noqa: D102
        self.sock.close()
