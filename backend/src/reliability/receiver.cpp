#include "reliability/receiver.h"

namespace rudp {

ReceiveResult ReliableReceiver::receive(const PacketHeader& header) {
  const bool deliver = header.seq_num == expected_sequence_;
  if (deliver) ++expected_sequence_;
  return {expected_sequence_, deliver};
}

}  // namespace rudp
