#pragma once

#include <QDBusMessage>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

// A wireless mouse's battery as UPower reports it.
struct Battery {
    QString model;
    int percent = -1;
    bool charging = false;
    bool full = false;
};

// The mice batteries the system knows of, and a signal whenever one changes.
// Tests give the Backend a fake.
class BatterySource : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    virtual QList<Battery> batteries() const = 0;

signals:
    void changed();
};

// UPower on the system bus: its mouse devices, followed through their
// PropertiesChanged signals and UPower's DeviceAdded and DeviceRemoved, never
// polled.
class UPowerBatteries : public BatterySource {
    Q_OBJECT

public:
    explicit UPowerBatteries(QObject *parent = nullptr);
    QList<Battery> batteries() const override { return m_batteries.values(); }

private slots:
    void deviceAdded(const QDBusMessage &message);
    void deviceRemoved(const QDBusMessage &message);
    void propertiesChanged(const QDBusMessage &message);

private:
    void watch(const QString &path);
    void fetch(const QString &path);

    QHash<QString, Battery> m_batteries;
    QStringList m_watched;
};
