#pragma once

#include <QComboBox>
#include <QAbstractItemView>
#include <QStyle>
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
protected:
    void showPopup() override {
        auto* popup=view()->window();
        const int mode=QSettings().value("view/corners",2).toInt();
        const int radius=mode==0?0:mode==1?8:mode==2?12:height()/2;
        popup->setAttribute(Qt::WA_TranslucentBackground);
        popup->setStyleSheet(QStringLiteral(
            "QComboBoxPrivateContainer {border:none;border-radius:%1px;padding:%2px 0;}"
            "QAbstractItemView {border:0;background:transparent;}")
            .arg(radius).arg(radius/2+1));
        QComboBox::showPopup();
    }
    void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};
