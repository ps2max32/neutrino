import errno
import struct
import unittest
from types import SimpleNamespace

from udpfs_server import (
    BLOCK_DEVICE_HANDLE,
    MAX_READ_SIZE,
    MAX_SECTOR_READ,
    MsgType,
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


if __name__ == '__main__':
    unittest.main()
