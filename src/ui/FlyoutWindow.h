#pragma once

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "ui/IUiHost.h"
#include "ui/Theme.h"
#include "ui/UiModel.h"

namespace volroute {

// Top-level flyout panel rendered with Direct2D. The window is created hidden on first use;
// geometry is expressed in device-independent pixels and scaled by the system DPI.
class FlyoutWindow {
public:
    FlyoutWindow();
    ~FlyoutWindow();
    FlyoutWindow(const FlyoutWindow&) = delete;
    FlyoutWindow& operator=(const FlyoutWindow&) = delete;

    bool Create(HINSTANCE instance, IUiHost* host);
    void Destroy();

    HWND Handle() const;
    bool IsVisible() const;
    // True while Direct2D render targets or cached application icons are allocated.
    bool HasDeviceResources() const;

    void SetTheme(const ThemeColors& colors);
    void SetModel(const UiModel& model);
    // Lightweight updates used while the master slider is dragged or the wheel changes a volume.
    void SetMasterVolumeState(int percent, bool muted);
    void SetInputVolumeState(int percent, bool muted);
    void SetAppVolumeState(const std::wstring& key, int percent);
    void Show(const RECT* trayRect);
    void Hide(bool notifyHost);

    // State inspection for the end-to-end test channel. Rectangles are in screen pixels.
    struct SnapshotRow {
        std::wstring key;
        RECT sliderTrack{};
        RECT mute{};
        RECT outputChip{};
        RECT inputChip{};
        bool hasInput = false;
    };
    struct Snapshot {
        bool visible = false;
        bool popupVisible = false;
        float scrollOffset = 0.0f;
        RECT client{};  // screen pixels
        RECT list{};    // scrollable application list viewport (screen pixels)
        RECT outputSelector{};
        RECT masterMute{};
        RECT masterSliderTrack{};
        RECT inputSelector{};
        RECT inputMute{};
        RECT inputSliderTrack{};
        std::vector<SnapshotRow> rows;
        std::vector<RECT> popupItemRects;
        std::vector<std::wstring> popupItemIds;
    };
    Snapshot GetSnapshot() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace volroute
