#pragma once

#include <QString>
#include <QStringList>

#include <vector>

#include "config/Profile.h"
#include "engine/AxisProcessor.h"

class QJsonObject;

// 一个「按应用生效」的配置。
//
// 和 ProfileStore 里的三套手感不同：这里的配置靠前台进程名 + 窗口标题匹配，
// 进了 KiCad 的窗口就自动套用，离开就恢复。
// 存在 %APPDATA%\Orbi\apps\*.json，可以手改，不用重编译。
struct AppProfile
{
    bool        enabled = true;
    QString     id;
    QString     name;
    QStringList exe;            // 小写进程名
    QStringList titleContains;  // 任一命中才算；空 = 不限制

    orbi::core::Profile profile;   // 只用里面的轴映射，按键仍用界面上的绑定

    float dragSpeedPps  = 900.0f;
    float wheelStepsPps = 6.0f;
    float keyRateHz     = 6.0f;
    int   recycleRadius = 260;

    bool                   ownFeel = false;
    orbi::core::AxisSettings feel;
};

class AppProfiles
{
public:
    // 首次运行把内置模板写到 %APPDATA%/Orbi/apps 下
    void ensureDefaults();

    // 重新读目录里的 *.json。没有任何文件时用内置模板。
    void reload();

    // 命中返回最高优先级的那个（带标题条件优先）
    const AppProfile* match(const QString& exeLower, const QString& title) const;

    const std::vector<AppProfile>& all() const { return m_list; }

    static QString directory();

private:
    void   loadBuiltins();
    bool   parseFile(const QString& path, AppProfile& out);
    bool   parseObject(const QJsonObject& object, const QString& idFallback, AppProfile& out);
    static bool parseKey(const QString& text, orbi::core::KeyStroke& out);
    static bool parseModifiers(const QString& text, uint8_t& out);
    static bool parseButton(const QString& text, uint8_t& out);
    static bool parseKind(const QString& text, orbi::core::AxisOutput& out);

    std::vector<AppProfile> m_list;
};
