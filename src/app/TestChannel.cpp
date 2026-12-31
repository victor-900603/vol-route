#include "app/TestChannel.h"

#include <string_view>

namespace volroute {

namespace {

constexpr DWORD kPipeBufferSize = 65536;

std::string TrimLine(std::string_view line) {
    std::string result(line);
    while (!result.empty() && (result.back() == '\r' || result.back() == '\n' || result.back() == ' ' ||
                               result.back() == '\t')) {
        result.pop_back();
    }
    std::size_t start = 0;
    // Skip a UTF-8 byte order mark that some pipe clients write at the start of a stream.
    if (result.size() >= 3 && static_cast<unsigned char>(result[0]) == 0xEF &&
        static_cast<unsigned char>(result[1]) == 0xBB && static_cast<unsigned char>(result[2]) == 0xBF) {
        start = 3;
    }
    while (start < result.size() && (result[start] == ' ' || result[start] == '\t')) {
        ++start;
    }
    return start == 0 ? result : result.substr(start);
}

}  // namespace

TestChannel::~TestChannel() {
    Stop();
}

bool TestChannel::Start(const std::wstring& pipeName, HWND window, UINT stateMessage, UINT quitMessage,
                        UINT showMessage, UINT hideMessage) {
    if (thread_.joinable() || pipeName.empty() || window == nullptr) {
        return false;
    }
    pipePath_ = L"\\\\.\\pipe\\" + pipeName;
    window_ = window;
    stateMessage_ = stateMessage;
    quitMessage_ = quitMessage;
    showMessage_ = showMessage;
    hideMessage_ = hideMessage;
    stop_.store(false);
    thread_ = std::thread(&TestChannel::ThreadMain, this);
    return true;
}

void TestChannel::Stop() {
    if (!thread_.joinable()) {
        return;
    }
    stop_.store(true);
    {
        std::lock_guard<std::mutex> lock(handleMutex_);
        if (pipe_ != INVALID_HANDLE_VALUE) {
            CancelSynchronousIo(thread_.native_handle());
        }
    }
    // Wake a pending ConnectNamedPipe call with a throwaway client.
    HANDLE wake = CreateFileW(pipePath_.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED, nullptr);
    if (wake != INVALID_HANDLE_VALUE) {
        CloseHandle(wake);
    }
    if (thread_.joinable()) {
        thread_.join();
    }
}

bool TestChannel::WriteAll(const std::string& data) const {
    std::lock_guard<std::mutex> lock(const_cast<std::mutex&>(handleMutex_));
    if (pipe_ == INVALID_HANDLE_VALUE) {
        return false;
    }
    const char* cursor = data.data();
    size_t remaining = data.size();
    while (remaining > 0) {
        DWORD written = 0;
        if (!WriteFile(pipe_, cursor, static_cast<DWORD>(remaining), &written, nullptr) || written == 0) {
            return false;
        }
        cursor += written;
        remaining -= written;
    }
    FlushFileBuffers(pipe_);
    return true;
}

void TestChannel::ThreadMain() {
    for (;;) {
        HANDLE pipe = CreateNamedPipeW(pipePath_.c_str(), PIPE_ACCESS_DUPLEX,
                                       PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, kPipeBufferSize,
                                       kPipeBufferSize, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(handleMutex_);
            pipe_ = pipe;
        }
        const BOOL connected =
            ConnectNamedPipe(pipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (!connected || stop_.load()) {
            std::lock_guard<std::mutex> lock(handleMutex_);
            pipe_ = INVALID_HANDLE_VALUE;
            CloseHandle(pipe);
            return;
        }

        std::string pending;
        bool quitRequested = false;
        bool clientGone = false;
        char buffer[4096];
        while (!clientGone && !quitRequested) {
            DWORD read = 0;
            if (!ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) || read == 0) {
                clientGone = true;
                break;
            }
            pending.append(buffer, read);
            size_t newline = 0;
            while ((newline = pending.find('\n')) != std::string::npos) {
                const std::string command = TrimLine(std::string_view(pending).substr(0, newline));
                pending.erase(0, newline + 1);
                std::string reply;
                if (command == "state") {
                    std::string json;
                    SendMessageW(window_, stateMessage_, 0, reinterpret_cast<LPARAM>(&json));
                    reply = json;
                } else if (command == "show") {
                    SendMessageW(window_, showMessage_, 0, 0);
                    reply = "ok";
                } else if (command == "hide") {
                    SendMessageW(window_, hideMessage_, 0, 0);
                    reply = "ok";
                } else if (command == "quit") {
                    SendMessageW(window_, quitMessage_, 0, 0);
                    reply = "ok";
                    quitRequested = true;
                } else {
                    reply = "error";
                }
                reply.push_back('\n');
                if (!WriteAll(reply)) {
                    clientGone = true;
                    break;
                }
                if (quitRequested) {
                    break;
                }
            }
        }
        FlushFileBuffers(pipe);
        DisconnectNamedPipe(pipe);
        {
            std::lock_guard<std::mutex> lock(handleMutex_);
            pipe_ = INVALID_HANDLE_VALUE;
        }
        CloseHandle(pipe);
        if (quitRequested || stop_.load()) {
            return;
        }
    }
}

}  // namespace volroute
