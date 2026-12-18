#pragma once
#include <QByteArray>
#include <QString>
#include <functional>
#include <utility>
class QWidget;
struct DeviceSnapshot { QByteArray config,status; QString id; };
using ConfigReceived = std::function<void(const DeviceSnapshot&)>;
std::pair<int, bool> usbBatteryReading(const QByteArray& status);
void readDeviceBattery(QWidget* context, const QString& deviceId, std::function<void(int,bool)> received);
void readLightingConfig(QWidget* context, const QString& deviceId, ConfigReceived received);
QWidget* createDeviceConfig(QWidget* parent, ConfigReceived received, bool lighting, QWidget* resetControls);
void loadDeviceSnapshot(QWidget* page,const DeviceSnapshot& snapshot);

void setConfigDegrees(QWidget* page,bool degrees);
