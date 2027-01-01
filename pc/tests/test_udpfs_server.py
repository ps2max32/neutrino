import errno
import struct
import unittest
from types import SimpleNamespace

from udpfs_server import (
    BLOCK_DEVICE_HANDLE,
    MAX_READ_SIZE,
    MAX_SECTOR_READ,
    UDPRDMA_SVC_UDPFS,
    DataFlags,
    DataHeader,
    DiscHeader,
    Header,
    MsgType,
    PacketType,
    UdpfsServer,
)


class ReadRecorder:
    def __init__(self):
        self.read_sizes = []
        self.seek_offsets = []

    def read(self, size):
        self.read_sizes.append(size)
        return b'x'

    def seek(self, offset):
        self.seek_offsets.append(offset)


class TestServer(UdpfsServer):
    def _send_read_result(self, addr, result, data):
        self.responses.append((result, data))

    def _update_status(self):
        pass


class ReadLimitTests(unittest.TestCase):
    def make_server(self):
        server = object.__new__(TestServer)
        server.file = ReadRecorder()
        server.handles = {
            BLOCK_DEVICE_HANDLE: SimpleNamespace(obj=server.file, is_dir=False)
        }
        server.stats = {'read': 0, 'bread': 0, 'bytes_read': 0}
        server.bd_sector_size = 512
        server.verbose = False
        server.responses = []
        return server

    def test_read_accepts_protocol_limit(self):
        server = self.make_server()
        payload = struct.pack(
            '<BBBBiI', MsgType.READ_REQ, 0, 0, 0, BLOCK_DEVICE_HANDLE, MAX_READ_SIZE
        )

        server._handle_read(('127.0.0.1', 1), payload)

        self.assertEqual(server.file.read_sizes, [MAX_READ_SIZE])
        self.assertEqual(server.responses[0][0], 1)

    def test_read_rejects_size_above_protocol_limit(self):
        server = self.make_server()
        payload = struct.pack(
            '<BBBBiI', MsgType.READ_REQ, 0, 0, 0, BLOCK_DEVICE_HANDLE, MAX_READ_SIZE + 1
        )

        server._handle_read(('127.0.0.1', 1), payload)

        self.assertEqual(server.file.read_sizes, [])
        self.assertEqual(server.responses, [(-errno.EINVAL, b'')])

    def test_bread_accepts_protocol_limit(self):
        server = self.make_server()
        payload = struct.pack(
            '<BBHiII', MsgType.BREAD_REQ, 0, MAX_SECTOR_READ,
            BLOCK_DEVICE_HANDLE, 0, 0
        )

        server._handle_bread(('127.0.0.1', 1), payload)

        self.assertEqual(server.file.read_sizes, [MAX_SECTOR_READ * 512])
        self.assertEqual(server.responses[0][0], 1)

    def test_bread_rejects_sector_count_above_protocol_limit(self):
        server = self.make_server()
        payload = struct.pack(
            '<BBHiII',
            MsgType.BREAD_REQ,
            0,
            MAX_SECTOR_READ + 1,
            BLOCK_DEVICE_HANDLE,
            0,
            0,
        )

        server._handle_bread(('127.0.0.1', 1), payload)

        self.assertEqual(server.file.read_sizes, [])
        self.assertEqual(server.file.seek_offsets, [])
        self.assertEqual(server.responses, [(-errno.EINVAL, b'')])


class SequenceTests(unittest.TestCase):
    PEER = ('10.0.0.1', 1000)
    OTHER = ('10.0.0.2', 1000)

    def setUp(self):
        self.server = UdpfsServer(port=0, bind_ip='127.0.0.1', root_dir='.')
        self.addCleanup(self.server.sock.close)
        self.addCleanup(self.server.dsock.close)
        self.acks = []
        self.handled = []
        self.server._print_event = lambda *args: None
        self.server._send_inform = lambda addr: None
        self.server._send_ack = lambda addr, is_ack=True: self.acks.append((addr, is_ack))
        self.server._handle_close = lambda addr, payload: self.handled.append(addr)

    def discover(self, addr):
        self.server._handle_discovery(
            Header(PacketType.DISCOVERY, 0).pack() + DiscHeader(UDPRDMA_SVC_UDPFS).pack(), addr)

    def request(self, addr, seq_nr):
        payload = struct.pack('<BBBBi', MsgType.CLOSE_REQ, 0, 0, 0, 1)
        self.server._handle_data(
            Header(PacketType.DATA, seq_nr).pack()
            + DataHeader(0xFFF, DataFlags.ACK | DataFlags.FIN, 0, len(payload)).pack()
            + payload, addr)

    def test_reconnect_after_one_request(self):
        for _ in range(2):
            self.discover(self.PEER)
            self.request(self.PEER, 0)

        self.assertEqual(self.handled, [self.PEER] * 2)

    def test_duplicate_is_not_handled_twice(self):
        self.discover(self.PEER)
        self.request(self.PEER, 0)
        self.request(self.PEER, 0)

        self.assertEqual(self.handled, [self.PEER])
        self.assertEqual(self.acks, [(self.PEER, True)] * 2)

    def test_discovery_of_other_client_keeps_connection(self):
        self.discover(self.PEER)
        for seq_nr in range(3):
            self.request(self.PEER, seq_nr)
        self.discover(self.OTHER)
        self.request(self.PEER, 3)

        self.assertEqual(self.handled, [self.PEER] * 4)

    def test_other_client_connects_after_one_request(self):
        self.discover(self.PEER)
        self.request(self.PEER, 0)
        self.discover(self.OTHER)
        self.request(self.OTHER, 0)

        self.assertEqual(self.handled, [self.PEER, self.OTHER])


if __name__ == '__main__':
    unittest.main()
