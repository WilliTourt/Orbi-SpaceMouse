#include "ProfileStore.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <algorithm>

namespace {

constexpr int kAxisCount = orbi::core::OrbiFrame::kAxisCount;

}  // namespace

QString ProfileStore::path(int profile)
{
    QString base = qEnvironmentVariable("APPDATA");
    if (base.isEmpty())
        base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    const QString dir = base + QStringLiteral("/Orbi");
    QDir().mkpath(dir);
    return dir + QStringList{"/feel.json","/feel-solidworks.json","/feel-blender.json",
                             "/feel-kicad.json","/feel-bambu-studio.json","/feel-lceda.json",
                             "/feel-photoshop.json","/feel-premiere.json",
                             "/feel-fusion.json", "/feel-catia.json",
                             "/feel-nx.json"}.at(profile);
}

bool ProfileStore::load(orbi::core::AxisSettings& out, int profile)
{
    QFile f(path(profile));
    if (!f.open(QIODevice::ReadOnly))
        return false;

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return false;

    const QJsonObject o = doc.object();

    orbi::core::AxisSettings s = out;
    s.deadzone = float(o.value(QStringLiteral("deadzone")).toDouble(s.deadzone));
    s.curve    = float(o.value(QStringLiteral("curve")).toDouble(s.curve));
    s.smooth   = float(o.value(QStringLiteral("smooth")).toDouble(s.smooth));

    const QJsonArray scale = o.value(QStringLiteral("scale")).toArray();
    for (int i = 0; i < kAxisCount && i < scale.size(); ++i)
        s.scale[i] = float(scale.at(i).toDouble(s.scale[i]));

    const QJsonArray rev = o.value(QStringLiteral("reversed")).toArray();
    for (int i = 0; i < kAxisCount && i < rev.size(); ++i)
        s.reversed[i] = rev.at(i).toBool(s.reversed[i]);

    const auto extended = o.value(QStringLiteral("extendedOutput")).toArray();
    const auto limits = o.value(QStringLiteral("outputPercent")).toArray();
    for (int i = 0; i < kAxisCount; ++i) {
        if (i < extended.size())
            s.extendedOutput[i] = extended.at(i).toBool(s.extendedOutput[i]);
        if (i < limits.size())
            s.outputPercent[i] = std::clamp(limits.at(i).toInt(s.outputPercent[i]),
                orbi::core::AxisSettings::minOutputPercent, orbi::core::AxisSettings::maxOutputPercent);
    }

    const auto zones = o.value("axisDeadzone").toArray();
    for (int i=0; i<kAxisCount && i<zones.size(); ++i)
        s.axisDeadzone[i] = float(zones[i].toDouble(-1));
    out = s;
    return true;
}

bool ProfileStore::save(const orbi::core::AxisSettings& s, int profile)
{
    QJsonObject o;
    o.insert(QStringLiteral("schema"), 1);
    o.insert(QStringLiteral("deadzone"), double(s.deadzone));
    o.insert(QStringLiteral("curve"), double(s.curve));
    o.insert(QStringLiteral("smooth"), double(s.smooth));

    QJsonArray zones;
    for (float zone : s.axisDeadzone) zones.append(zone);
    o.insert("axisDeadzone", zones);
    QJsonArray scale;
    for (int i = 0; i < kAxisCount; ++i)
        scale.append(double(s.scale[i]));
    o.insert(QStringLiteral("scale"), scale);

    QJsonArray rev;
    for (int i = 0; i < kAxisCount; ++i)
        rev.append(s.reversed[i]);
    o.insert(QStringLiteral("reversed"), rev);
    QJsonArray extended;
    QJsonArray limits;
    for (int i = 0; i < kAxisCount; ++i) {
        extended.append(s.extendedOutput[i]);
        limits.append(s.outputPercent[i]);
    }
    o.insert(QStringLiteral("extendedOutput"), extended);
    o.insert(QStringLiteral("outputPercent"), limits);

    QSaveFile f(path(profile));
    if (!f.open(QIODevice::WriteOnly))
        return false;

    const auto data = QJsonDocument(o).toJson(QJsonDocument::Indented);
    return f.write(data) == data.size() && f.commit();
}
