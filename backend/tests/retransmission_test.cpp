#include "reliability/retransmission.h"

#include <gtest/gtest.h>

#include <chrono>

namespace {

using std::chrono::milliseconds;

TEST(RtoEstimatorTest, StartsAtOneSecond) {
  EXPECT_EQ(rudp::RtoEstimator{}.timeout(), milliseconds(1000));
}

TEST(RtoEstimatorTest, FollowsJacobsonsFormula) {
  rudp::RtoEstimator estimator;

  estimator.record_rtt(milliseconds(200));  // SRTT = 200, RTTVAR = 100.
  EXPECT_EQ(estimator.timeout(), milliseconds(600));

  estimator.record_rtt(milliseconds(280));  // SRTT = 210, RTTVAR = 95.
  EXPECT_EQ(estimator.timeout(), milliseconds(590));
}

TEST(RtoEstimatorTest, NeverGoesBelowTheMinimum) {
  rudp::RtoEstimator estimator;

  estimator.record_rtt(milliseconds(1));

  EXPECT_EQ(estimator.timeout(), milliseconds(100));
}

TEST(RtoEstimatorTest, BackoffDoublesUpToTheMaximum) {
  rudp::RtoEstimator estimator;

  estimator.back_off();
  EXPECT_EQ(estimator.timeout(), milliseconds(2000));

  for (int i = 0; i < 10; ++i) estimator.back_off();
  EXPECT_EQ(estimator.timeout(), milliseconds(60000));
}

TEST(RtoEstimatorTest, NewSampleEndsBackoff) {
  rudp::RtoEstimator estimator;
  estimator.back_off();

  estimator.record_rtt(milliseconds(200));

  EXPECT_EQ(estimator.timeout(), milliseconds(600));
}

}  // namespace
