#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QButtonGroup;
class QContextMenuEvent;
class QHBoxLayout;
class HoverButton;
class SoftwareStrip;

class SoftwareBar final : public QWidget
{
    Q_OBJECT

public:
    explicit SoftwareBar(QWidget* parent = nullptr);
    void setCurrentProfile(int profile);

signals:
    void profileSelected(int profile);

protected:
    void contextMenuEvent(QContextMenuEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct AppInfo
    {
        int id;
        QString key;
        QString name;
        QString icon;
    };

    static constexpr int kMaxPinned = 6;
    QVector<AppInfo> m_apps;
    QStringList m_pinned;
    SoftwareStrip* m_strip = nullptr;
    QWidget* m_content = nullptr;
    QHBoxLayout* m_row = nullptr;
    QButtonGroup* m_group = nullptr;
    int m_current = 0;

    void loadPinned();
    void savePinned() const;
    HoverButton* addTab(const QString& name, const QString& iconPath, int id);
    void rebuild();
    void updateSelection();
    void showPinMenu(const QPoint& globalPos);
    void openPinDialog();
};
