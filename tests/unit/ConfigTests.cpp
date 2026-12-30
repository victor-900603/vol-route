#include "core/Config.h"

#include <gtest/gtest.h>

#include <chrono>
#include <fstream>

#include "core/Text.h"

using namespace volroute;

namespace {

class ConfigStoreTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        m_dir = std::filesystem::temp_directory_path() / (L"volroute_config_test_" + std::to_wstring(stamp));
        std::filesystem::create_directories(m_dir);
        m_path = m_dir / L"settings.json";
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(m_dir, ec);
    }

    std::filesystem::path m_dir;
    std::filesystem::path m_path;
};

}  // namespace

TEST_F(ConfigStoreTest, MissingFileKeepsDefaults) {
    ConfigStore store(m_path);
    EXPECT_FALSE(store.Load());
    EXPECT_EQ(store.GetSettings().language, Language::System);
    EXPECT_TRUE(store.GetSettings().wheelEnabled);
    EXPECT_EQ(store.GetSettings().wheelStepPercent, 2);
    EXPECT_EQ(store.GetSettings().theme, ThemePreference::System);
    EXPECT_TRUE(store.GetRules().empty());
}

TEST_F(ConfigStoreTest, SaveThenLoadRoundTrip) {
    ConfigStore store(m_path);
    store.GetSettings().language = Language::ZhTw;
    store.GetSettings().wheelEnabled = false;
    store.GetSettings().wheelStepPercent = 5;
    store.GetSettings().theme = ThemePreference::Dark;

    AppRule player;
    player.volume = 0.35;
    player.muted = true;
    player.outputDeviceId = L"{0.0.0.00000000}.{abc}";
    player.inputDeviceId = L"{0.0.1.00000000}.{def}";
    store.SetRule(L"c:\\apps\\player.exe", player);
    ASSERT_TRUE(store.Save());
    EXPECT_FALSE(std::filesystem::exists(m_path.string() + ".tmp"));

    ConfigStore loaded(m_path);
    ASSERT_TRUE(loaded.Load());
    EXPECT_EQ(loaded.GetSettings().language, Language::ZhTw);
    EXPECT_FALSE(loaded.GetSettings().wheelEnabled);
    EXPECT_EQ(loaded.GetSettings().wheelStepPercent, 5);
    EXPECT_EQ(loaded.GetSettings().theme, ThemePreference::Dark);

    const auto rule = loaded.FindRule(L"c:\\apps\\player.exe");
    ASSERT_TRUE(rule.has_value());
    ASSERT_TRUE(rule->volume.has_value());
    EXPECT_DOUBLE_EQ(*rule->volume, 0.35);
    ASSERT_TRUE(rule->muted.has_value());
    EXPECT_TRUE(*rule->muted);
    EXPECT_EQ(rule->outputDeviceId, L"{0.0.0.00000000}.{abc}");
    EXPECT_EQ(rule->inputDeviceId, L"{0.0.1.00000000}.{def}");
}

TEST_F(ConfigStoreTest, EmptyRuleRemovesEntry) {
    ConfigStore store(m_path);
    AppRule rule;
    rule.volume = 0.5;
    store.SetRule(L"c:\\apps\\a.exe", rule);
    ASSERT_EQ(store.GetRules().size(), 1u);
    store.SetRule(L"c:\\apps\\a.exe", AppRule{});
    EXPECT_TRUE(store.GetRules().empty());
    EXPECT_FALSE(store.FindRule(L"c:\\apps\\a.exe").has_value());
}

TEST_F(ConfigStoreTest, InvalidJsonKeepsDefaults) {
    {
        std::ofstream out(m_path, std::ios::binary);
        out << "{ this is not json";
    }
    ConfigStore store(m_path);
    EXPECT_FALSE(store.Load());
    EXPECT_TRUE(store.GetRules().empty());
    EXPECT_EQ(store.GetSettings().wheelStepPercent, 2);
}

TEST_F(ConfigStoreTest, RejectsWrongTypes) {
    {
        std::ofstream out(m_path, std::ios::binary);
        out << R"({"version":1,"settings":{"wheelStepPercent":"fast"},"apps":{}})";
    }
    ConfigStore store(m_path);
    EXPECT_FALSE(store.Load());

    {
        std::ofstream out(m_path, std::ios::binary);
        out << R"({"version":1,"apps":{"c:\\a.exe":{"volume":"loud"}}})";
    }
    EXPECT_FALSE(store.Load());
}

TEST_F(ConfigStoreTest, ClampsOutOfRangeValues) {
    {
        std::ofstream out(m_path, std::ios::binary);
        out << R"({"version":1,"settings":{"wheelStepPercent":99,"theme":7},"apps":{"C:\\Apps\\A.exe":{"volume":3.5}}})";
    }
    ConfigStore store(m_path);
    ASSERT_TRUE(store.Load());
    EXPECT_EQ(store.GetSettings().wheelStepPercent, 20);
    EXPECT_EQ(store.GetSettings().theme, ThemePreference::System);
    const auto rule = store.FindRule(L"c:\\apps\\a.exe");
    ASSERT_TRUE(rule.has_value());
    ASSERT_TRUE(rule->volume.has_value());
    EXPECT_DOUBLE_EQ(*rule->volume, 1.0);
}

TEST_F(ConfigStoreTest, SerializedKeysAreNormalizedWhenLoaded) {
    Settings settings;
    std::map<std::wstring, AppRule> rules;
    ASSERT_TRUE(ConfigStore::Deserialize(R"({"apps":{"C:\\Apps\\A.exe":{"muted":true}}})", settings, rules));
    ASSERT_EQ(rules.size(), 1u);
    EXPECT_TRUE(rules.contains(L"c:\\apps\\a.exe"));
}

TEST_F(ConfigStoreTest, SaveCreatesMissingDirectories) {
    const auto nested = m_dir / L"a" / L"b" / L"settings.json";
    ConfigStore store(nested);
    AppRule rule;
    rule.muted = false;
    store.SetRule(L"c:\\apps\\a.exe", rule);
    ASSERT_TRUE(store.Save());
    EXPECT_TRUE(std::filesystem::exists(nested));
}

TEST(AppKey, NormalizesCase) {
    EXPECT_EQ(MakeAppKey(L"C:\\Program Files\\App.EXE"), L"c:\\program files\\app.exe");
}
