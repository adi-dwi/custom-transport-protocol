#include "reliability/sender.h"

#include "network/udp_socket.h"
#include "protocol/parser.h"
#include "protocol/serializer.h"

#include <poll.h>
#include <sys/socket.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace rudp {

ReliableSender::ReliableSender(int socket_fd, std::string host, std::uint16_t port)
    : socket_fd_(socket_fd), host_(std::move(host)), port_(port) {}

void ReliableSender::send(const PacketHeader& header, const char* payload) {
  using Clock = std::chrono::steady_clock;
  const auto datagram = serialize_packet(header, payload, header.payload_size);
  bool retransmitted = false;
  for (;;) {
    send_datagram(socket_fd_, host_, port_, datagram.data(), datagram.size());
    const auto sent_at = Clock::now();
    const auto deadline = sent_at + rto_estimator_.timeout();
    for (;;) {
      const auto remaining =
          std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
      pollfd descriptor{socket_fd_, POLLIN, 0};
      const int ready = poll(&descriptor, 1, static_cast<int>(std::max<long long>(remaining, 0)));
      if (ready < 0) throw std::runtime_error("poll failed while waiting for ACK");
      if (ready == 0) break;

      std::array<char, kHeaderSize + kMaxPayloadSize> received{};
      const auto count = recvfrom(socket_fd_, received.data(), received.size(), 0, nullptr, nullptr);
      if (count < 0) throw std::runtime_error("recvfrom failed while waiting for ACK");
      const auto acknowledgement = parse_packet(received.data(), static_cast<std::size_t>(count));
      if ((acknowledgement.header.flags & ACK) == 0 ||
          acknowledgement.header.ack_num != header.seq_num + 1) {
        continue;
      }
      // Karn's algorithm: an ACK for a retransmitted packet is an ambiguous RTT sample.
      if (!retransmitted) {
        rto_estimator_.record_rtt(
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - sent_at));
      }
      return;
    }
    rto_estimator_.back_off();
    retransmitted = true;
    ++retransmissions_;
    std::cout << "timeout: seq=" << header.seq_num << " retransmitting\n";
  }
}

}  // namespace rudp
