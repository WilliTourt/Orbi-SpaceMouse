#pragma once
#include <QByteArray>
#include <functional>
class QWidget;
using ConfigReceived = std::function<void(const QByteArray&)>;
void readDeviceBattery(QWidget* context, std::function<void(int,bool)> received);
void readLightingConfig(QWidget* context, ConfigReceived received);
QWidget* createDeviceConfig(QWidget* parent, ConfigReceived received, bool lighting, QWidget* resetControls);
