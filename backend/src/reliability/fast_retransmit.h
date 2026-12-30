#pragma once

#include <cstdint>

namespace rudp {

// Counts repeated ACKs to notice a lost packet before its timeout.
class DuplicateAckCounter {
 public:
  // Returns true when the packet numbered ack_num should be sent again now.
  bool on_ack(std::uint32_t ack_num);

  // Call after a timeout, with the highest sequence number sent so far.
  void on_timeout(std::uint32_t highest_sent);

 private:
  static constexpr int kThreshold = 3;
  std::uint32_t last_ack_ = 1;  // The receiver expects packet 1 first.
  std::uint32_t ignore_through_ = 0;
  int duplicates_ = 0;
};

}  // namespace rudp
