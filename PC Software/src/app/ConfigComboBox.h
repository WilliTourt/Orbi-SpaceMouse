#pragma once

#include <QApplication>
#include <QComboBox>
#include <QListView>
#include <QAbstractItemView>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QSettings>
#include <QWheelEvent>

inline void applyControlOutline(QWidget* widget,int mode,int referenceHeight){
    const int maximum=qMin(qMin(widget->width(),widget->height()),referenceHeight)/2;
    const int radius=qMin(maximum,mode==0?0:mode==1?8:mode==2?12:maximum);
    if(widget->property("orbiRadius")==radius)return;
    widget->setProperty("orbiRadius",radius);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

class ConfigComboBox final : public QComboBox {
    class OptionDelegate final : public QStyledItemDelegate {
        QComboBox* combo;
    public:
        explicit OptionDelegate(QComboBox* owner):QStyledItemDelegate(owner),combo(owner){}
        void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
            QStyledItemDelegate::paint(painter,option,index);
            if(index.row()!=combo->currentIndex())return;
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(QApplication::palette().color(QPalette::Highlight));
            painter->drawRoundedRect(QRectF(option.rect.left()+5,option.rect.center().y()-7,3,15),1.5,1.5);
            painter->restore();
        }
    };
public:
    ConfigComboBox(){setView(new QListView);setItemDelegate(new OptionDelegate(this));}
protected:
    void showPopup() override {
        auto* popup=view()->window();
        const int mode=QSettings().value("view/corners",2).toInt();
        const int radius=mode==0?0:mode==1?8:mode==2?12:height()/2;
        const bool dark=qApp->property("darkTheme").toBool();
        popup->setAttribute(Qt::WA_StyledBackground);
        const auto background=QColor(qApp->property("popupBackground").toString());
        auto palette=popup->palette();
        palette.setColor(QPalette::Window,background.isValid()?background:QColor(dark?"#303836":"#f8faf9"));
        popup->setPalette(palette);
        popup->setAutoFillBackground(true);
        popup->setStyleSheet(QStringLiteral(
            "QComboBoxPrivateContainer {background-color:%3;border:none;border-radius:%1px;padding:%2px 0;}"
            "QAbstractItemView {border:0;background:%3;} QAbstractItemView::item {padding:7px 12px 7px 18px;}")
            .arg(radius).arg(radius/2+1).arg(dark?"#303836":"#f8faf9"));
        QComboBox::showPopup();
    }
    void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};
