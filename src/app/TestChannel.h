#pragma once

#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace volroute {

// Named pipe command channel enabled with --e2e-pipe=<name>. Commands are single lines:
//   state  -> JSON state produced by the UI thread (sent to stateMessage with a std::string*)
//   show   -> opens the flyout (sent to showMessage), answers "ok"
//   hide   -> hides the flyout (sent to hideMessage), answers "ok"
//   quit   -> asks the application to exit (sent to quitMessage), then answers "ok"
// Any other command answers "error\n".
class TestChannel {
public:
    TestChannel() = default;
    ~TestChannel();
    TestChannel(const TestChannel&) = delete;
    TestChannel& operator=(const TestChannel&) = delete;

    bool Start(const std::wstring& pipeName, HWND window, UINT stateMessage, UINT quitMessage, UINT showMessage,
               UINT hideMessage);
    void Stop();

private:
    void ThreadMain();
    bool WriteAll(const std::string& data) const;

    std::wstring pipePath_;
    HWND window_ = nullptr;
    UINT stateMessage_ = 0;
    UINT quitMessage_ = 0;
    UINT showMessage_ = 0;
    UINT hideMessage_ = 0;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::mutex handleMutex_;
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
};

}  // namespace volroute
