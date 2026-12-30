#include "core/DeviceIdCodec.h"

#include <gtest/gtest.h>

using namespace volroute;

namespace {
const std::wstring kRenderId = L"{0.0.0.00000000}.{3f7c1a52-9d1e-4d6b-9a3d-0a2f6f5c8e11}";
const std::wstring kCaptureId = L"{0.0.1.00000000}.{b2d4e6f8-1122-3344-5566-778899aabbcc}";
}  // namespace

TEST(DeviceIdCodec, PacksRenderEndpoint) {
    EXPECT_EQ(PackPolicyDeviceId(Flow::Render, kRenderId),
              L"\\\\?\\SWD#MMDEVAPI#" + kRenderId + L"#{e6327cad-dcec-4949-ae8a-991e976a79d2}");
}

TEST(DeviceIdCodec, PacksCaptureEndpoint) {
    EXPECT_EQ(PackPolicyDeviceId(Flow::Capture, kCaptureId),
              L"\\\\?\\SWD#MMDEVAPI#" + kCaptureId + L"#{2eef81be-33fa-4800-9670-1cd474972c3f}");
}

TEST(DeviceIdCodec, EmptyIdStaysEmpty) {
    EXPECT_EQ(PackPolicyDeviceId(Flow::Render, L""), L"");
    EXPECT_EQ(PackPolicyDeviceId(Flow::Capture, L""), L"");
}

TEST(DeviceIdCodec, PackUnpackRoundTrip) {
    EXPECT_EQ(UnpackPolicyDeviceId(PackPolicyDeviceId(Flow::Render, kRenderId)), kRenderId);
    EXPECT_EQ(UnpackPolicyDeviceId(PackPolicyDeviceId(Flow::Capture, kCaptureId)), kCaptureId);
}

TEST(DeviceIdCodec, UnpackAcceptsBareAndTrimmedForms) {
    EXPECT_EQ(UnpackPolicyDeviceId(kRenderId), kRenderId);
    EXPECT_EQ(UnpackPolicyDeviceId(L"\\\\?\\SWD#MMDEVAPI#" + kCaptureId + L"#{2eef81be-33fa-4800-9670-1cd474972c3f}"),
              kCaptureId);
    EXPECT_EQ(UnpackPolicyDeviceId(L""), L"");
}
