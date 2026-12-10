#include "StudioDialog.h"
#include "Theme.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

QVBoxLayout* StudioDialog::layoutFor(QDialog& dialog)
{
    dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(20);
    return layout;
}

QGridLayout* StudioDialog::heading(const QString& title, const QString& message, const QString& icon)
{
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);
    auto* symbol = new QLabel;
    symbol->setPixmap(QIcon(icon).pixmap(QSize(44, 44), symbol->devicePixelRatioF()));
    grid->addWidget(symbol, 0, 0);
    auto* heading = new QLabel(title);
    heading->setTextFormat(Qt::PlainText);
    heading->setStyleSheet("font-size:17px;font-weight:700;");
    grid->addWidget(heading, 0, 1, Qt::AlignVCenter);
    if (!message.isEmpty()) {
        auto* body = new QLabel(message);
        body->setTextFormat(Qt::PlainText);
        body->setWordWrap(true);
        body->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        grid->addWidget(body, 1, 1);
    }
    return grid;
}

void StudioDialog::styleButton(QPushButton& button, bool primary)
{
    const int corners = qApp->property("controlCorners").toInt();
    const int radius = corners == 3 ? orbi::theme::footerControlHeight / 2
                                    : orbi::theme::controlRadius(corners);
    button.setObjectName(primary ? "Apply" : "ReadDeviceConfig");
    button.setFixedHeight(orbi::theme::footerControlHeight);
    button.setMinimumWidth(88);
    button.setProperty("orbiRadius", radius);
    button.style()->unpolish(&button);
    button.style()->polish(&button);
}

namespace {
QMessageBox::StandardButton showMessage(QWidget* parent, const QString& title, const QString& message,
                                        const QString& icon, QDialogButtonBox::StandardButtons buttons,
                                        QDialogButtonBox::StandardButton defaultButton)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.setFixedWidth(460);
    auto* layout = StudioDialog::layoutFor(dialog);
    layout->addLayout(StudioDialog::heading(title, message, icon));
    auto* actions = new QDialogButtonBox(buttons);
    layout->addWidget(actions);
    if (auto* ok = actions->button(QDialogButtonBox::Ok)) {
        ok->setText(QStringLiteral("确定"));
        StudioDialog::styleButton(*ok, true);
    }
    if (auto* yes = actions->button(QDialogButtonBox::Yes)) {
        yes->setText(QStringLiteral("确认"));
        StudioDialog::styleButton(*yes, defaultButton != QDialogButtonBox::No);
    }
    if (auto* no = actions->button(QDialogButtonBox::No)) {
        no->setText(QStringLiteral("取消"));
        StudioDialog::styleButton(*no, defaultButton == QDialogButtonBox::No);
    }
    auto* defaultAction = actions->button(defaultButton);
    if (!defaultAction)
        defaultAction = actions->button(buttons.testFlag(QDialogButtonBox::Yes)
                                        ? QDialogButtonBox::Yes : QDialogButtonBox::Ok);
    if (defaultAction) {
        defaultAction->setDefault(true);
        defaultAction->setFocus();
    }
    QObject::connect(actions, &QDialogButtonBox::clicked, &dialog, [&](QAbstractButton* button) {
        dialog.done(static_cast<int>(actions->standardButton(button)));
    });
    const int result = dialog.exec();
    return result == QDialog::Rejected ? QMessageBox::No
                                       : static_cast<QMessageBox::StandardButton>(result);
}
}

void StudioDialog::information(QWidget* parent, const QString& title, const QString& message)
{
    showMessage(parent, title, message, ":/art/dialog-info.svg", QDialogButtonBox::Ok, QDialogButtonBox::Ok);
}

void StudioDialog::warning(QWidget* parent, const QString& title, const QString& message)
{
    showMessage(parent, title, message, ":/art/dialog-warning.svg", QDialogButtonBox::Ok, QDialogButtonBox::Ok);
}

QMessageBox::StandardButton StudioDialog::question(QWidget* parent, const QString& title, const QString& message,
                                                   QMessageBox::StandardButtons buttons,
                                                   QMessageBox::StandardButton defaultButton)
{
    return showMessage(parent, title, message, ":/art/dialog-question.svg",
                       QDialogButtonBox::StandardButtons::fromInt(buttons.toInt()),
                       static_cast<QDialogButtonBox::StandardButton>(defaultButton));
}
