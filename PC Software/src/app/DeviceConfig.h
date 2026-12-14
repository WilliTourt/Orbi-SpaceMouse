#pragma once
#include <QByteArray>
#include <QString>
#include <functional>
class QWidget;
struct DeviceSnapshot { QByteArray config,status; QString id; };
using ConfigReceived = std::function<void(const DeviceSnapshot&)>;
void readDeviceBattery(QWidget* context, std::function<void(int,bool)> received);
void readLightingConfig(QWidget* context, const QString& deviceId, ConfigReceived received);
QWidget* createDeviceConfig(QWidget* parent, ConfigReceived received, bool lighting, QWidget* resetControls);
void loadDeviceSnapshot(QWidget* page,const DeviceSnapshot& snapshot);

void setConfigDegrees(QWidget* page,bool degrees);
