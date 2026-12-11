#include "navlib_log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

namespace orbi::navlib {

namespace {

constexpr long long kMaxBytes = 1024 * 1024;

std::mutex& logMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::string logPath()
{
    char temp[MAX_PATH] = {};
    if (!GetTempPathA(MAX_PATH, temp))
        return {};
    return std::string(temp) + "OrbiNavlib.log";
}

const char* levelTag(const char* level)
{
    return level ? level : "INFO";
}

void write(const char* level, const char* text)
{
    if (!text)
        return;

    SYSTEMTIME st{};
    GetLocalTime(&st);

    std::lock_guard<std::mutex> lock(logMutex());

    const std::string path = logPath();
    if (path.empty())
        return;

    // 太大就直接重开，保留最近的内容比无限增长重要
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &info)) {
        const long long size = (long long(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
        if (size > kMaxBytes)
            DeleteFileA(path.c_str());
    }

    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "a") != 0 || !file)
        return;

    std::fprintf(file, "%04d-%02d-%02d %02d:%02d:%02d.%03d [%s] %s\n",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                 st.wMilliseconds, levelTag(level), text);
    std::fclose(file);
}

}  // namespace

bool traceEnabled()
{
    static const bool enabled = [] {
        char buffer[8] = {};
        const DWORD length = GetEnvironmentVariableA("ORBI_NAVLIB_TRACE", buffer, sizeof(buffer));
        return length > 0 && buffer[0] != '0';
    }();
    return enabled;
}

void logLine(const char* text)
{
    write("INFO", text);
}

void logFormat(const char* format, ...)
{
    char buffer[1024] = {};
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    write("INFO", buffer);
}

void logTrace(const char* format, ...)
{
    if (!traceEnabled())
        return;

    char buffer[1024] = {};
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    write("TRACE", buffer);
}

}  // namespace orbi::navlib
