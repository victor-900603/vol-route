#include "platform/GlyphIcon.h"

#include <gtest/gtest.h>

#include <vector>

namespace {

struct IconPixels {
    int width = 0;
    int height = 0;
    std::vector<BYTE> bgra;
};

IconPixels ReadIcon(HICON icon) {
    IconPixels result;
    ICONINFO info{};
    if (icon == nullptr || GetIconInfo(icon, &info) == FALSE) {
        return result;
    }
    BITMAP bitmap{};
    if (GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap) == 0) {
        DeleteObject(info.hbmColor);
        DeleteObject(info.hbmMask);
        return result;
    }
    result.width = bitmap.bmWidth;
    result.height = bitmap.bmHeight;
    BITMAPINFO bitmapInfo{};
    bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth = bitmap.bmWidth;
    bitmapInfo.bmiHeader.biHeight = -bitmap.bmHeight;
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(nullptr);
    result.bgra.resize(static_cast<size_t>(bitmap.bmWidth) * static_cast<size_t>(bitmap.bmHeight) * 4);
    GetDIBits(dc, info.hbmColor, 0, static_cast<UINT>(bitmap.bmHeight), result.bgra.data(), &bitmapInfo,
              DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    return result;
}

BYTE AlphaAt(const IconPixels& pixels, int x, int y) {
    return pixels.bgra[(static_cast<size_t>(y) * static_cast<size_t>(pixels.width) + static_cast<size_t>(x)) * 4 + 3];
}

}  // namespace

TEST(IconRender, RendersDistinctNormalAndMutedBadges) {
    HICON normal = volroute::RenderTrayStatusIcon(false, 20, RGB(255, 255, 255));
    HICON muted = volroute::RenderTrayStatusIcon(true, 20, RGB(255, 255, 255));
    ASSERT_NE(normal, nullptr);
    ASSERT_NE(muted, nullptr);

    const IconPixels normalPixels = ReadIcon(normal);
    const IconPixels mutedPixels = ReadIcon(muted);
    DestroyIcon(normal);
    DestroyIcon(muted);

    ASSERT_EQ(normalPixels.width, 20);
    ASSERT_EQ(normalPixels.height, 20);
    ASSERT_EQ(mutedPixels.width, 20);
    ASSERT_EQ(mutedPixels.height, 20);

    // Outside the rounded badge is transparent; the badge body is opaque.
    EXPECT_EQ(AlphaAt(normalPixels, 0, 0), 0);
    EXPECT_EQ(AlphaAt(normalPixels, 10, 3), 255);
    // The middle equalizer bar is cut out of the badge.
    EXPECT_EQ(AlphaAt(normalPixels, 10, 10), 0);
    // The diagonal slash only exists in the muted variant.
    EXPECT_GT(AlphaAt(normalPixels, 4, 4), 200);
    EXPECT_LT(AlphaAt(mutedPixels, 4, 4), 50);
}

TEST(IconRender, AppliesRequestedColorToOpaquePixels) {
    HICON icon = volroute::RenderTrayStatusIcon(false, 32, RGB(0x20, 0x40, 0x60));
    ASSERT_NE(icon, nullptr);
    const IconPixels pixels = ReadIcon(icon);
    DestroyIcon(icon);

    ASSERT_EQ(pixels.width, 32);
    const size_t index = (static_cast<size_t>(5) * static_cast<size_t>(pixels.width) + static_cast<size_t>(16)) * 4;
    EXPECT_EQ(pixels.bgra[index + 3], 255);
    EXPECT_EQ(pixels.bgra[index + 0], 0x60);
    EXPECT_EQ(pixels.bgra[index + 1], 0x40);
    EXPECT_EQ(pixels.bgra[index + 2], 0x20);
}
