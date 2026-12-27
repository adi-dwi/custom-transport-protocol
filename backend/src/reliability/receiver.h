#pragma once

#include "protocol/packet.h"

#include <cstdint>

namespace rudp {

struct ReceiveResult {
  std::uint32_t cumulative_ack;
  bool deliver;
};

class ReliableReceiver {
 public:
  ReceiveResult receive(const PacketHeader& header);

 private:
  std::uint32_t expected_sequence_ = 1;
};

}  // namespace rudp
