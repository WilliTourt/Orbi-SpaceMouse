#include "AppProfiles.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

struct BuiltinFile
{
    const char* name;
    const char* json;
};

// ---------------------------------------------------------------- 内置模板
//
// 这些只是「出厂默认」。第一次运行会写到 %APPDATA%\Orbi\apps\，
// 之后就以磁盘上的为准，改速度/方向不用重新编译。

const char* kKicad3D = R"json({
  "schema": 1,
  "id": "kicad-3d",
  "name": "KiCad 3D 查看器",
  "exe": ["pcbnew.exe", "kicad.exe", "eeschema.exe"],
  "titleContains": ["3D"],
  "dragSpeed": 900,
  "wheelSteps": 6,
  "recycleRadius": 260,
  "feel": { "deadzone": 0.03, "curve": 1.15, "smooth": 0.20 },
  "axes": [
    { "kind": "drag",   "button": "left",   "dir": "x", "gain": 1.0 },
    { "kind": "drag",   "button": "left",   "dir": "y", "gain": 1.0 },
    { "kind": "wheel",  "gain": 1.0 },
    { "kind": "drag",   "button": "middle", "dir": "y", "gain": 1.0 },
    { "kind": "drag",   "button": "middle", "dir": "x", "gain": -1.0 },
    { "kind": "none" }
  ]
})json";

const char* kKicad2D = R"json({
  "schema": 1,
  "id": "kicad-2d",
  "name": "KiCad 原理图 / PCB（二维）",
  "exe": ["pcbnew.exe", "kicad.exe", "eeschema.exe"],
  "dragSpeed": 700,
  "wheelSteps": 6,
  "recycleRadius": 260,
  "feel": { "deadzone": 0.03, "curve": 1.20, "smooth": 0.25 },
  "axes": [
    { "kind": "drag",  "button": "middle", "dir": "x", "gain": 1.0 },
    { "kind": "drag",  "button": "middle", "dir": "y", "gain": 1.0 },
    { "kind": "wheel", "gain": 1.0 },
    { "kind": "none" },
    { "kind": "none" },
    { "kind": "none" }
  ]
})json";

const char* kBambu = R"json({
  "schema": 1,
  "id": "bambu-studio",
  "name": "Bambu Studio",
  "exe": ["bambu-studio.exe"],
  "dragSpeed": 800,
  "wheelSteps": 6,
  "recycleRadius": 260,
  "feel": { "deadzone": 0.03, "curve": 1.15, "smooth": 0.20 },
  "axes": [
    { "kind": "drag",  "button": "left",  "dir": "x", "gain": 1.0 },
    { "kind": "drag",  "button": "left",  "dir": "y", "gain": 1.0 },
    { "kind": "wheel", "gain": 1.0 },
    { "kind": "drag",  "button": "right", "dir": "y", "gain": 1.0 },
    { "kind": "drag",  "button": "right", "dir": "x", "gain": -1.0 },
    { "kind": "none" }
  ]
})json";

const char* kLceda = R"json({
  "schema": 1,
  "id": "lceda-pro-3d",
  "name": "LCEDA Pro 3D 预览",
  "exe": ["lceda-pro.exe", "lceda.exe", "easyeda.exe"],
  "titleContains": ["3D", "PCB"],
  "dragSpeed": 800,
  "wheelSteps": 6,
  "recycleRadius": 260,
  "feel": { "deadzone": 0.03, "curve": 1.15, "smooth": 0.20 },
  "axes": [
    { "kind": "drag",  "button": "left",   "dir": "x", "gain": 1.0 },
    { "kind": "drag",  "button": "left",   "dir": "y", "gain": 1.0 },
    { "kind": "wheel", "gain": 1.0 },
    { "kind": "drag",  "button": "middle", "dir": "y", "gain": 1.0 },
    { "kind": "drag",  "button": "middle", "dir": "x", "gain": -1.0 },
    { "kind": "none" }
  ]
})json";

const char* kPhotoshop = R"json({
  "schema": 1,
  "id": "photoshop",
  "name": "Photoshop（未验证，默认关闭）",
  "enabled": false,
  "exe": ["photoshop.exe"],
  "dragSpeed": 1200,
  "wheelSteps": 5,
  "recycleRadius": 300,
  "axes": [
    { "kind": "drag",  "button": "left", "dir": "x", "gain": 1.0, "holdKey": "space" },
    { "kind": "drag",  "button": "left", "dir": "y", "gain": 1.0, "holdKey": "space" },
    { "kind": "wheel", "gain": 1.0, "modifiers": "alt" },
    { "kind": "none" },
    { "kind": "none" },
    { "kind": "keyburst", "key": "]", "keyNeg": "[", "gain": 1.0 }
  ]
})json";

const char* kPremiere = R"json({
  "schema": 1,
  "id": "premiere",
  "name": "Premiere Pro（未验证，默认关闭）",
  "enabled": false,
  "exe": ["adobe premiere pro.exe"],
  "dragSpeed": 900,
  "wheelSteps": 5,
  "keyRate": 6,
  "axes": [
    { "kind": "wheel", "gain": 1.0, "modifiers": "shift" },
    { "kind": "wheel", "gain": 1.0 },
    { "kind": "wheel", "gain": 1.0, "modifiers": "alt" },
    { "kind": "keyburst", "key": "right", "keyNeg": "left", "gain": 1.0 },
    { "kind": "keyburst", "key": "right", "keyNeg": "left", "gain": 1.0 },
    { "kind": "keyhold",  "key": "l", "keyNeg": "j", "threshold": 0.4, "release": 0.15 }
  ]
})json";

const char* kFusion = R"json({
  "schema": 1,
  "id": "fusion",
  "name": "Autodesk Fusion",
  "exe": ["Fusion360.exe", "FusionLauncher.exe", "Fusion.exe"],
  "dragSpeed": 900,
  "wheelSteps": 6,
  "recycleRadius": 260,
  "feel": { "deadzone": 0.03, "curve": 1.15, "smooth": 0.20 },
  "axes": [
    { "kind": "drag", "button": "middle", "dir": "x", "gain": 1.0 },
    { "kind": "drag", "button": "middle", "dir": "y", "gain": 1.0 },
    { "kind": "wheel", "gain": 1.0 },
    { "kind": "drag", "button": "middle", "dir": "y", "gain": 1.0, "modifiers": "shift" },
    { "kind": "drag", "button": "middle", "dir": "x", "gain": 1.0, "modifiers": "shift" },
    { "kind": "none" }
  ]
})json";

const BuiltinFile kBuiltins[] = {
    { "kicad-3d.json", kKicad3D },
    { "kicad-2d.json", kKicad2D },
    { "bambu-studio.json", kBambu },
    { "lceda-pro-3d.json", kLceda },
    { "photoshop.json", kPhotoshop },
    { "premiere.json", kPremiere },
    { "fusion.json", kFusion },
};

}  // namespace

// ------------------------------------------------------------------ 目录

QString AppProfiles::directory()
{
    QString base = qEnvironmentVariable("APPDATA");
    if (base.isEmpty())
        base = QDir::homePath();
    return base + QStringLiteral("/Orbi/apps");
}

void AppProfiles::ensureDefaults()
{
    QDir dir(directory());
    if (!dir.exists() && !QDir().mkpath(dir.absolutePath())) {
        qWarning() << "app profiles: cannot create" << dir.absolutePath();
        return;
    }

    for (const auto& item : kBuiltins) {
        const QString path = dir.absoluteFilePath(QString::fromLatin1(item.name));
        if (QFile::exists(path))
            continue;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            continue;
        file.write(item.json);
        file.commit();
    }
}

// ------------------------------------------------------------------ 词表

bool AppProfiles::parseModifiers(const QString& text, uint8_t& out)
{
    out = orbi::core::ModNone;
    if (text.trimmed().isEmpty())
        return true;
    for (const QString& part : text.split('+', Qt::SkipEmptyParts)) {
        const QString token = part.trimmed().toLower();
        if (token == "ctrl" || token == "control") out |= orbi::core::ModCtrl;
        else if (token == "shift")                 out |= orbi::core::ModShift;
        else if (token == "alt")                   out |= orbi::core::ModAlt;
        else if (token == "win")                   out |= orbi::core::ModWin;
        else return false;
    }
    return true;
}

bool AppProfiles::parseButton(const QString& text, uint8_t& out)
{
    const QString token = text.trimmed().toLower();
    if (token.isEmpty() || token == "left") { out = orbi::core::BtnLeft;   return true; }
    if (token == "right")                   { out = orbi::core::BtnRight;  return true; }
    if (token == "middle")                  { out = orbi::core::BtnMiddle; return true; }
    if (token == "x1")                      { out = orbi::core::BtnX1;     return true; }
    if (token == "x2")                      { out = orbi::core::BtnX2;     return true; }
    return false;
}

bool AppProfiles::parseKind(const QString& text, orbi::core::AxisOutput& out)
{
    const QString token = text.trimmed().toLower();
    if (token == "none")        { out = orbi::core::AxisOutput::None;        return true; }
    if (token == "passthrough") { out = orbi::core::AxisOutput::Passthrough; return true; }
    if (token == "mousex")      { out = orbi::core::AxisOutput::MouseX;      return true; }
    if (token == "mousey")      { out = orbi::core::AxisOutput::MouseY;      return true; }
    if (token == "wheel")       { out = orbi::core::AxisOutput::Wheel;       return true; }
    if (token == "hwheel")      { out = orbi::core::AxisOutput::HWheel;      return true; }
    if (token == "drag")        { out = orbi::core::AxisOutput::Drag;        return true; }
    if (token == "keyhold")     { out = orbi::core::AxisOutput::KeyHold;     return true; }
    if (token == "keyburst")    { out = orbi::core::AxisOutput::KeyBurst;    return true; }
    return false;
}

bool AppProfiles::parseKey(const QString& text, orbi::core::KeyStroke& out)
{
    QString token = text.trimmed().toLower();
    if (token.isEmpty())
        return false;

    // 允许 "ctrl+z" 这种写法：修饰键 + 键名
    uint8_t mods = orbi::core::ModNone;
    const int split = token.lastIndexOf('+');
    if (split > 0) {
        if (!parseModifiers(token.left(split), mods))
            return false;
        token = token.mid(split + 1).trimmed();
    }

    uint16_t usage = 0;
    if (token.startsWith("0x"))
        usage = uint16_t(token.mid(2).toUShort(nullptr, 16));

    if (!usage) {
        static const struct { const char* name; uint16_t usage; } table[] = {
            { "space", 0x2C }, { "tab", 0x2B }, { "enter", 0x28 }, { "esc", 0x29 },
            { "backspace", 0x2A }, { "delete", 0x4C }, { "insert", 0x49 },
            { "home", 0x4A }, { "end", 0x4D }, { "pageup", 0x4B }, { "pagedown", 0x4E },
            { "left", 0x50 }, { "right", 0x4F }, { "up", 0x52 }, { "down", 0x51 },
            { "f1", 0x3A }, { "f2", 0x3B }, { "f3", 0x3C }, { "f4", 0x3D },
            { "f5", 0x3E }, { "f6", 0x3F }, { "f7", 0x40 }, { "f8", 0x41 },
            { "f9", 0x42 }, { "f10", 0x43 }, { "f11", 0x44 }, { "f12", 0x45 },
        };
        for (const auto& item : table) {
            if (token == QLatin1String(item.name)) {
                usage = item.usage;
                break;
            }
        }
    }

    if (!usage && token.size() == 1) {
        const QChar c = token.at(0);
        if (c >= 'a' && c <= 'z')
            usage = uint16_t(0x04 + (c.unicode() - 'a'));
        else if (c >= '1' && c <= '9')
            usage = uint16_t(0x1E + (c.unicode() - '1'));
        else if (c == '0')
            usage = 0x27;
    }

    if (!usage)
        return false;

    out = orbi::core::KeyStroke{ usage, false, mods };
    return true;
}

// ------------------------------------------------------------------ 解析

bool AppProfiles::parseObject(const QJsonObject& object, const QString& idFallback, AppProfile& out)
{
    out = AppProfile{};
    out.id      = object.value(QStringLiteral("id")).toString(idFallback);
    out.name    = object.value(QStringLiteral("name")).toString(out.id);
    out.enabled = object.value(QStringLiteral("enabled")).toBool(true);

    for (const QJsonValue& value : object.value(QStringLiteral("exe")).toArray())
        out.exe.append(value.toString().trimmed().toLower());
    for (const QJsonValue& value : object.value(QStringLiteral("titleContains")).toArray())
        out.titleContains.append(value.toString());

    if (out.exe.isEmpty())
        return false;

    out.dragSpeedPps  = float(object.value(QStringLiteral("dragSpeed")).toDouble(900.0));
    out.wheelStepsPps = float(object.value(QStringLiteral("wheelSteps")).toDouble(6.0));
    out.keyRateHz     = float(object.value(QStringLiteral("keyRate")).toDouble(6.0));
    out.recycleRadius = object.value(QStringLiteral("recycleRadius")).toInt(260);

    // 可选：这个应用单独一套死区/曲线/平滑。不写就用界面上的手感。
    const QJsonObject feel = object.value(QStringLiteral("feel")).toObject();
    if (!feel.isEmpty()) {
        out.ownFeel       = true;
        out.feel.deadzone = float(feel.value(QStringLiteral("deadzone")).toDouble(out.feel.deadzone));
        out.feel.curve    = float(feel.value(QStringLiteral("curve")).toDouble(out.feel.curve));
        out.feel.smooth   = float(feel.value(QStringLiteral("smooth")).toDouble(out.feel.smooth));
    }

    // 没写 axes 的轴一律关掉，别把「透传」当默认
    for (auto& axis : out.profile.axis)
        axis.kind = orbi::core::AxisOutput::None;

    const QJsonArray axes = object.value(QStringLiteral("axes")).toArray();
    for (int index = 0; index < axes.size() && index < orbi::core::OrbiFrame::kAxisCount; ++index) {
        const QJsonObject axis = axes.at(index).toObject();

        orbi::core::AxisMap map;
        map.kind = orbi::core::AxisOutput::None;

        orbi::core::AxisOutput kind = orbi::core::AxisOutput::None;
        if (!parseKind(axis.value(QStringLiteral("kind")).toString(), kind)) {
            qWarning() << "app profile: unknown kind on axis" << index << out.id;
            continue;
        }
        map.kind = kind;

        map.gain = float(axis.value(QStringLiteral("gain")).toDouble(1.0));
        map.vertical = axis.value(QStringLiteral("dir")).toString().compare(
                           QStringLiteral("y"), Qt::CaseInsensitive) == 0;

        if (axis.contains(QStringLiteral("modifiers")))
            parseModifiers(axis.value(QStringLiteral("modifiers")).toString(), map.modifiers);
        if (axis.contains(QStringLiteral("button")))
            parseButton(axis.value(QStringLiteral("button")).toString(), map.button);

        // 被动模式：只有用户自己按着这个键时才动（我们不代按鼠标键）
        map.holdButton = 0xFF;
        if (axis.contains(QStringLiteral("whenHeld"))) {
            const QString held = axis.value(QStringLiteral("whenHeld")).toString().trimmed();
            uint8_t button = 0xFF;
            if (!held.isEmpty() && parseButton(held, button))
                map.holdButton = button;
        }

        if (axis.contains(QStringLiteral("holdKey"))) {
            orbi::core::KeyStroke hold{};
            if (parseKey(axis.value(QStringLiteral("holdKey")).toString(), hold))
                map.holdKey = hold.scancode;
        }
        if (axis.contains(QStringLiteral("key")))
            parseKey(axis.value(QStringLiteral("key")).toString(), map.keyPos);
        if (axis.contains(QStringLiteral("keyNeg")))
            parseKey(axis.value(QStringLiteral("keyNeg")).toString(), map.keyNeg);

        map.pressThreshold   = float(axis.value(QStringLiteral("threshold")).toDouble(0.35));
        map.releaseThreshold = float(axis.value(QStringLiteral("release")).toDouble(0.15));

        out.profile.axis[index] = map;
    }

    return true;
}

bool AppProfiles::parseFile(const QString& path, AppProfile& out)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        qWarning() << "app profile: bad json" << path << error.errorString();
        return false;
    }

    if (!parseObject(doc.object(), QFileInfo(path).completeBaseName(), out)) {
        qWarning() << "app profile: missing exe list" << path;
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ 加载

void AppProfiles::loadBuiltins()
{
    for (const auto& item : kBuiltins) {
        QJsonParseError error{};
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(item.json), &error);
        if (error.error != QJsonParseError::NoError || !doc.isObject()) {
            qWarning() << "builtin profile broken:" << item.name;
            continue;
        }
        AppProfile profile;
        if (!parseObject(doc.object(), QString::fromLatin1(item.name), profile)) {
            qWarning() << "builtin profile invalid:" << item.name;
            continue;
        }
        m_list.push_back(profile);
    }
}

void AppProfiles::reload()
{
    m_list.clear();

    QDir dir(directory());
    const QStringList files = dir.exists()
        ? dir.entryList({ QStringLiteral("*.json") }, QDir::Files, QDir::Name)
        : QStringList{};

    for (const QString& name : files) {
        AppProfile profile;
        if (parseFile(dir.absoluteFilePath(name), profile))
            m_list.push_back(profile);
    }

    if (m_list.empty())
        loadBuiltins();

    for (const auto& profile : m_list)
        qInfo() << "app profile:" << profile.id << profile.exe
                << (profile.enabled ? "" : "(disabled)");
}

const AppProfile* AppProfiles::match(const QString& exeLower, const QString& title) const
{
    const AppProfile* best = nullptr;
    int bestScore = 0;

    for (const auto& item : m_list) {
        if (!item.enabled || item.exe.isEmpty())
            continue;
        if (!item.exe.contains(exeLower, Qt::CaseInsensitive))
            continue;

        int score = 1;
        if (!item.titleContains.isEmpty()) {
            bool hit = false;
            for (const QString& token : item.titleContains) {
                if (!token.isEmpty() && title.contains(token, Qt::CaseInsensitive)) {
                    hit = true;
                    break;
                }
            }
            if (!hit)
                continue;
            score = 10;
        }
        if (score > bestScore) {
            bestScore = score;
            best = &item;
        }
    }
    return best;
}
