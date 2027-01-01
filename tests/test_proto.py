# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the frame and the BLE pre-whitening without a radio. Needs only a C compiler."""
import ctypes as ct
import subprocess
import tempfile
import unittest
from pathlib import Path

SRC = Path(__file__).parents[1] / "components/xiaomi_lightbar_ble/proto.c"
# Example packet from the CRC section of lamperez/xiaomi-lightbar-nrf24
EXAMPLE = bytes.fromhex("533914dd1c49341201b960ff7901003870")
PREAMBLE, COPIES = 5, 2


def whitening(channel, bits):
    """Galois form from the Bluetooth core specification, independent of the C code."""
    lfsr, out = 0x40 | channel, []
    for _ in range(bits):
        out.append(lfsr & 1)
        lfsr = (lfsr >> 1) ^ (0x44 if lfsr & 1 else 0)
    return out


def lsb_bits(data):
    return [b >> i & 1 for b in data for i in range(8)]


def msb_bits(data):
    return [b >> (7 - i) & 1 for b in data for i in range(8)]


class ProtoTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        lib = Path(cls.tmp.name) / "proto.so"
        subprocess.run(["cc", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", str(SRC), "-o", str(lib)], check=True)
        cls.lib = ct.CDLL(str(lib))
        cls.lib.payload_make.restype = ct.c_size_t
        cls.lib.payload_make.argtypes = [
            ct.c_void_p, ct.c_size_t, ct.c_char_p, ct.c_char_p, ct.c_int, ct.c_char_p, ct.c_int, ct.c_int, ct.c_int,
        ]

    def frame(self, remote, seq, op, step):
        buf = ct.create_string_buffer(17)
        self.lib.frame_make(buf, remote, seq, op, step)
        return buf.raw

    def test_reference_whitening(self):
        seq = whitening(37, 128)
        data = bytes(sum(b << i for i, b in enumerate(seq[n : n + 8])) for n in range(0, 128, 8))
        self.assertEqual(data.hex(), "8dd257a13da766b0753111489677f8e3")

    def test_documented_packet(self):
        self.assertEqual(self.frame(0x01B960, 0x79, 1, 0), EXAMPLE)

    def test_frame_appears_on_air(self):
        frame = self.frame(0xABCDEF, 7, 4, -16)
        buf = ct.create_string_buffer(245)
        size = self.lib.payload_make(buf, 245, frame, bytes([1, 31]), 2, bytes([6, 12]), 2, COPIES, PREAMBLE)
        self.assertEqual(size, 176)
        want = "".join(map(str, msb_bits(b"\x55" * PREAMBLE + frame)))
        for header in (6, 12):
            for channel, found in ((1, True), (31, True), (10, False)):
                bits = lsb_bits(bytes(header) + buf.raw[:size])
                air = "".join(str(a ^ b) for a, b in zip(bits, whitening(channel, len(bits))))
                self.assertEqual(want in air, found, (header, channel))

    def test_payload_limit(self):
        buf = ct.create_string_buffer(50)
        size = self.lib.payload_make(buf, 50, EXAMPLE, bytes([1, 31]), 2, bytes([6, 12]), 2, COPIES, PREAMBLE)
        self.assertEqual(size, 44)


if __name__ == "__main__":
    unittest.main()
