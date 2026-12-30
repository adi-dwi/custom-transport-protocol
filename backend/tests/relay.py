"""A UDP relay that simulates a bad network between the client and the server."""

import heapq
import random
import select
import socket
import threading
import time

FIN = 4


class Relay:
    """Forwards datagrams both ways while losing, copying or delaying some.

    loss and duplicate are probabilities from 0 to 1. jitter is the longest
    random delay in seconds, which also changes the packet order.
    lose_final_acks is how many ACKs for the FIN packet to lose.
    lose_once is a list of sequence numbers whose first copy is lost.
    junk is a list of datagrams to send to both sides with every tenth packet.
    """

    def __init__(self, server_port, loss=0, duplicate=0, jitter=0, lose_final_acks=0,
                 lose_once=(), junk=(), seed=1):
        self.server_address = ("127.0.0.1", server_port)
        self.loss = loss
        self.duplicate = duplicate
        self.jitter = jitter
        self.lose_final_acks = lose_final_acks
        self.lose_once = set(lose_once)
        self.junk = junk
        self.random = random.Random(seed)
        self.lost = 0
        self.final_acks_lost = 0
        self.junk_sent = 0

        self.client_side = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.client_side.bind(("127.0.0.1", 0))
        self.port = self.client_side.getsockname()[1]
        self.server_side = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.server_side.bind(("127.0.0.1", 0))
        self.client_address = None
        self.fin_sequence = None
        self.queue = []  # (time to send, order, socket, address, datagram)
        self.count = 0
        self.stopping = threading.Event()
        self.thread = threading.Thread(target=self._run)

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *_):
        self.stopping.set()
        self.thread.join()
        self.client_side.close()
        self.server_side.close()

    def _run(self):
        while not self.stopping.is_set():
            wait = 0.05
            if self.queue:
                wait = min(wait, max(0, self.queue[0][0] - time.monotonic()))
            ready, _, _ = select.select([self.client_side, self.server_side], [], [], wait)
            for source in ready:
                self._receive(source)
            while self.queue and self.queue[0][0] <= time.monotonic():
                _, _, target, address, datagram = heapq.heappop(self.queue)
                target.sendto(datagram, address)

    def _receive(self, source):
        datagram, sender = source.recvfrom(2048)
        if source is self.client_side:
            self.client_address = sender
            if datagram[12] & FIN:
                self.fin_sequence = int.from_bytes(datagram[:4], "big")
            target, address = self.server_side, self.server_address
            sequence = int.from_bytes(datagram[:4], "big")
            if sequence in self.lose_once:
                self.lose_once.remove(sequence)
                self.lost += 1
                return
        else:
            if self._is_final_ack(datagram) and self.final_acks_lost < self.lose_final_acks:
                self.final_acks_lost += 1
                return
            target, address = self.client_side, self.client_address

        self.count += 1
        if self.junk and self.count % 10 == 1:
            for junk in self.junk:
                self.server_side.sendto(junk, self.server_address)
                self.client_side.sendto(junk, self.client_address)
                self.junk_sent += 1
        if self.random.random() < self.loss:
            self.lost += 1
            return
        copies = 2 if self.random.random() < self.duplicate else 1
        for copy in range(copies):
            send_at = time.monotonic() + self.random.random() * self.jitter
            heapq.heappush(self.queue, (send_at, self.count + copy / 2, target, address, datagram))

    def _is_final_ack(self, datagram):
        acknowledged = int.from_bytes(datagram[4:8], "big")
        return self.fin_sequence is not None and acknowledged > self.fin_sequence
