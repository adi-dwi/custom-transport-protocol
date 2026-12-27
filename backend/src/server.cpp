#include "network/udp_socket.h"
#include "protocol/packet.h"
#include "protocol/parser.h"
#include "protocol/serializer.h"
#include "reliability/receiver.h"

#include <arpa/inet.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
// How long to stay available after FIN so a lost final ACK can be sent again.
constexpr std::chrono::milliseconds kLingerTime{5000};

// One byte larger than any valid packet, so an oversized datagram fails the
// length check instead of being silently truncated to a valid size.
using DatagramBuffer = std::array<char, rudp::kHeaderSize + rudp::kMaxPayloadSize + 1>;

std::uint16_t parse_port(const char* text) {
  const unsigned long value = std::stoul(text);
  if (value == 0 || value > 65535) {
    throw std::runtime_error("port must be between 1 and 65535");
  }
  return static_cast<std::uint16_t>(value);
}

// Anyone can send bytes to a UDP port, so an invalid datagram is dropped
// rather than treated as a fatal error.
bool parse_transfer_packet(const DatagramBuffer& datagram, std::size_t size,
                           rudp::ParsedPacket& packet) {
  try {
    packet = rudp::parse_packet(datagram.data(), size);
  } catch (const std::runtime_error& error) {
    std::cerr << "dropped invalid datagram: " << error.what() << '\n';
    return false;
  }
  if ((packet.header.flags & (rudp::DATA | rudp::FIN)) == 0) {
    std::cerr << "dropped packet without DATA or FIN flag\n";
    return false;
  }
  if ((packet.header.flags & rudp::FIN) != 0 && packet.header.payload_size != 0) {
    std::cerr << "dropped FIN packet with a payload\n";
    return false;
  }
  return true;
}

void send_ack(int socket_fd, const sockaddr_in& peer, const rudp::ReceiveResult& result) {
  const rudp::PacketHeader ack{0, result.cumulative_ack, result.advertised_window, 0, rudp::ACK};
  const auto datagram = rudp::serialize_packet(ack, nullptr, 0);
  const auto sent = sendto(socket_fd, datagram.data(), datagram.size(), 0,
                           reinterpret_cast<const sockaddr*>(&peer), sizeof(peer));
  if (sent != static_cast<ssize_t>(datagram.size())) {
    throw std::runtime_error("failed to send ACK");
  }
}

// Answers retransmissions from the finished peer until it has been quiet for
// kLingerTime. Other peers are ignored: this transfer's ACK number would make
// a new client believe that its own packets had been delivered.
void linger_after_fin(int socket_fd, const sockaddr_in& finished_peer,
                      rudp::ReliableReceiver& receiver) {
  using Clock = std::chrono::steady_clock;
  DatagramBuffer datagram{};
  auto deadline = Clock::now() + kLingerTime;
  for (;;) {
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
    if (remaining <= 0) return;
    pollfd descriptor{socket_fd, POLLIN, 0};
    const int ready = poll(&descriptor, 1, static_cast<int>(remaining));
    if (ready < 0) throw std::runtime_error("poll failed while lingering after FIN");
    if (ready == 0) return;

    sockaddr_in peer{};
    socklen_t peer_length = sizeof(peer);
    const auto received = recvfrom(socket_fd, datagram.data(), datagram.size(), 0,
                                   reinterpret_cast<sockaddr*>(&peer), &peer_length);
    if (received < 0) throw std::runtime_error("recvfrom failed while lingering after FIN");
    if (peer.sin_addr.s_addr != finished_peer.sin_addr.s_addr ||
        peer.sin_port != finished_peer.sin_port) {
      continue;
    }
    rudp::ParsedPacket packet{};
    if (!parse_transfer_packet(datagram, static_cast<std::size_t>(received), packet)) continue;
    send_ack(socket_fd, peer, receiver.receive(packet.header, packet.payload));
    std::cout << "re-sent final ACK for seq=" << packet.header.seq_num << '\n';
    deadline = Clock::now() + kLingerTime;
  }
}
}  // namespace

int main(int argc, char* argv[]) {
  if (argc != 3) {
    std::cerr << "Usage: udp_server <port> <output-file>\n";
    return 1;
  }

  try {
    const int socket_fd = rudp::make_udp_socket();
    rudp::bind_udp_socket(socket_fd, parse_port(argv[1]));

    std::ofstream output(argv[2], std::ios::binary | std::ios::trunc);
    if (!output) {
      throw std::runtime_error("could not open output file");
    }

    DatagramBuffer datagram{};
    std::size_t packets_received = 0;
    rudp::ReliableReceiver receiver;
    for (;;) {
      sockaddr_in peer{};
      socklen_t peer_length = sizeof(peer);
      const auto received = recvfrom(socket_fd, datagram.data(), datagram.size(), 0,
                                     reinterpret_cast<sockaddr*>(&peer), &peer_length);
      if (received < 0) {
        throw std::runtime_error("recvfrom failed");
      }
      rudp::ParsedPacket packet{};
      if (!parse_transfer_packet(datagram, static_cast<std::size_t>(received), packet)) continue;
      std::cout << "header: seq=" << packet.header.seq_num
                << " ack=" << packet.header.ack_num
                << " window=" << packet.header.window_size
                << " payload=" << packet.header.payload_size
                << " flags=" << static_cast<unsigned>(packet.header.flags) << '\n';
      const auto result = receiver.receive(packet.header, packet.payload);
      send_ack(socket_fd, peer, result);
      if (result.delivered.empty()) {
        std::cout << "discarded: seq=" << packet.header.seq_num
                  << " cumulative_ack=" << result.cumulative_ack << '\n';
        continue;
      }
      bool finished = false;
      for (const auto& delivered : result.delivered) {
        if ((delivered.flags & rudp::FIN) != 0) {
          finished = true;
          continue;
        }
        output.write(delivered.payload.data(), delivered.payload.size());
        if (!output) throw std::runtime_error("failed to write output file");
        ++packets_received;
      }
      if (finished) {
        output.close();
        if (!output) throw std::runtime_error("failed to write output file");
        std::cout << "Received " << packets_received << " datagrams.\n" << std::flush;
        linger_after_fin(socket_fd, peer, receiver);
        break;
      }
    }

    close(socket_fd);
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "udp_server: " << error.what() << '\n';
    return 1;
  }
}
