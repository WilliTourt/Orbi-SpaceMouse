#pragma once

#include <QMessageBox>

class QGridLayout;
class QPushButton;
class QVBoxLayout;

namespace StudioDialog {
QVBoxLayout* layoutFor(QDialog& dialog);
QGridLayout* heading(const QString& title, const QString& message, const QString& icon);
void styleButton(QPushButton& button, bool primary);
void information(QWidget* parent, const QString& title, const QString& message);
void warning(QWidget* parent, const QString& title, const QString& message);
QMessageBox::StandardButton question(
    QWidget* parent, const QString& title, const QString& message,
    QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);
}
