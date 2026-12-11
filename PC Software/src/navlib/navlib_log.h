#pragma once

namespace orbi::navlib {

// 日志写到 %TEMP%\OrbiNavlib.log，超过 1 MB 自动重来。
// 只有 ORBI_NAVLIB_TRACE=1 时才写 trace 级别，避免刷爆磁盘。
void logLine(const char* text);
void logFormat(const char* format, ...);
void logTrace(const char* format, ...);
bool traceEnabled();

}  // namespace orbi::navlib
