#pragma once
#include <QSpinBox>
#include <QWheelEvent>

template<class Base>
class ConfigSpinBox final : public Base {
protected:
    void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};
