# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
"""The two-client lab's forwarder: both directions, over TCP and UDP, and the relay's port list."""
import asyncio
import importlib.util
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("forward", ROOT / "tools/ps4_setup/d1-two-clients-forward.py")
forward = importlib.util.module_from_spec(spec)
spec.loader.exec_module(forward)
HOST = "127.0.0.1"


class Echo(asyncio.DatagramProtocol):
    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, addr):
        self.transport.sendto(b"re:" + data, addr)


class Collect(asyncio.DatagramProtocol):
    def __init__(self):
        self.got = asyncio.Queue()

    def datagram_received(self, data, addr):
        self.got.put_nowait(data)


async def echo(reader, writer):
    writer.write(b"re:" + await reader.read())
    await writer.drain()
    writer.close()


async def scenario():
    server = await asyncio.start_server(echo, HOST, 0)
    front = await forward.serve_tcp((HOST, 0), server.sockets[0].getsockname())
    reader, writer = await asyncio.open_connection(*front.sockets[0].getsockname())
    writer.write(b"hello")
    writer.write_eof()
    tcp = await reader.read()
    writer.close()

    loop = asyncio.get_running_loop()
    udp_server, _ = await loop.create_datagram_endpoint(Echo, local_addr=(HOST, 0))
    udp_front = await forward.serve_udp((HOST, 0), udp_server.get_extra_info("sockname"))
    target = udp_front.get_extra_info("sockname")
    clients = [await loop.create_datagram_endpoint(Collect, remote_addr=target) for _ in range(2)]
    for n, (transport, _) in enumerate(clients):
        for i in range(3):
            transport.sendto(b"%d-%d" % (n, i))
    udp = [[await p.got.get() for _ in range(3)] for _, p in clients]
    for transport in [udp_server, udp_front, *(t for t, _ in clients)]:
        transport.close()
    front.close()
    server.close()
    return tcp, udp


class TwoClientsForward(unittest.TestCase):
    def test_both_directions_and_each_client_gets_its_own_replies(self):
        tcp, udp = asyncio.run(asyncio.wait_for(scenario(), 20))
        assert tcp == b"re:hello"
        assert udp == [[b"re:0-0", b"re:0-1", b"re:0-2"], [b"re:1-0", b"re:1-1", b"re:1-2"]]

    def test_ports_are_the_relays_role_0(self):
        text = (ROOT / "ps4/d1-server/crates/d1-relay/src/ports.rs").read_text(encoding="utf-8")
        common = {int(p) for p in re.search(r"let common = \[([^\]]+)\]", text).group(1).split(",")}
        role0 = common | {int(p) for p in re.findall(r"r0\.push\((\d+)\)", text)}
        assert set(forward.TCP_PORTS) == role0
        assert f"udp: vec!{list(forward.UDP_PORTS)}" in text


if __name__ == "__main__":
    unittest.main()
