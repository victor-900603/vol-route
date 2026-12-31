#include "core/AppCatalog.h"

#include <gtest/gtest.h>

using namespace volroute;

namespace {

SessionInfo MakeSession(const std::wstring& exe, uint32_t pid, bool active, double volume, bool muted = false,
                        const std::wstring& instanceId = L"") {
    SessionInfo info;
    info.exePath = exe;
    info.pid = pid;
    info.active = active;
    info.volume = volume;
    info.muted = muted;
    info.instanceId = instanceId.empty() ? (exe + L"#" + std::to_wstring(pid)) : instanceId;
    return info;
}

std::vector<DeviceItem> TwoOutputs() {
    return {{L"{out1}", L"喇叭", true}, {L"{out2}", L"耳機", false}};
}

std::vector<DeviceItem> OneInput() {
    return {{L"{in1}", L"麥克風", true}};
}

}  // namespace

TEST(AppCatalog, GroupsSessionsByExecutable) {
    CatalogInput input;
    input.renderSessions = {
        MakeSession(L"C:\\Apps\\Music.exe", 10, false, 0.4, false, L"a"),
        MakeSession(L"c:\\apps\\music.exe", 11, true, 0.7, true, L"b"),
        MakeSession(L"C:\\Apps\\Chat.exe", 20, true, 0.9, false, L"c"),
    };
    const auto rows = BuildAppCatalog(input);
    ASSERT_EQ(rows.size(), 2u);

    // Both applications are active, so active rows are sorted by display name.
    const auto& chat = rows[0];
    EXPECT_EQ(chat.key, L"c:\\apps\\chat.exe");
    EXPECT_EQ(chat.displayName, L"Chat");
    EXPECT_EQ(chat.volumePercent, 90);
    EXPECT_FALSE(chat.muted);
    EXPECT_TRUE(chat.active);
    EXPECT_EQ(chat.pid, 20u);

    // The active Music.exe session provides the displayed volume, mute state and pid.
    const auto& music = rows[1];
    EXPECT_EQ(music.key, L"c:\\apps\\music.exe");
    EXPECT_EQ(music.displayName, L"Music");
    EXPECT_EQ(music.volumePercent, 70);
    EXPECT_TRUE(music.muted);
    EXPECT_TRUE(music.active);
    EXPECT_TRUE(music.running);
    EXPECT_EQ(music.pid, 11u);
    EXPECT_EQ(music.exePath, L"C:\\Apps\\Music.exe");
}

TEST(AppCatalog, SortsActiveBeforeInactiveAndSkipsRuledOnlyApps) {
    CatalogInput input;
    input.renderSessions = {
        MakeSession(L"C:\\Apps\\Idle.exe", 1, false, 1.0),
        MakeSession(L"C:\\Apps\\Playing.exe", 2, true, 1.0),
    };
    input.runningProcesses[L"c:\\apps\\saved.exe"] = {3};
    AppRule saved;
    saved.volume = 0.5;
    input.rules[L"c:\\apps\\saved.exe"] = saved;

    const auto rows = BuildAppCatalog(input);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].key, L"c:\\apps\\playing.exe");
    EXPECT_EQ(rows[1].key, L"c:\\apps\\idle.exe");
}

TEST(AppCatalog, UsesFriendlyNamesFromInput) {
    CatalogInput input;
    input.renderSessions = {MakeSession(L"C:\\Apps\\Music.exe", 10, true, 1.0)};
    input.displayNames[L"c:\\apps\\music.exe"] = L"音樂播放器";
    const auto rows = BuildAppCatalog(input);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].displayName, L"音樂播放器");
}

TEST(AppCatalog, CaptureSessionShowsInputSelector) {
    CatalogInput input;
    input.captureSessions = {MakeSession(L"C:\\Apps\\Recorder.exe", 30, true, 1.0)};
    input.inputDevices = OneInput();
    const auto rows = BuildAppCatalog(input);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_TRUE(rows[0].showInput);
    EXPECT_TRUE(rows[0].running);
    EXPECT_FALSE(rows[0].active);
    EXPECT_EQ(rows[0].inputDeviceId, L"");
    EXPECT_FALSE(rows[0].inputMissing);
}

TEST(AppCatalog, RecentMicHistoryDoesNotCreateRows) {
    CatalogInput input;
    input.recentMicApps = {L"c:\\apps\\meeting.exe"};
    EXPECT_TRUE(BuildAppCatalog(input).empty());
}

TEST(AppCatalog, RecentMicHistoryShowsInputSelectorOnSessionRow) {
    CatalogInput input;
    input.renderSessions = {MakeSession(L"C:\\Apps\\Meeting.exe", 7, true, 1.0)};
    input.recentMicApps = {L"c:\\apps\\meeting.exe"};
    const auto rows = BuildAppCatalog(input);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].displayName, L"Meeting");
    EXPECT_TRUE(rows[0].showInput);
    EXPECT_TRUE(rows[0].running);
}

TEST(AppCatalog, ResolvesRuleDevicesAndMissingDevices) {
    CatalogInput input;
    input.outputDevices = TwoOutputs();
    input.inputDevices = OneInput();
    input.renderSessions = {MakeSession(L"C:\\Apps\\Player.exe", 5, true, 0.8)};
    AppRule rule;
    rule.outputDeviceId = L"{out2}";
    rule.inputDeviceId = L"{gone}";
    input.rules[L"c:\\apps\\player.exe"] = rule;

    const auto rows = BuildAppCatalog(input);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].outputDeviceId, L"{out2}");
    EXPECT_EQ(rows[0].outputDeviceName, L"耳機");
    EXPECT_FALSE(rows[0].outputMissing);
    EXPECT_TRUE(rows[0].showInput);
    EXPECT_EQ(rows[0].inputDeviceId, L"{gone}");
    EXPECT_TRUE(rows[0].inputMissing);
    EXPECT_TRUE(rows[0].inputDeviceName.empty());
}

TEST(AppCatalog, FallsBackToPersistedRouteWhenRuleHasNoDevice) {
    CatalogInput input;
    input.outputDevices = TwoOutputs();
    input.renderSessions = {MakeSession(L"C:\\Apps\\Routed.exe", 5, true, 1.0)};
    input.persistedOutputRoutes[L"c:\\apps\\routed.exe"] = L"{out2}";
    const auto rows = BuildAppCatalog(input);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].outputDeviceId, L"{out2}");
    EXPECT_EQ(rows[0].outputDeviceName, L"耳機");
}

TEST(AppCatalog, RulesWithoutSessionsDoNotCreateRows) {
    CatalogInput input;
    AppRule rule;
    rule.volume = 0.256;
    rule.muted = true;
    input.rules[L"c:\\apps\\game.exe"] = rule;
    EXPECT_TRUE(BuildAppCatalog(input).empty());
}

TEST(AppCatalog, CaptureOnlyRowUsesRuleVolumeAndMute) {
    CatalogInput input;
    input.captureSessions = {MakeSession(L"C:\\Apps\\Recorder.exe", 9, false, 1.0)};
    AppRule rule;
    rule.volume = 0.256;
    rule.muted = true;
    input.rules[L"c:\\apps\\recorder.exe"] = rule;
    const auto rows = BuildAppCatalog(input);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].volumePercent, 26);
    EXPECT_TRUE(rows[0].muted);
    EXPECT_TRUE(rows[0].showInput);
    EXPECT_FALSE(rows[0].active);
}

TEST(AppCatalog, EmptyRulesAreIgnored) {
    CatalogInput input;
    input.rules[L"c:\\apps\\empty.exe"] = AppRule{};
    EXPECT_TRUE(BuildAppCatalog(input).empty());
}

TEST(AppCatalog, IdentifiesWindowsAudioGraphProcess) {
    EXPECT_TRUE(IsIgnoredAudioProcess(MakeAppKey(L"C:\\Windows\\System32\\audiodg.exe")));
    EXPECT_TRUE(IsIgnoredAudioProcess(MakeAppKey(L"C:\\WINDOWS\\SYSTEM32\\AUDIODG.EXE")));
    EXPECT_FALSE(IsIgnoredAudioProcess(MakeAppKey(L"C:\\Apps\\audiodg-helper.exe")));
    EXPECT_FALSE(IsIgnoredAudioProcess(MakeAppKey(L"C:\\Apps\\music.exe")));
    EXPECT_FALSE(IsIgnoredAudioProcess(L""));
}
