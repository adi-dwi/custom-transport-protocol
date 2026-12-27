#include "protocol/packet.h"
#include "protocol/parser.h"
#include "protocol/serializer.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

TEST(PacketTest, HeaderAndPayloadSurviveRoundTrip) {
  const std::string payload = "hello";
  const rudp::PacketHeader header{70000, 80000, 300, 5, rudp::DATA};

  const auto bytes = rudp::serialize_packet(header, payload.data(), payload.size());
  const auto packet = rudp::parse_packet(bytes.data(), bytes.size());

  EXPECT_EQ(packet.header.seq_num, 70000u);
  EXPECT_EQ(packet.header.ack_num, 80000u);
  EXPECT_EQ(packet.header.window_size, 300);
  EXPECT_EQ(packet.header.payload_size, 5);
  EXPECT_EQ(packet.header.flags, rudp::DATA);
  EXPECT_EQ(std::string(packet.payload, packet.header.payload_size), payload);
}

// A round trip alone would still pass if both sides used the wrong byte order.
TEST(PacketTest, HeaderIsWrittenInNetworkByteOrder) {
  const rudp::PacketHeader header{0x01020304, 0x05060708, 0x090A, 0, rudp::ACK};

  const auto bytes = rudp::serialize_packet(header, nullptr, 0);

  const std::vector<char> expected{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 0, 2};
  EXPECT_EQ(bytes, expected);
}

TEST(PacketTest, LargestPayloadIsAccepted) {
  const std::vector<char> payload(rudp::kMaxPayloadSize, 'x');
  const rudp::PacketHeader header{1, 0, 0, static_cast<std::uint16_t>(payload.size()), rudp::DATA};

  const auto bytes = rudp::serialize_packet(header, payload.data(), payload.size());

  EXPECT_EQ(rudp::parse_packet(bytes.data(), bytes.size()).header.payload_size, 1024);
}

TEST(PacketTest, SerializerRejectsTooLargePayload) {
  const std::vector<char> payload(rudp::kMaxPayloadSize + 1);
  const rudp::PacketHeader header{1, 0, 0, static_cast<std::uint16_t>(payload.size()), rudp::DATA};

  EXPECT_THROW(rudp::serialize_packet(header, payload.data(), payload.size()), std::runtime_error);
}

TEST(PacketTest, SerializerRejectsWrongPayloadSize) {
  const rudp::PacketHeader header{1, 0, 0, 4, rudp::DATA};

  EXPECT_THROW(rudp::serialize_packet(header, "hello", 5), std::runtime_error);
}

TEST(PacketTest, ParserRejectsIncompleteHeader) {
  const std::vector<char> bytes(rudp::kHeaderSize - 1);

  EXPECT_THROW(rudp::parse_packet(bytes.data(), 0), std::runtime_error);
  EXPECT_THROW(rudp::parse_packet(bytes.data(), bytes.size()), std::runtime_error);
}

TEST(PacketTest, ParserRejectsMissingOrExtraPayloadBytes) {
  const rudp::PacketHeader header{1, 0, 0, 5, rudp::DATA};
  auto bytes = rudp::serialize_packet(header, "hello", 5);

  EXPECT_THROW(rudp::parse_packet(bytes.data(), bytes.size() - 1), std::runtime_error);
  bytes.push_back('!');
  EXPECT_THROW(rudp::parse_packet(bytes.data(), bytes.size()), std::runtime_error);
}

TEST(PacketTest, ParserRejectsPayloadAboveTheLimit) {
  std::vector<char> bytes(rudp::kHeaderSize + rudp::kMaxPayloadSize + 1);
  bytes[10] = 0x04;  // payload_size = 0x0401 = 1025, which matches the datagram.
  bytes[11] = 0x01;

  EXPECT_THROW(rudp::parse_packet(bytes.data(), bytes.size()), std::runtime_error);
}

}  // namespace
