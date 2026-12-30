#include <gtest/gtest.h>

#include "core/AudioEventContext.h"

namespace volroute {
namespace {

constexpr GUID kOwn = {0x6f0c8f6d, 0x2b0a, 0x4f61, {0x9b, 0x5e, 0x1d, 0x8f, 0x3a, 0x7c, 0x21, 0x44}};
constexpr GUID kOther = {0x11111111, 0x2222, 0x4333, {0x84, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa}};

TEST(AudioEventContextTests, MatchingContextIsOwn) {
    EXPECT_TRUE(IsOwnAudioEventContext(&kOwn, kOwn));
}

TEST(AudioEventContextTests, DifferentContextIsNotOwn) {
    EXPECT_FALSE(IsOwnAudioEventContext(&kOther, kOwn));
}

TEST(AudioEventContextTests, MissingContextIsNotOwn) {
    EXPECT_FALSE(IsOwnAudioEventContext(nullptr, kOwn));
}

}  // namespace
}  // namespace volroute
