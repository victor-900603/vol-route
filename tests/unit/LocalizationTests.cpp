#include "core/Localization.h"

#include <gtest/gtest.h>

using namespace volroute;

namespace {
constexpr int kStrCount = static_cast<int>(Str::ScrollDown) + 1;
}

TEST(Localization, EveryStringExistsInBothLanguages) {
    for (int i = 0; i < kStrCount; ++i) {
        const Str id = static_cast<Str>(i);
        EXPECT_NE(Translate(id, ResolvedLanguage::ZhTw)[0], L'\0') << "missing zh-TW string " << i;
        EXPECT_NE(Translate(id, ResolvedLanguage::En)[0], L'\0') << "missing en string " << i;
    }
}

TEST(Localization, ResolvesTraditionalChineseLocales) {
    EXPECT_EQ(ResolveLanguage(Language::System, 0x0404), ResolvedLanguage::ZhTw);  // zh-TW
    EXPECT_EQ(ResolveLanguage(Language::System, 0x0C04), ResolvedLanguage::ZhTw);  // zh-HK
    EXPECT_EQ(ResolveLanguage(Language::System, 0x1404), ResolvedLanguage::ZhTw);  // zh-MO
}

TEST(Localization, ResolvesOtherLocalesToEnglish) {
    EXPECT_EQ(ResolveLanguage(Language::System, 0x0409), ResolvedLanguage::En);  // en-US
    EXPECT_EQ(ResolveLanguage(Language::System, 0x0804), ResolvedLanguage::En);  // zh-CN
    EXPECT_EQ(ResolveLanguage(Language::System, 0x0411), ResolvedLanguage::En);  // ja-JP
    EXPECT_EQ(ResolveLanguage(Language::System, 0x0000), ResolvedLanguage::En);
}

TEST(Localization, ManualOverrideWinsOverSystemLocale) {
    EXPECT_EQ(ResolveLanguage(Language::En, 0x0404), ResolvedLanguage::En);
    EXPECT_EQ(ResolveLanguage(Language::ZhTw, 0x0409), ResolvedLanguage::ZhTw);
}

TEST(Localization, FormatsMasterVolumeTooltip) {
    EXPECT_EQ(FormatMasterVolumeTooltip(40, false, ResolvedLanguage::ZhTw), L"VolRoute - 主音量 40%");
    EXPECT_EQ(FormatMasterVolumeTooltip(40, false, ResolvedLanguage::En), L"VolRoute - Master volume 40%");
    EXPECT_EQ(FormatMasterVolumeTooltip(40, true, ResolvedLanguage::ZhTw), L"VolRoute - 已靜音");
    EXPECT_EQ(FormatMasterVolumeTooltip(40, true, ResolvedLanguage::En), L"VolRoute - Muted");
    EXPECT_EQ(FormatMasterVolumeTooltip(0, false, ResolvedLanguage::ZhTw), L"VolRoute - 已靜音");
    EXPECT_EQ(FormatMasterVolumeTooltip(0, false, ResolvedLanguage::En), L"VolRoute - Muted");
}

TEST(Localization, FormatsChipLabels) {
    EXPECT_EQ(FormatChipLabel(Str::OutputPrefix, L"喇叭", ResolvedLanguage::ZhTw), L"輸出：喇叭");
    EXPECT_EQ(FormatChipLabel(Str::InputPrefix, L"Microphone", ResolvedLanguage::En), L"Input: Microphone");
}
