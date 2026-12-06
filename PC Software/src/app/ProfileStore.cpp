#include "ProfileStore.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {

constexpr int kAxisCount = orbi::core::OrbiFrame::kAxisCount;

}  // namespace

QString ProfileStore::path()
{
    QString base = qEnvironmentVariable("APPDATA");
    if (base.isEmpty())
        base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    const QString dir = base + QStringLiteral("/Orbi");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/feel.json");
}

bool ProfileStore::load(orbi::core::AxisSettings& out)
{
    QFile f(path());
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

    out = s;
    return true;
}

bool ProfileStore::save(const orbi::core::AxisSettings& s)
{
    QJsonObject o;
    o.insert(QStringLiteral("schema"), 1);
    o.insert(QStringLiteral("deadzone"), double(s.deadzone));
    o.insert(QStringLiteral("curve"), double(s.curve));
    o.insert(QStringLiteral("smooth"), double(s.smooth));

    QJsonArray scale;
    for (int i = 0; i < kAxisCount; ++i)
        scale.append(double(s.scale[i]));
    o.insert(QStringLiteral("scale"), scale);

    QJsonArray rev;
    for (int i = 0; i < kAxisCount; ++i)
        rev.append(s.reversed[i]);
    o.insert(QStringLiteral("reversed"), rev);

    QFile f(path());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;

    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return true;
}
