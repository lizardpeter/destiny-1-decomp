# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
"""Carries one lab client's contained network (D1_NET_CONTAINED) to the local servers.

Each client of d1-two-clients.ps1 has its own loopback address, so the two games' own ports (3074, 2001, ...)
do not collide; the one server set listens on the lab address. Runs until it is stopped.

    d1-two-clients-forward.py LAB_ADDRESS CLIENT_HOST_ADDRESS [CLIENT_HOST_ADDRESS ...]
"""
import asyncio
import ipaddress
import sys

# Role 0 of Allowlist::standard() in ps4/d1-server/crates/d1-relay/src/ports.rs.
TCP_PORTS = (80, 443, 3075, 4110, 8080, 8788, 31315, 32556)
UDP_PORTS = (3075,)


async def _pump(reader, writer):
    try:
        while data := await reader.read(65536):
            writer.write(data)
            await writer.drain()
        writer.write_eof()
    except OSError:
        writer.close()


async def serve_tcp(listen, target):
    async def handle(reader, writer):
        try:
            up_reader, up_writer = await asyncio.open_connection(*target)
        except OSError as e:
            print(f"refused: {listen} -> {target}: {e}", flush=True)
            writer.close()
            return
        await asyncio.gather(_pump(reader, up_writer), _pump(up_reader, writer))
        up_writer.close()
        writer.close()

    return await asyncio.start_server(handle, *listen)


class _Back(asyncio.DatagramProtocol):
    """The server's side of one guest socket: what it receives goes back to that guest socket."""

    def __init__(self, front, guest):
        self.front, self.guest = front, guest

    def datagram_received(self, data, addr):
        self.front.sendto(data, self.guest)


class _Front(asyncio.DatagramProtocol):
    def __init__(self, target):
        self.target, self.backs = target, {}

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, addr):
        if addr not in self.backs:
            loop = asyncio.get_running_loop()
            self.backs[addr] = loop.create_task(
                loop.create_datagram_endpoint(lambda: _Back(self.transport, addr), remote_addr=self.target)
            )
        # Callbacks of one task run in the order they were added, so datagrams keep their order.
        self.backs[addr].add_done_callback(lambda t: None if t.exception() else t.result()[0].sendto(data))


async def serve_udp(listen, target):
    transport, _ = await asyncio.get_running_loop().create_datagram_endpoint(lambda: _Front(target), local_addr=listen)
    return transport


async def main(lab, clients):
    for client in clients:
        for port in TCP_PORTS:
            await serve_tcp((client, port), (lab, port))
        for port in UDP_PORTS:
            await serve_udp((client, port), (lab, port))
    print("ready", flush=True)
    await asyncio.Event().wait()


if __name__ == "__main__":
    if len(sys.argv) < 3 or not all(ipaddress.ip_address(a).is_loopback for a in sys.argv[2:]):
        sys.exit(__doc__)
    asyncio.run(main(sys.argv[1], sys.argv[2:]))
