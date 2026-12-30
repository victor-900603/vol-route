#include "core/Text.h"

#include <gtest/gtest.h>

using namespace volroute;

TEST(Text, Utf8RoundTrip) {
    const std::wstring original = L"音量控制 VolRoute";
    const std::string encoded = WideToUtf8(original);
    EXPECT_EQ(Utf8ToWide(encoded), original);
}

TEST(Text, EmptyStringsRoundTrip) {
    EXPECT_EQ(Utf8ToWide(""), L"");
    EXPECT_EQ(WideToUtf8(L""), "");
    EXPECT_EQ(ToLowerInvariant(L""), L"");
}

TEST(Text, LowerInvariantHandlesAsciiAndUnicode) {
    EXPECT_EQ(ToLowerInvariant(L"C:\\Program Files\\App.EXE"), L"c:\\program files\\app.exe");
    EXPECT_EQ(ToLowerInvariant(L"ÄÖÜ"), L"äöü");
}

TEST(Text, TrimRemovesSurroundingWhitespace) {
    EXPECT_EQ(Trim(L"  hello \t\n"), L"hello");
    EXPECT_EQ(Trim(L"   "), L"");
}

TEST(Text, FileNameAndStem) {
    EXPECT_EQ(FileNameFromPath(L"C:\\Apps\\Player.exe"), L"Player.exe");
    EXPECT_EQ(FileNameFromPath(L"Player.exe"), L"Player.exe");
    EXPECT_EQ(FileStemFromPath(L"C:\\Apps\\Player.exe"), L"Player");
    EXPECT_EQ(FileStemFromPath(L"C:\\Apps\\archive.tar.gz"), L"archive.tar");
    EXPECT_EQ(FileStemFromPath(L"C:\\Apps\\noextension"), L"noextension");
}
