#pragma once

#include <string>
#include <string_view>

#include "core/AudioFlow.h"

namespace volroute {

// Windows.Media.Internal.AudioPolicyConfig expects endpoint identifiers wrapped as
// \\?\SWD#MMDEVAPI#<endpoint id>#{render|capture interface guid}. Core Audio
// (IMMDevice::GetId) uses the bare <endpoint id>, so the two forms are converted here.
inline constexpr wchar_t kPolicyDevicePrefix[] = L"\\\\?\\SWD#MMDEVAPI#";
inline constexpr wchar_t kRenderInterfaceSuffix[] = L"#{e6327cad-dcec-4949-ae8a-991e976a79d2}";
inline constexpr wchar_t kCaptureInterfaceSuffix[] = L"#{2eef81be-33fa-4800-9670-1cd474972c3f}";

// An empty identifier means "follow the system default" and stays empty after packing.
std::wstring PackPolicyDeviceId(Flow flow, std::wstring_view mmDeviceId);

// Converts a persisted identifier back to the bare Core Audio endpoint id. Inputs that
// are not wrapped are returned unchanged; wrapper tokens are removed when present.
std::wstring UnpackPolicyDeviceId(std::wstring_view policyDeviceId);

}  // namespace volroute
