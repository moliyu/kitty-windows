#!/usr/bin/env python3
# License: GPLv3
"""Windows non-blocking TCP/AF_UNIX remote control server for kitty (--listen-on)."""

import selectors
import socket
from typing import TYPE_CHECKING

from kitty.fast_data_types import add_timer
from kitty.utils import log_error, parse_address_spec

if TYPE_CHECKING:
    from kitty.boss import Boss

CMD_PREFIX = b'\x1bP@kitty-cmd'
CMD_TERMINATOR = b'\x1b\\'


class _Peer:
    __slots__ = ('id', 'sock', 'rbuf', 'wbuf', 'closing')

    def __init__(self, peer_id: int, sock: socket.socket) -> None:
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
        self.sock = s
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
