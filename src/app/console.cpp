#include "app/console.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <vector>

namespace mc {

static HANDLE g_out = INVALID_HANDLE_VALUE;
static bool g_outIsConsole = false;

static HANDLE resolveStd(DWORD which) {
    HANDLE h = GetStdHandle(which);
    if (h && h != INVALID_HANDLE_VALUE) {
        DWORD type = GetFileType(h);
        if (type != FILE_TYPE_UNKNOWN) return h;
    }
    return INVALID_HANDLE_VALUE;
}

void Console::init() {
    if (g_out != INVALID_HANDLE_VALUE) return;
    // Attach to the parent console when launched from cmd/PowerShell (GUI-subsystem exe has no console of its own).
    AttachConsole(ATTACH_PARENT_PROCESS);
    g_out = resolveStd(STD_OUTPUT_HANDLE);
    if (g_out == INVALID_HANDLE_VALUE) {
        g_out = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    if (g_out != INVALID_HANDLE_VALUE) {
        DWORD mode = 0;
        g_outIsConsole = GetConsoleMode(g_out, &mode) != 0;
    }
}

void Console::writeRaw(const char* data, size_t len) {
    if (g_out == INVALID_HANDLE_VALUE) init();
    if (g_out == INVALID_HANDLE_VALUE || len == 0) return;
    if (g_outIsConsole) {
        int wlen = MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(len), nullptr, 0);
        if (wlen > 0) {
            std::vector<wchar_t> w(static_cast<size_t>(wlen));
            MultiByteToWideChar(CP_UTF8, 0, data, static_cast<int>(len), w.data(), wlen);
            DWORD written = 0;
            WriteConsoleW(g_out, w.data(), static_cast<DWORD>(wlen), &written, nullptr);
            return;
        }
    }
    DWORD written = 0;
    WriteFile(g_out, data, static_cast<DWORD>(len), &written, nullptr);
}

void Console::write(const std::string& s) {
    writeRaw(s.data(), s.size());
}

void Console::line(const std::string& s) {
    writeRaw(s.data(), s.size());
    writeRaw("\r\n", 2);
}

void Console::printf(const char* fmt, ...) {
    char stackBuf[1024];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(stackBuf, sizeof(stackBuf), fmt, args);
    va_end(args);
    if (n < 0) return;
    if (static_cast<size_t>(n) < sizeof(stackBuf)) {
        writeRaw(stackBuf, static_cast<size_t>(n));
        return;
    }
    std::vector<char> heap(static_cast<size_t>(n) + 1);
    va_start(args, fmt);
    vsnprintf(heap.data(), heap.size(), fmt, args);
    va_end(args);
    writeRaw(heap.data(), static_cast<size_t>(n));
}

} // namespace mc
