#pragma once

#include <QMessageBox>

class QHBoxLayout;
class QVBoxLayout;

namespace StudioDialog {
QVBoxLayout* layoutFor(QDialog& dialog);
QHBoxLayout* heading(const QString& title, const QString& message, const QString& icon);
QString buttonStyle(bool dark);
void information(QWidget* parent, const QString& title, const QString& message);
void warning(QWidget* parent, const QString& title, const QString& message);
QMessageBox::StandardButton question(
    QWidget* parent, const QString& title, const QString& message,
    QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);
}
