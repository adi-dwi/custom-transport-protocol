if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

include(FetchContent)
FetchContent_Declare(googletest
  URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
  URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
)
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

add_executable(unit_tests
  packet_test.cpp
  receiver_test.cpp
  retransmission_test.cpp
)
target_link_libraries(unit_tests PRIVATE rudp_protocol GTest::gtest_main)
gtest_discover_tests(unit_tests)
