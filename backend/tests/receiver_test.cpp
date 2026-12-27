#include "reliability/receiver.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

namespace {

rudp::ReceiveResult receive(rudp::ReliableReceiver& receiver, std::uint32_t sequence,
                            const std::string& payload) {
  const rudp::PacketHeader header{sequence, 0, 0, static_cast<std::uint16_t>(payload.size()),
                                  rudp::DATA};
  return receiver.receive(header, payload.data());
}

std::string delivered_text(const rudp::ReceiveResult& result) {
  std::string text;
  for (const auto& packet : result.delivered) {
    text.append(packet.payload.begin(), packet.payload.end());
  }
  return text;
}

TEST(ReceiverTest, DeliversPacketsInOrder) {
  rudp::ReliableReceiver receiver;

  const auto first = receive(receiver, 1, "a");
  const auto second = receive(receiver, 2, "b");

  EXPECT_EQ(delivered_text(first), "a");
  EXPECT_EQ(first.cumulative_ack, 2u);
  EXPECT_EQ(delivered_text(second), "b");
  EXPECT_EQ(second.cumulative_ack, 3u);
}

TEST(ReceiverTest, HoldsEarlyPacketsUntilTheGapIsFilled) {
  rudp::ReliableReceiver receiver;

  const auto third = receive(receiver, 3, "c");
  const auto second = receive(receiver, 2, "b");
  const auto first = receive(receiver, 1, "a");

  EXPECT_TRUE(third.delivered.empty());
  EXPECT_EQ(third.cumulative_ack, 1u);
  EXPECT_TRUE(second.delivered.empty());
  EXPECT_EQ(delivered_text(first), "abc");
  EXPECT_EQ(first.cumulative_ack, 4u);
}

TEST(ReceiverTest, AdvertisesFreeBufferSlots) {
  rudp::ReliableReceiver receiver;

  EXPECT_EQ(receive(receiver, 2, "b").advertised_window, 7);
  EXPECT_EQ(receive(receiver, 3, "c").advertised_window, 6);
  EXPECT_EQ(receive(receiver, 1, "a").advertised_window, 8);
}

TEST(ReceiverTest, AcknowledgesButDoesNotDeliverDuplicates) {
  rudp::ReliableReceiver receiver;
  receive(receiver, 1, "a");
  receive(receiver, 3, "c");

  const auto old_duplicate = receive(receiver, 1, "a");
  const auto buffered_duplicate = receive(receiver, 3, "c");
  const auto missing = receive(receiver, 2, "b");

  EXPECT_TRUE(old_duplicate.delivered.empty());
  EXPECT_EQ(old_duplicate.cumulative_ack, 2u);
  EXPECT_TRUE(buffered_duplicate.delivered.empty());
  EXPECT_EQ(buffered_duplicate.advertised_window, 7);
  EXPECT_EQ(delivered_text(missing), "bc");
}

TEST(ReceiverTest, IgnoresPacketsBeyondTheWindow) {
  rudp::ReliableReceiver receiver;

  EXPECT_EQ(receive(receiver, 9, "i").advertised_window, 8);  // First one outside.
  EXPECT_EQ(receive(receiver, 8, "h").advertised_window, 7);  // Last one inside.
}

}  // namespace
