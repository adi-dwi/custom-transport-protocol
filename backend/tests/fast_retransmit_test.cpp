#include "reliability/fast_retransmit.h"

#include <gtest/gtest.h>

namespace {

TEST(DuplicateAckCounterTest, ThirdDuplicateAsksForOneResend) {
  rudp::DuplicateAckCounter counter;

  EXPECT_FALSE(counter.on_ack(5));  // The first ACK 5 is new, not a duplicate.
  EXPECT_FALSE(counter.on_ack(5));
  EXPECT_FALSE(counter.on_ack(5));
  EXPECT_TRUE(counter.on_ack(5));
  EXPECT_FALSE(counter.on_ack(5));
}

TEST(DuplicateAckCounterTest, WorksWhenTheFirstPacketIsLost) {
  rudp::DuplicateAckCounter counter;

  EXPECT_FALSE(counter.on_ack(1));
  EXPECT_FALSE(counter.on_ack(1));
  EXPECT_TRUE(counter.on_ack(1));
}

TEST(DuplicateAckCounterTest, NewAckRestartsTheCount) {
  rudp::DuplicateAckCounter counter;
  counter.on_ack(5);
  counter.on_ack(5);
  counter.on_ack(5);

  EXPECT_FALSE(counter.on_ack(6));
  EXPECT_FALSE(counter.on_ack(6));
  EXPECT_FALSE(counter.on_ack(6));
  EXPECT_TRUE(counter.on_ack(6));
}

TEST(DuplicateAckCounterTest, OldAckDoesNotCount) {
  rudp::DuplicateAckCounter counter;
  counter.on_ack(5);
  counter.on_ack(5);
  counter.on_ack(5);

  EXPECT_FALSE(counter.on_ack(4));
  EXPECT_TRUE(counter.on_ack(5));
}

TEST(DuplicateAckCounterTest, IgnoresDuplicatesCausedByATimeout) {
  rudp::DuplicateAckCounter counter;
  counter.on_timeout(8);  // Packets 1 to 8 may be resent.

  for (int i = 0; i < 8; ++i) EXPECT_FALSE(counter.on_ack(9));

  counter.on_ack(10);  // Newer packets are being acknowledged again.
  counter.on_ack(10);
  counter.on_ack(10);
  EXPECT_TRUE(counter.on_ack(10));
}

}  // namespace
