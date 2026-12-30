#include "reliability/fast_retransmit.h"

namespace rudp {

bool DuplicateAckCounter::on_ack(std::uint32_t ack_num) {
  if (ack_num < last_ack_) return false;  // An old ACK that arrived late.
  if (ack_num > last_ack_) {
    last_ack_ = ack_num;
    duplicates_ = 0;
    return false;
  }
  if (ack_num <= ignore_through_) return false;
  // Equal, not greater: resend only once for each missing packet.
  return ++duplicates_ == kThreshold;
}

void DuplicateAckCounter::on_timeout(std::uint32_t highest_sent) {
  // A timeout can resend packets that did arrive. Their repeated ACKs, up to
  // highest_sent + 1, do not mean that anything is missing (see RFC 6582).
  ignore_through_ = highest_sent + 1;
  duplicates_ = 0;
}

}  // namespace rudp
