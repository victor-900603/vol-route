#pragma once

#include <windows.h>

#include <memory>

#include "core/Localization.h"
#include "ui/Theme.h"

namespace volroute {

// Distinguishes output (speaker glyph) from input (microphone glyph) overlays.
enum class OsdChannel {
    Output,
    Input,
};

// Small always-on-top overlay shown after wheel adjustments. It never takes focus and hides
// itself 1.5 seconds after the last update.
class OsdWindow {
public:
    OsdWindow();
    ~OsdWindow();
    OsdWindow(const OsdWindow&) = delete;
    OsdWindow& operator=(const OsdWindow&) = delete;

    bool Create(HINSTANCE instance);
    void Destroy();

    bool IsVisible() const;
    OsdChannel Channel() const;
    void Show(const ThemeColors& colors, int percent, bool muted, ResolvedLanguage language,
              OsdChannel channel = OsdChannel::Output);
    void Hide();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace volroute
