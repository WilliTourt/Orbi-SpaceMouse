#pragma once

#include <QString>

#include "engine/AxisProcessor.h"

// 手感参数的持久化。
//
// 存一个 JSON，路径 %APPDATA%\Orbi\feel.json。
// 只存「手感」这一层（死区/曲线/平滑/各轴倍率/反相），
// 按键绑定和应用配置以后各自存各自的文件。
class ProfileStore
{
public:
    static QString path(int profile = 0);

    static bool load(orbi::core::AxisSettings& out, int profile = 0);
    static bool save(const orbi::core::AxisSettings& s, int profile = 0);
};
