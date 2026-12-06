#pragma once

#include <string>

namespace orbi::core {

struct ForegroundApp
{
    bool        valid = false;
    std::string exeName;   // 小写文件名，如 "sldworks.exe"
    std::string exePath;   // 完整路径
    std::string title;     // 窗口标题
};

// 查当前前台窗口属于哪个进程。
// 内部做了 UWP / ApplicationFrameHost 的简单处理。
class AppWatcher
{
public:
    ForegroundApp query() const;
};

}  // namespace orbi::core
