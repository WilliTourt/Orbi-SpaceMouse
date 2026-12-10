#include "StudioDialog.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

QVBoxLayout* StudioDialog::layoutFor(QDialog& dialog)
{
    dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(20);
    return layout;
}

QHBoxLayout* StudioDialog::heading(const QString& title, const QString& message, const QString& icon)
{
    auto* row = new QHBoxLayout;
    row->setSpacing(14);
    auto* symbol = new QLabel;
    symbol->setPixmap(QIcon(icon).pixmap(QSize(44, 44), symbol->devicePixelRatioF()));
    row->addWidget(symbol, 0, Qt::AlignTop);

    auto* copy = new QVBoxLayout;
    copy->setSpacing(5);
    auto* heading = new QLabel(title);
    heading->setTextFormat(Qt::PlainText);
    auto font = heading->font();
    font.setBold(true);
    font.setPixelSize(17);
    heading->setFont(font);
    copy->addWidget(heading);
    if (!message.isEmpty()) {
        auto* body = new QLabel(message);
        body->setTextFormat(Qt::PlainText);
        body->setWordWrap(true);
        copy->addWidget(body);
    }
    row->addLayout(copy, 1);
    return row;
}

QString StudioDialog::buttonStyle(bool dark)
{
    return QStringLiteral(R"(
        QDialogButtonBox QPushButton {min-width:64px;padding:7px 12px;}
        QDialogButtonBox QPushButton#DialogPrimary {background:%1;color:%2;}
        QDialogButtonBox QPushButton#DialogPrimary:hover {background:%3;}
        QDialogButtonBox QPushButton:focus {border:2px solid %4;padding:5px 10px;}
    )").arg(dark ? "#8ad6c6" : "#126c69", dark ? "#153b35" : "#ffffff",
            dark ? "#ade7da" : "#0e5855", dark ? "#a4e3d2" : "#126c69");
}

namespace {
QMessageBox::StandardButton showMessage(QWidget* parent, const QString& title, const QString& message,
                                        const QString& icon, QDialogButtonBox::StandardButtons buttons,
                                        QDialogButtonBox::StandardButton defaultButton)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.setFixedWidth(400);
    auto* layout = StudioDialog::layoutFor(dialog);
    layout->addLayout(StudioDialog::heading(title, message, icon));
    auto* actions = new QDialogButtonBox(buttons);
    layout->addWidget(actions);
    if (auto* ok = actions->button(QDialogButtonBox::Ok)) {
        ok->setText(QStringLiteral("确定"));
        ok->setObjectName("DialogPrimary");
    }
    if (auto* yes = actions->button(QDialogButtonBox::Yes)) {
        yes->setText(QStringLiteral("确认"));
        yes->setObjectName("DialogPrimary");
    }
    if (auto* no = actions->button(QDialogButtonBox::No))
        no->setText(QStringLiteral("取消"));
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
