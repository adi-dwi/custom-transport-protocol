"""Runs the real client and server and compares the received file with the original.

Needs Linux, because it reads /proc/net/udp to see when the server is ready.
"""

import argparse
import pathlib
import random
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest

from relay import Relay

FIN, DATA = 4, 8
MAX_PAYLOAD = 1024
CLIENT_TIMEOUT = 60
bin_dir = None


def make_datagram(flags, payload=b"", payload_size=None):
    size = len(payload) if payload_size is None else payload_size
    return struct.pack("!IIHHB", 1, 0, 0, size, flags) + payload


JUNK = [
    b"",
    b"hi",  # Shorter than a header.
    make_datagram(DATA, b"junk", payload_size=99),  # Wrong length.
    make_datagram(DATA, b"x" * (MAX_PAYLOAD + 76), payload_size=MAX_PAYLOAD),  # Oversized.
    make_datagram(0),  # Neither DATA nor FIN.
    make_datagram(FIN, b"junk"),  # FIN must be empty.
]


def wait_until(condition, description, timeout=10):
    deadline = time.monotonic() + timeout
    while not condition():
        if time.monotonic() > deadline:
            raise AssertionError(f"timed out waiting until {description}")
        time.sleep(0.01)


def port_is_bound(port):
    lines = pathlib.Path("/proc/net/udp").read_text().splitlines()[1:]
    return any(line.split()[1].endswith(f":{port:04X}") for line in lines)


class TransferTestCase(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = pathlib.Path(directory.name)
        self.received = self.directory / "received.bin"
        self.server_log = self.directory / "server.log"

    def start_server(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", 0))
            self.port = probe.getsockname()[1]
        with open(self.server_log, "wb") as log:
            self.server = subprocess.Popen(
                [bin_dir / "udp_server", str(self.port), self.received],
                stdout=log, stderr=subprocess.STDOUT)
        self.addCleanup(self.server.wait)
        self.addCleanup(self.server.kill)
        wait_until(lambda: port_is_bound(self.port), "the server is ready")

    def write_input(self, size, seed=1):
        self.input = self.directory / f"input{seed}.bin"
        self.input.write_bytes(random.Random(seed).randbytes(size))

    def run_client(self, port, timeout=CLIENT_TIMEOUT):
        return subprocess.run([bin_dir / "udp_client", "127.0.0.1", str(port), self.input],
                              capture_output=True, text=True, timeout=timeout)

    def assert_file_arrived(self):
        # The server prints this line once the file has been saved.
        wait_until(lambda: b"Received " in self.server_log.read_bytes(), "the file is saved")
        self.assertEqual(self.received.read_bytes(), self.input.read_bytes())

    def transfer(self, size, **network):
        """Sends a file through a relay and checks that it arrives unchanged."""
        self.write_input(size)
        self.start_server()
        with Relay(self.port, **network) as relay:
            client = self.run_client(relay.port)
        self.assertEqual(client.returncode, 0, client.stderr)
        self.assert_file_arrived()
        self.client_log = client.stdout
        return relay


class CleanNetworkTest(TransferTestCase):
    def test_file_sizes(self):
        for size in (0, 1, MAX_PAYLOAD - 1, MAX_PAYLOAD, MAX_PAYLOAD + 1, 1_000_000):
            with self.subTest(size=size):
                self.write_input(size)
                self.start_server()
                client = self.run_client(self.port)
                self.assertEqual(client.returncode, 0, client.stderr)
                self.assert_file_arrived()

    def test_server_exits_by_itself(self):
        self.write_input(10_000)
        self.start_server()
        self.run_client(self.port)
        self.assertEqual(self.server.wait(timeout=15), 0)


class BadNetworkTest(TransferTestCase):
    def test_lost_packets(self):
        relay = self.transfer(200_000, loss=0.05)
        self.assertGreater(relay.lost, 0)

    def test_duplicated_packets(self):
        self.transfer(200_000, duplicate=0.3)

    def test_reordered_packets(self):
        self.transfer(200_000, jitter=0.01)

    def test_everything_at_once(self):
        relay = self.transfer(100_000, loss=0.03, duplicate=0.1, jitter=0.01)
        self.assertGreater(relay.lost, 0)


class FastRetransmitTest(TransferTestCase):
    def test_lost_packet_is_resent_without_a_timeout(self):
        relay = self.transfer(100_000, lose_once=[1, 40])
        self.assertEqual(relay.lost, 2)
        self.assertIn("fast retransmit: seq=1\n", self.client_log)
        self.assertIn("fast retransmit: seq=40\n", self.client_log)
        self.assertNotIn("timeout:", self.client_log)

    def test_lost_last_packet_still_uses_the_timeout(self):
        # Nothing follows FIN, so there are no repeated ACKs.
        self.transfer(10_000, lose_once=[11])
        self.assertIn("timeout: seq=11 ", self.client_log)
        self.assertNotIn("fast retransmit:", self.client_log)


class RegressionTest(TransferTestCase):
    def test_client_finishes_when_final_ack_is_lost(self):
        relay = self.transfer(10_000, lose_final_acks=2)
        self.assertEqual(relay.final_acks_lost, 2)

    def test_client_gives_up_when_every_final_ack_is_lost(self):
        self.write_input(10_000)
        self.start_server()
        with Relay(self.port, lose_final_acks=1000) as relay:
            client = self.run_client(relay.port)
        self.assertEqual(client.returncode, 1)
        self.assertIn("delivery is unconfirmed", client.stderr)
        self.assert_file_arrived()

    def test_second_client_is_not_told_its_file_arrived(self):
        self.write_input(10_000)
        self.start_server()
        self.assertEqual(self.run_client(self.port).returncode, 0)
        self.assert_file_arrived()
        first_file = self.received.read_bytes()

        self.write_input(5_000, seed=2)
        with self.assertRaises(subprocess.TimeoutExpired):  # Still waiting for an ACK.
            self.run_client(self.port, timeout=2)
        self.assertEqual(self.received.read_bytes(), first_file)

    def test_junk_packets_are_ignored(self):
        relay = self.transfer(100_000, junk=JUNK)
        self.assertGreater(relay.junk_sent, 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("bin_dir", type=pathlib.Path, help="folder with udp_client and udp_server")
    arguments, remaining = parser.parse_known_args()
    bin_dir = arguments.bin_dir.resolve()
    unittest.main(argv=[sys.argv[0], *remaining], verbosity=2)
