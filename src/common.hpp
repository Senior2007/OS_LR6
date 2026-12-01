#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>

#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

inline void console_utf8() {
    _setmode(_fileno(stdout), _O_U8TEXT);
}

inline void log(const wchar_t* operation, const std::wstring& object,
                const std::wstring& result = L"OK", DWORD code = 0) {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::wcout << std::setfill(L'0') << L'[' << std::setw(2) << now.wHour
               << L':' << std::setw(2) << now.wMinute << L':'
               << std::setw(2) << now.wSecond << L'.'
               << std::setw(3) << now.wMilliseconds << L"] "
               << operation << L" object=" << object << L" result=" << result;
    if (code) std::wcout << L" code=" << code;
    std::wcout << std::endl;
}

inline void log_error(const wchar_t* api, const std::wstring& object, DWORD code,
                      const wchar_t* operation) {
    wchar_t buffer[512]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, 0, buffer, 512, nullptr);
    std::wstring message(buffer);
    const auto end = message.find_last_not_of(L"\r\n ");
    message = end == std::wstring::npos ? L"System message unavailable"
                                        : message.substr(0, end + 1);
    log(operation, object, std::wstring(L"ERROR api=") + api + L" text=" + message, code);
}

struct WinError {};

inline void check(DWORD code, const wchar_t* api, const std::wstring& object,
                  const wchar_t* operation) {
    if (code == ERROR_SUCCESS) return;
    log_error(api, object, code, operation);
    throw WinError{};
}

class Key {
public:
    HKEY handle = nullptr;
    Key() = default;
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
    ~Key() {
        if (!handle) return;
        const LSTATUS status = RegCloseKey(handle);
        if (status != ERROR_SUCCESS)
            log_error(L"RegCloseKey", name, status, L"REG_CLOSE");
    }

    std::wstring name;
    void open(HKEY parent, const std::wstring& path, REGSAM access) {
        name = path;
        check(RegOpenKeyExW(parent, path.c_str(), 0, access, &handle),
              L"RegOpenKeyExW", path, L"REG_OPEN");
    }
    DWORD create(HKEY parent, const std::wstring& path, REGSAM access) {
        name = path;
        DWORD disposition = 0;
        check(RegCreateKeyExW(parent, path.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                             access, nullptr, &handle, &disposition),
              L"RegCreateKeyExW", path, L"REG_CREATE");
        return disposition;
    }
};

inline bool missing(LSTATUS status) {
    return status == ERROR_FILE_NOT_FOUND || status == ERROR_KEY_DELETED;
}

inline unsigned number(std::wstring_view arg, unsigned low, unsigned high) {
    if (arg.empty() || arg.size() > 8 || arg.find_first_not_of(L"0123456789") != arg.npos)
        throw std::invalid_argument("Expected a decimal number");
    const auto value = std::stoul(std::wstring(arg));
    if (value < low || value > high) throw std::invalid_argument("Number out of range");
    return static_cast<unsigned>(value);
}

inline std::wstring run_path(std::wstring_view student, std::wstring_view run) {
    if (student.size() != 3) throw std::invalid_argument("STUDENT_ID must have three digits");
    number(student, 0, 999);
    if (run.empty() || run.size() > 48 || run.find_first_not_of(
            L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != run.npos)
        throw std::invalid_argument("RUN_ID must contain 1-48 letters, digits, '_' or '-'");
    return L"Software\\OSiSP\\Lab06\\Student_" + std::wstring(student)
         + L"\\Run_" + std::wstring(run);
}

inline int report_argument(const std::exception& error) {
    const std::string message(error.what());
    log(L"ARGUMENTS", L"command line",
        L"ERROR " + std::wstring(message.begin(), message.end()) + L" (see --help)");
    return 2;
}

inline LARGE_INTEGER counter() {
    LARGE_INTEGER tick{};
    if (!QueryPerformanceCounter(&tick))
        check(GetLastError(), L"QueryPerformanceCounter", L"clock", L"TIMER");
    return tick;
}

inline double elapsed_ms(LARGE_INTEGER start, LARGE_INTEGER finish) {
    LARGE_INTEGER frequency{};
    if (!QueryPerformanceFrequency(&frequency))
        check(GetLastError(), L"QueryPerformanceFrequency", L"clock", L"TIMER");
    return 1000.0 * static_cast<double>(finish.QuadPart - start.QuadPart)
                  / static_cast<double>(frequency.QuadPart);
}
