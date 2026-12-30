#include "core/DeviceIdCodec.h"

namespace volroute {

std::wstring PackPolicyDeviceId(Flow flow, std::wstring_view mmDeviceId) {
    if (mmDeviceId.empty()) {
        return {};
    }
    std::wstring packed;
    packed.reserve(mmDeviceId.size() + 96);
    packed += kPolicyDevicePrefix;
    packed += mmDeviceId;
    packed += (flow == Flow::Render) ? kRenderInterfaceSuffix : kCaptureInterfaceSuffix;
    return packed;
}

std::wstring UnpackPolicyDeviceId(std::wstring_view policyDeviceId) {
    std::wstring_view view = policyDeviceId;
    const std::wstring_view prefix(kPolicyDevicePrefix);
    if (view.starts_with(prefix)) {
        view.remove_prefix(prefix.size());
    }
    const std::wstring_view renderSuffix(kRenderInterfaceSuffix);
    const std::wstring_view captureSuffix(kCaptureInterfaceSuffix);
    if (view.ends_with(renderSuffix)) {
        view.remove_suffix(renderSuffix.size());
    } else if (view.ends_with(captureSuffix)) {
        view.remove_suffix(captureSuffix.size());
    }
    return std::wstring(view);
}

}  // namespace volroute
