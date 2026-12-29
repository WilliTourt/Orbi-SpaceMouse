#include "SoftwareBar.h"
#include "HoverButton.h"

#include <QAbstractButton>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QEvent>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <functional>
#include <memory>

class StripFade final : public QWidget
{
public:
    StripFade(QScrollArea* strip, int length) : QWidget(strip), m_strip(strip), m_length(length)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        auto* bar = strip->horizontalScrollBar();
        connect(bar, &QScrollBar::valueChanged, this, [this] { update(); });
        connect(bar, &QScrollBar::rangeChanged, this, [this] { update(); });
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        const auto* bar = m_strip->horizontalScrollBar();
        const QColor background(qApp->property("darkTheme").toBool() ? "#26282d" : "#fafafa");
        QColor clear = background;
        clear.setAlpha(0);
        auto drawEdge = [&](int edge, int direction) {
            QLinearGradient fade(edge, 0, edge + direction * m_length, 0);
            fade.setColorAt(0, background);
            fade.setColorAt(1, clear);
            painter.fillRect(direction > 0 ? 0 : width() - m_length, 0, m_length, height(), fade);
        };
        if (bar->value() > bar->minimum())
            drawEdge(0, 1);
        if (bar->value() < bar->maximum())
            drawEdge(width(), -1);
    }

private:
    QScrollArea* m_strip;
    const int m_length;
};

class SoftwareStrip final : public QScrollArea
{
public:
    static constexpr int kButtonSize = 44;
    static constexpr int kSpacing = 12;
    static constexpr int kFadeLength = kButtonSize * 3 / 2 + kSpacing;

    explicit SoftwareStrip(QWidget* parent = nullptr)
        : QScrollArea(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWidgetResizable(false);
        setFocusPolicy(Qt::NoFocus);
        setAlignment(Qt::AlignVCenter);
        // Balance the scrollbar below the icons so they stay centred in the header.
        setViewportMargins(0, 8, 0, 0);
        setFixedHeight(kButtonSize + 18);
        horizontalScrollBar()->setObjectName("SoftwareScroll");
        horizontalScrollBar()->setSingleStep(kButtonSize + kSpacing);
        for (auto side : {Qt::AlignLeft, Qt::AlignRight}) {
            auto* spacer = new QWidget;
            spacer->setFixedWidth(kButtonSize);
            addScrollBarWidget(spacer, side);
        }
        viewport()->setAutoFillBackground(false);
        m_fade = new StripFade(this, kFadeLength);
    }

    QSize sizeHint() const override { return {maximumWidth(), height()}; }

    void watch(QWidget* widget)
    {
        widget->installEventFilter(this);
    }

    void beginDrag(int globalX)
    {
        m_dragStartX = globalX;
        m_dragStartValue = horizontalScrollBar()->value();
    }

    void dragTo(int globalX)
    {
        horizontalScrollBar()->setValue(m_dragStartValue - (globalX - m_dragStartX));
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QScrollArea::resizeEvent(event);
        m_fade->setGeometry(viewport()->geometry());
        m_fade->raise();
    }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Wheel) {
            auto* wheel = static_cast<QWheelEvent*>(event);
            const QPoint angle = wheel->angleDelta();
            const int delta = angle.x() != 0 ? angle.x() : -angle.y();
            m_wheelRemainder += delta * (kButtonSize + kSpacing);
            const int steps = m_wheelRemainder / 120;
            m_wheelRemainder -= steps * 120;
            if (steps != 0)
                horizontalScrollBar()->setValue(horizontalScrollBar()->value() + steps);
            else if (delta != 0) {
                const int direction = delta > 0 ? 1 : -1;
                if (horizontalScrollBar()->value() != (direction > 0 ? horizontalScrollBar()->maximum() : horizontalScrollBar()->minimum()))
                    horizontalScrollBar()->setValue(horizontalScrollBar()->value() + direction);
            }
            return true;
        }
        return QScrollArea::eventFilter(watched, event);
    }

private:
    StripFade* m_fade;
    int m_dragStartX = 0;
    int m_dragStartValue = 0;
    int m_wheelRemainder = 0;
};

class StripButton final : public HoverButton
{
public:
    StripButton(SoftwareStrip* strip, QWidget* parent)
        : HoverButton(parent), m_strip(strip)
    {
        setStyleSheet("QPushButton#ProfileTab { padding: 0px; }");
        setIconCentered(true);
        setFixedSize(SoftwareStrip::kButtonSize, SoftwareStrip::kButtonSize);
        setIconSize(QSize(24, 24));
        setCursor(Qt::PointingHandCursor);
        m_hint.setSingleShot(true);
        m_hint.setInterval(140);
        connect(&m_hint, &QTimer::timeout, this, [this] {
            const QPoint global = QCursor::pos();
            const QPoint local = mapFromGlobal(global);
            if (isVisible() && !QApplication::mouseButtons() && visibleRegion().contains(local)) {
                QHelpEvent hint(QEvent::ToolTip, local, global);
                QApplication::sendEvent(this, &hint);
            }
        });
        connect(strip->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] {
            if (underMouse())
                m_hint.start();
        });
    }

protected:
    void enterEvent(QEnterEvent* event) override
    {
        HoverButton::enterEvent(event);
        m_hint.start();
    }

    void leaveEvent(QEvent* event) override
    {
        m_hint.stop();
        HoverButton::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton) {
            m_leftDown = true;
            m_dragging = false;
            m_pressX = event->globalPosition().toPoint().x();
            m_pressY = event->globalPosition().toPoint().y();
            m_strip->beginDrag(m_pressX);
        }
        HoverButton::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_leftDown && !m_dragging) {
            const QPoint global = event->globalPosition().toPoint();
            if (qAbs(global.x() - m_pressX) >= QApplication::startDragDistance() ||
                qAbs(global.y() - m_pressY) >= QApplication::startDragDistance()) {
                m_dragging = true;
                setDown(false);
                m_strip->viewport()->setCursor(Qt::ClosedHandCursor);
            }
        }
        if (m_dragging) {
            m_strip->dragTo(event->globalPosition().toPoint().x());
            event->accept();
            return;
        }
        HoverButton::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && m_leftDown) {
            m_leftDown = false;
            if (m_dragging) {
                m_dragging = false;
                m_strip->viewport()->unsetCursor();
                event->accept();
                return;
            }
        }
        HoverButton::mouseReleaseEvent(event);
    }

private:
    QTimer m_hint;
    SoftwareStrip* m_strip = nullptr;
    bool m_leftDown = false;
    bool m_dragging = false;
    int m_pressX = 0;
    int m_pressY = 0;
};

namespace {

QStringList defaultPinned()
{
    return {"solidworks", "fusion", "catia", "nx", "blender", "kicad"};
}

}

SoftwareBar::SoftwareBar(QWidget* parent)
    : QWidget(parent)
{
    m_apps = {
        {1, "solidworks", "SolidWorks", ":/art/solidworks.png"},
        {8, "fusion", "Fusion", ":/art/fusion.ico"},
        {9, "catia", "CATIA", ":/art/catia.ico"},
        {10, "nx", "Siemens NX", ":/art/nx.png"},
        {2, "blender", "Blender", ":/art/blender.png"},
        {3, "kicad", "KiCad", ":/art/kicad.png"},
        {4, "bambu-studio", "Bambu Studio", ":/art/bambu-studio.png"},
        {5, "lceda", "LCEDA Pro", ":/art/lceda.png"},
        {6, "photoshop", "Photoshop", ":/art/photoshop.png"},
        {7, "premiere", "Premiere Pro", ":/art/premiere.png"},
    };
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    m_strip = new SoftwareStrip(this);
    m_content = new QWidget;
    m_content->setFixedHeight(SoftwareStrip::kButtonSize);
    m_content->setAttribute(Qt::WA_TranslucentBackground, true);
    m_row = new QHBoxLayout(m_content);
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->setSpacing(SoftwareStrip::kSpacing);
    m_strip->setWidget(m_content);
    m_content->setAutoFillBackground(false);
    m_strip->viewport()->installEventFilter(m_strip);
    m_content->installEventFilter(m_strip);
    const int visibleSlots = kMaxPinned + 1;
    const int stride = SoftwareStrip::kButtonSize + SoftwareStrip::kSpacing;
    m_strip->setMinimumWidth(3 * stride);
    m_strip->setMaximumWidth(visibleSlots * stride + SoftwareStrip::kButtonSize / 2);
    m_strip->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    outer->addWidget(m_strip);
    loadPinned();
    rebuild();
}

void SoftwareBar::loadPinned()
{
    QSettings settings;
    if (!settings.contains("home/pinnedProfiles")) {
        m_pinned = defaultPinned();
        return;
    }
    const QStringList saved = settings.value("home/pinnedProfiles").toStringList();
    m_pinned.clear();
    for (const auto& app : m_apps) {
        if (saved.contains(app.key) && m_pinned.size() < kMaxPinned)
            m_pinned.append(app.key);
    }
}

void SoftwareBar::savePinned() const
{
    QSettings().setValue("home/pinnedProfiles", m_pinned);
}

void SoftwareBar::setCurrentProfile(int profile)
{
    m_current = profile;
    updateSelection();
}

HoverButton* SoftwareBar::addTab(const QString& name, const QString& iconPath, int id)
{
    auto* button = new StripButton(m_strip, m_content);
    button->setObjectName("ProfileTab");
    button->setCheckable(true);
    button->setAccessibleName(name);
    button->setToolTip(name);
    button->setIcon(QIcon(iconPath));
    button->installEventFilter(this);
    m_strip->watch(button);
    m_group->addButton(button, id);
    m_row->addWidget(button);
    return button;
}

void SoftwareBar::rebuild()
{
    while (QLayoutItem* item = m_row->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    delete m_group;
    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);

    addTab("通用", ":/art/cube.svg", 0);
    QVector<const AppInfo*> ordered;
    for (const auto& app : m_apps) {
        if (m_pinned.contains(app.key))
            ordered.append(&app);
    }
    for (const auto& app : m_apps) {
        if (!m_pinned.contains(app.key))
            ordered.append(&app);
    }
    for (const AppInfo* app : ordered)
        addTab(app->name, app->icon, app->id);

    m_row->activate();
    m_content->setFixedWidth(m_row->sizeHint().width());
    m_strip->horizontalScrollBar()->setValue(0);

    connect(m_group, &QButtonGroup::idClicked, this, [this](int id) {
        m_current = id;
        updateSelection();
        emit profileSelected(id);
    });
    updateSelection();
}

void SoftwareBar::updateSelection()
{
    if (!m_group)
        return;
    if (QAbstractButton* button = m_group->button(m_current)) {
        button->setChecked(true);
        const int viewportWidth = m_strip->viewport()->width();
        const int margin = qBound(0, (viewportWidth - button->width()) / 2, SoftwareStrip::kFadeLength);
        auto* bar = m_strip->horizontalScrollBar();
        const int left = button->x() - bar->value();
        if (left < margin)
            bar->setValue(button->x() - margin);
        else if (left + button->width() > viewportWidth - margin)
            bar->setValue(button->x() + button->width() + margin - viewportWidth);
        return;
    }
    const bool previous = m_group->exclusive();
    m_group->setExclusive(false);
    for (QAbstractButton* button : m_group->buttons())
        button->setChecked(false);
    m_group->setExclusive(previous);
}

void SoftwareBar::contextMenuEvent(QContextMenuEvent* event)
{
    showPinMenu(event->globalPos());
}

bool SoftwareBar::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::ContextMenu) {
        auto* mouse = static_cast<QContextMenuEvent*>(event);
        showPinMenu(mouse->globalPos());
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void SoftwareBar::showPinMenu(const QPoint& globalPos)
{
    QMenu menu(this);
    for (const auto& app : m_apps) {
        QAction* action = menu.addAction(QIcon(app.icon), app.name);
        action->setCheckable(true);
        const bool pinned = m_pinned.contains(app.key);
        action->setChecked(pinned);
        action->setEnabled(pinned || m_pinned.size() < kMaxPinned);
        connect(action, &QAction::toggled, this, [this, key = app.key](bool checked) {
            if (checked && m_pinned.size() < kMaxPinned) {
                if (!m_pinned.contains(key))
                    m_pinned.append(key);
                savePinned();
                rebuild();
            } else if (!checked) {
                m_pinned.removeAll(key);
                savePinned();
                rebuild();
            }
        });
    }
    menu.addSeparator();
    QAction* manage = menu.addAction("管理固定软件…");
    connect(manage, &QAction::triggered, this, [this] {
        QTimer::singleShot(0, this, [this] { openPinDialog(); });
    });
    menu.exec(globalPos);
    updateSelection();
}

void SoftwareBar::openPinDialog()
{
    QDialog dialog(window());
    dialog.setWindowTitle("主页软件栏");
    dialog.setModal(true);
    dialog.setMinimumWidth(420);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(10);

    auto* header = new QHBoxLayout;
    auto* intro = new QLabel(QStringLiteral("选择显示在软件栏最前面的 %1 个软件，其余依次排在右侧。").arg(kMaxPinned));
    intro->setWordWrap(true);
    auto* count = new QLabel;
    count->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    count->setStyleSheet("font-weight:700;");
    header->addWidget(intro, 1);
    header->addWidget(count, 0, Qt::AlignTop);
    layout->addLayout(header);

    auto boxes = std::make_shared<QVector<QCheckBox*>>();
    const auto updateAvailability = [boxes, count] {
        int selected = 0;
        for (QCheckBox* box : *boxes) {
            if (box->isChecked())
                ++selected;
        }
        count->setText(QStringLiteral("%1 / %2").arg(selected).arg(kMaxPinned));
        for (QCheckBox* box : *boxes)
            box->setEnabled(box->isChecked() || selected < kMaxPinned);
    };
    for (const auto& app : m_apps) {
        auto* box = new QCheckBox(app.name);
        box->setIcon(QIcon(app.icon));
        box->setIconSize(QSize(22, 22));
        box->setChecked(m_pinned.contains(app.key));
        box->setAccessibleName(QStringLiteral("固定 %1").arg(app.name));
        layout->addWidget(box);
        boxes->append(box);
        connect(box, &QCheckBox::toggled, this, [updateAvailability](bool) { updateAvailability(); });
    }
    updateAvailability();

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch(1);
    auto* cancel = new HoverButton("取消");
    cancel->setObjectName("Command");
    auto* save = new HoverButton("保存");
    save->setObjectName("Apply");
    save->setMinimumWidth(96);
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    layout->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(save, &QPushButton::clicked, &dialog, &QDialog::accept);

    if (dialog.exec() != QDialog::Accepted)
        return;
    QStringList selected;
    for (int i = 0; i < boxes->size() && selected.size() < kMaxPinned; ++i) {
        if ((*boxes)[i]->isChecked())
            selected.append(m_apps[i].key);
    }
    m_pinned = selected;
    savePinned();
    rebuild();
}
