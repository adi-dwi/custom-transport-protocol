#pragma once

#include "protocol/packet.h"
#include "reliability/retransmission.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace rudp {

class ReliableSender {
 public:
  ReliableSender(int socket_fd, std::string host, std::uint16_t port);

  // Sends one packet and returns once it has been acknowledged.
  void send(const PacketHeader& header, const char* payload);
  std::size_t retransmissions() const { return retransmissions_; }

 private:
  int socket_fd_;
  std::string host_;
  std::uint16_t port_;
  RtoEstimator rto_estimator_;
  std::size_t retransmissions_ = 0;
};

}  // namespace rudp
