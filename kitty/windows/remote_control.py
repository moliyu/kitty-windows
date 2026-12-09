#!/usr/bin/env python3
# License: GPLv3
"""Windows non-blocking TCP and native AF_UNIX remote control server for kitty (--listen-on)."""

import ctypes
import os
import selectors
import socket
import tempfile
from typing import TYPE_CHECKING, Any

from kitty.fast_data_types import add_timer
from kitty.utils import log_error, parse_address_spec

if TYPE_CHECKING:
    from kitty.boss import Boss

CMD_PREFIX = b'\x1bP@kitty-cmd'
CMD_TERMINATOR = b'\x1b\\'

_AF_UNIX = 1
_SOCK_STREAM = 1
_FIONBIO = 0x8004667E
_WSAEWOULDBLOCK = 10035
_INVALID_SOCKET = ctypes.c_size_t(-1).value
_WSA_INITIALIZED = False


class _SOCKADDR_UN(ctypes.Structure):
    _fields_ = [('sun_family', ctypes.c_ushort), ('sun_path', ctypes.c_char * 108)]


def _get_ws2() -> Any:
    global _WSA_INITIALIZED
    ws2 = ctypes.windll.ws2_32
    if not _WSA_INITIALIZED:
        # Ensure Winsock is initialized via Python's socket module
        socket.socket(socket.AF_INET, socket.SOCK_STREAM).close()
        ws2.socket.restype = ctypes.c_size_t
        ws2.socket.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
        ws2.bind.argtypes = [ctypes.c_size_t, ctypes.c_void_p, ctypes.c_int]
        ws2.listen.argtypes = [ctypes.c_size_t, ctypes.c_int]
        ws2.accept.restype = ctypes.c_size_t
        ws2.accept.argtypes = [ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p]
        ws2.ioctlsocket.argtypes = [ctypes.c_size_t, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong)]
        ws2.recv.argtypes = [ctypes.c_size_t, ctypes.c_char_p, ctypes.c_int, ctypes.c_int]
        ws2.send.argtypes = [ctypes.c_size_t, ctypes.c_char_p, ctypes.c_int, ctypes.c_int]
        ws2.closesocket.argtypes = [ctypes.c_size_t]
        ws2.WSAGetLastError.restype = ctypes.c_int
        _WSA_INITIALIZED = True
    return ws2


class _Win32UnixSocket:
    """Minimal socket-like wrapper over native Windows 10/11 ws2_32 AF_UNIX sockets."""

    def __init__(self, handle: int | None = None) -> None:
        self._ws2 = _get_ws2()
        if handle is None:
            handle = int(self._ws2.socket(_AF_UNIX, _SOCK_STREAM, 0))
            if handle == _INVALID_SOCKET:
                raise OSError(f'ws2_32.socket(AF_UNIX) failed with WSA error {self._ws2.WSAGetLastError()}')
        self._handle: int = handle

    def fileno(self) -> int:
        return self._handle

    def setblocking(self, flag: bool) -> None:
        nb = ctypes.c_ulong(0 if flag else 1)
        if self._ws2.ioctlsocket(self._handle, _FIONBIO, ctypes.byref(nb)) != 0:
            raise OSError(f'ioctlsocket(FIONBIO) failed with WSA error {self._ws2.WSAGetLastError()}')

    def bind(self, path: str) -> None:
        encoded = path.encode('utf-8')
        if len(encoded) >= 108:
            raise OSError(f'AF_UNIX socket path too long ({len(encoded)} >= 108 bytes): {path}')
        sa = _SOCKADDR_UN()
        sa.sun_family = _AF_UNIX
        sa.sun_path = encoded
        if self._ws2.bind(self._handle, ctypes.byref(sa), ctypes.sizeof(sa)) != 0:
            err = self._ws2.WSAGetLastError()
            raise OSError(f'ws2_32.bind({path!r}) failed with WSA error {err}')

    def listen(self, backlog: int = 16) -> None:
        if self._ws2.listen(self._handle, backlog) != 0:
            raise OSError(f'ws2_32.listen() failed with WSA error {self._ws2.WSAGetLastError()}')

    def accept(self) -> tuple['_Win32UnixSocket', str]:
        conn = int(self._ws2.accept(self._handle, None, None))
        if conn == _INVALID_SOCKET:
            err = self._ws2.WSAGetLastError()
            if err == _WSAEWOULDBLOCK:
                raise BlockingIOError(err, 'Resource temporarily unavailable')
            raise OSError(f'ws2_32.accept() failed with WSA error {err}')
        return _Win32UnixSocket(conn), ''

    def recv(self, bufsize: int) -> bytes:
        buf = ctypes.create_string_buffer(bufsize)
        n = int(self._ws2.recv(self._handle, buf, bufsize, 0))
        if n < 0:
            err = self._ws2.WSAGetLastError()
            if err == _WSAEWOULDBLOCK:
                raise BlockingIOError(err, 'Resource temporarily unavailable')
            raise OSError(f'ws2_32.recv() failed with WSA error {err}')
        return buf.raw[:n]

    def send(self, data: bytes | bytearray | memoryview) -> int:
        raw = bytes(data)
        n = int(self._ws2.send(self._handle, raw, len(raw), 0))
        if n < 0:
            err = self._ws2.WSAGetLastError()
            if err == _WSAEWOULDBLOCK:
                raise BlockingIOError(err, 'Resource temporarily unavailable')
            raise OSError(f'ws2_32.send() failed with WSA error {err}')
        return n

    def close(self) -> None:
        if self._handle != _INVALID_SOCKET:
            self._ws2.closesocket(self._handle)
            self._handle = _INVALID_SOCKET


def _resolve_win32_unix_path(rest: str) -> str:
    if rest.startswith('@') and len(rest) > 1:
        # Windows AF_UNIX has no Linux abstract namespace; map @name into %TEMP%.
        name = rest[1:].replace('/', '_').replace('\\', '_')
        return os.path.join(tempfile.gettempdir(), f'kitty-{name}.sock')
    if rest.startswith('~'):
        rest = os.path.expanduser(rest)
    elif rest.startswith('/tmp/') or rest == '/tmp':
        # Map POSIX /tmp/... paths from Linux/macOS kitty.conf into %TEMP% when C:\tmp does not exist.
        if not os.path.isdir('/tmp'):
            rel = rest[len('/tmp/') :] if rest.startswith('/tmp/') else ''
            rest = os.path.join(tempfile.gettempdir(), rel)
    elif not os.path.isabs(rest):
        rest = os.path.join(tempfile.gettempdir(), rest)
    return os.path.abspath(rest)


class _Peer:
    __slots__ = ('id', 'sock', 'rbuf', 'wbuf', 'closing')

    def __init__(self, peer_id: int, sock: Any) -> None:
        self.id = peer_id
        self.sock = sock
        self.rbuf = bytearray()
        self.wbuf = bytearray()
        self.closing = False


class Win32RemoteControlServer:
    def __init__(self, boss: 'Boss', spec: str) -> None:
        self.boss = boss
        self._next_peer_id = 1
        self._peers: dict[int, _Peer] = {}
        self._sel = selectors.DefaultSelector()
        self._closed = False
        self._unix_socket_path: str | None = None

        if spec.startswith('unix:'):
            sock_path = _resolve_win32_unix_path(spec[len('unix:') :])
            parent = os.path.dirname(sock_path)
            if parent:
                os.makedirs(parent, exist_ok=True)
            if os.path.exists(sock_path):
                try:
                    os.unlink(sock_path)
                except OSError:
                    pass
            s: Any = _Win32UnixSocket()
            s.setblocking(False)
            try:
                s.bind(sock_path)
                s.listen(16)
            except Exception:
                s.close()
                raise
            self._unix_socket_path = sock_path
            spec = f'unix:{sock_path}'
            if hasattr(boss, 'atexit'):
                boss.atexit.unlink(sock_path)
        else:
            family, address, _ = parse_address_spec(spec)
            s = socket.socket(family, socket.SOCK_STREAM)
            s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            s.setblocking(False)
            try:
                s.bind(address)
                s.listen(16)
            except Exception:
                s.close()
                raise
            if isinstance(address, tuple):
                _, resolved_port = s.getsockname()[:2]
                spec = spec.rpartition(':')[0] + f':{resolved_port}'

        self.sock: Any = s
        self.listening_on = spec
        self._sel.register(self.sock, selectors.EVENT_READ, data=None)
        self._timer_id: int | None = None

    def start(self) -> None:
        self._timer_id = add_timer(self._poll, 0.015, True)

    def close(self) -> None:
        if self._closed:
            return
        self._closed = True
        for p in list(self._peers.values()):
            self._drop_peer(p, notify_boss=False)
        try:
            self._sel.unregister(self.sock)
        except Exception:
            pass
        try:
            self.sock.close()
        except OSError:
            pass
        try:
            self._sel.close()
        except Exception:
            pass
        if self._unix_socket_path:
            try:
                os.unlink(self._unix_socket_path)
            except OSError:
                pass

    def send_to_peer(self, peer_id: int, data: bytes) -> bool:
        peer = self._peers.get(peer_id)
        if peer is None:
            return False
        if data:
            peer.wbuf.extend(data)
            self._update_events(peer)
            self._flush_peer(peer)
        return True

    def _update_events(self, peer: _Peer) -> None:
        events = selectors.EVENT_READ | (selectors.EVENT_WRITE if peer.wbuf else 0)
        try:
            self._sel.modify(peer.sock, events, data=peer)
        except Exception:
            pass

    def _drop_peer(self, peer: _Peer, notify_boss: bool = True) -> None:
        if peer.id not in self._peers:
            return
        self._peers.pop(peer.id, None)
        try:
            self._sel.unregister(peer.sock)
        except Exception:
            pass
        try:
            peer.sock.close()
        except OSError:
            pass
        if notify_boss:
            try:
                self.boss.peer_message_received(b'peer_death', peer.id, True)
            except Exception:
                pass

    def _flush_peer(self, peer: _Peer) -> None:
        while peer.wbuf:
            try:
                sent = peer.sock.send(peer.wbuf)
                if sent <= 0:
                    break
                del peer.wbuf[:sent]
            except BlockingIOError:
                break
            except OSError:
                self._drop_peer(peer)
                return
        self._update_events(peer)

    def _poll(self, timer_id: int | None) -> None:
        if self._closed:
            return
        try:
            ready = self._sel.select(timeout=0)
        except OSError:
            return
        for key, mask in ready:
            peer: _Peer | None = key.data
            if peer is None:
                while True:
                    try:
                        conn, _ = self.sock.accept()
                    except BlockingIOError:
                        break
                    except OSError:
                        break
                    conn.setblocking(False)
                    pid = self._next_peer_id
                    self._next_peer_id += 1
                    p = _Peer(pid, conn)
                    self._peers[pid] = p
                    self._sel.register(conn, selectors.EVENT_READ, data=p)
                continue

            if mask & selectors.EVENT_WRITE:
                self._flush_peer(peer)
                if peer.id not in self._peers:
                    continue

            if mask & selectors.EVENT_READ:
                try:
                    chunk = peer.sock.recv(65536)
                except BlockingIOError:
                    continue
                except OSError:
                    self._drop_peer(peer)
                    continue
                if not chunk:
                    self._drop_peer(peer)
                    continue
                peer.rbuf.extend(chunk)
                while True:
                    start = peer.rbuf.find(CMD_PREFIX)
                    if start < 0:
                        if len(peer.rbuf) > len(CMD_PREFIX):
                            del peer.rbuf[: len(peer.rbuf) - len(CMD_PREFIX)]
                        break
                    if start > 0:
                        del peer.rbuf[:start]
                    end = peer.rbuf.find(CMD_TERMINATOR, len(CMD_PREFIX))
                    if end < 0:
                        break
                    msg = bytes(peer.rbuf[: end + len(CMD_TERMINATOR)])
                    del peer.rbuf[: end + len(CMD_TERMINATOR)]
                    try:
                        resp = self.boss.peer_message_received(msg, peer.id, True)
                    except Exception as err:
                        log_error(f'Error handling Windows remote control message: {err}')
                        resp = None
                    if isinstance(resp, (bytes, bytearray, memoryview)):
                        peer.wbuf.extend(resp)
                        self._flush_peer(peer)
