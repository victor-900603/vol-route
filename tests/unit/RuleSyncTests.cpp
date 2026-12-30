#include <gtest/gtest.h>

#include "core/DeviceIdCodec.h"
#include "core/RuleSync.h"

using namespace volroute;

namespace {

VolumeMuteState State(double volume, bool muted) {
    return VolumeMuteState{volume, muted};
}

}  // namespace

TEST(RuleSyncTests, UnchangedSessionLeavesRuleUntouched) {
    AppRule rule;
    rule.volume = 0.5;
    rule.muted = false;
    const RuleSyncResult result = ReconcileSessionState(State(0.5, false), State(0.5, false), rule);
    EXPECT_FALSE(result.changed);
    EXPECT_DOUBLE_EQ(*result.rule.volume, 0.5);
    EXPECT_FALSE(*result.rule.muted);
    EXPECT_DOUBLE_EQ(result.observed.volume, 0.5);
}

TEST(RuleSyncTests, ExternalVolumeChangeUpdatesRuleAndBaseline) {
    AppRule rule;
    rule.volume = 0.8;
    const RuleSyncResult result = ReconcileSessionState(State(0.8, false), State(0.35, false), rule);
    EXPECT_TRUE(result.changed);
    ASSERT_TRUE(result.rule.volume.has_value());
    EXPECT_NEAR(*result.rule.volume, 0.35, 1e-9);
    EXPECT_NEAR(result.observed.volume, 0.35, 1e-9);
}

TEST(RuleSyncTests, ExternalVolumeChangeCreatesRuleWhenAbsent) {
    const AppRule rule;
    const RuleSyncResult result = ReconcileSessionState(State(1.0, false), State(0.6, false), rule);
    EXPECT_TRUE(result.changed);
    ASSERT_TRUE(result.rule.volume.has_value());
    EXPECT_NEAR(*result.rule.volume, 0.6, 1e-9);
}

TEST(RuleSyncTests, RuleAlreadyMatchingActualOnlyRefreshesBaseline) {
    AppRule rule;
    rule.volume = 0.4;
    const RuleSyncResult result = ReconcileSessionState(State(0.9, false), State(0.4, false), rule);
    EXPECT_FALSE(result.changed);
    EXPECT_NEAR(*result.rule.volume, 0.4, 1e-9);
    EXPECT_NEAR(result.observed.volume, 0.4, 1e-9);
}

TEST(RuleSyncTests, ExternalMuteChangeUpdatesRule) {
    AppRule rule;
    rule.volume = 0.5;
    rule.muted = false;
    const RuleSyncResult result = ReconcileSessionState(State(0.5, false), State(0.5, true), rule);
    EXPECT_TRUE(result.changed);
    ASSERT_TRUE(result.rule.muted.has_value());
    EXPECT_TRUE(*result.rule.muted);
    ASSERT_TRUE(result.rule.volume.has_value());
    EXPECT_DOUBLE_EQ(*result.rule.volume, 0.5);
}

TEST(RuleSyncTests, VolumeNoiseBelowEpsilonDoesNotChangeRule) {
    AppRule rule;
    rule.volume = 0.5;
    const RuleSyncResult result = ReconcileSessionState(State(0.5, false), State(0.5002, false), rule);
    EXPECT_FALSE(result.changed);
    EXPECT_DOUBLE_EQ(*result.rule.volume, 0.5);
    EXPECT_DOUBLE_EQ(result.observed.volume, 0.5002);
}

TEST(RuleSyncTests, PersistedOutputRouteMatchesPackedRule) {
    AppRule rule;
    rule.outputDeviceId = L"{device-a}";
    const std::wstring persisted = PackPolicyDeviceId(Flow::Render, rule.outputDeviceId);
    EXPECT_FALSE(ReconcilePersistedRoute(Flow::Render, persisted, rule));
    EXPECT_EQ(rule.outputDeviceId, L"{device-a}");
}

TEST(RuleSyncTests, PersistedRouteChangeUpdatesRule) {
    AppRule rule;
    rule.outputDeviceId = L"{device-a}";
    rule.inputDeviceId = L"{mic-a}";
    const std::wstring persisted = PackPolicyDeviceId(Flow::Render, L"{device-b}");
    EXPECT_TRUE(ReconcilePersistedRoute(Flow::Render, persisted, rule));
    EXPECT_EQ(rule.outputDeviceId, L"{device-b}");
    EXPECT_EQ(rule.inputDeviceId, L"{mic-a}");
}

TEST(RuleSyncTests, PersistedEmptyRouteClearsRuleField) {
    AppRule rule;
    rule.outputDeviceId = L"{device-a}";
    rule.inputDeviceId = L"{mic-a}";
    EXPECT_TRUE(ReconcilePersistedRoute(Flow::Render, L"", rule));
    EXPECT_TRUE(rule.outputDeviceId.empty());
    EXPECT_EQ(rule.inputDeviceId, L"{mic-a}");

    const std::wstring capture = PackPolicyDeviceId(Flow::Capture, L"{mic-b}");
    EXPECT_TRUE(ReconcilePersistedRoute(Flow::Capture, capture, rule));
    EXPECT_EQ(rule.inputDeviceId, L"{mic-b}");
}

TEST(RuleSyncTests, PersistedRouteComparisonIsCaseInsensitive) {
    AppRule rule;
    rule.outputDeviceId = L"{Device-A}";
    const std::wstring persisted = PackPolicyDeviceId(Flow::Render, L"{device-a}");
    EXPECT_FALSE(ReconcilePersistedRoute(Flow::Render, persisted, rule));
    EXPECT_EQ(rule.outputDeviceId, L"{Device-A}");
}

TEST(RuleSyncTests, PersistedExternalRouteCreatesRuleWhenAbsent) {
    AppRule rule;
    const std::wstring persisted = PackPolicyDeviceId(Flow::Capture, L"{mic-b}");
    EXPECT_TRUE(ReconcilePersistedRoute(Flow::Capture, persisted, rule));
    EXPECT_EQ(rule.inputDeviceId, L"{mic-b}");
    EXPECT_TRUE(rule.outputDeviceId.empty());
}
