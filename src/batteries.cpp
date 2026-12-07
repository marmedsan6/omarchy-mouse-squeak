#include "batteries.h"

#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QVariantMap>

namespace {

const QString service = "org.freedesktop.UPower";
const QString upowerPath = "/org/freedesktop/UPower";
const QString deviceInterface = "org.freedesktop.UPower.Device";
const QString propertiesInterface = "org.freedesktop.DBus.Properties";

// UPower's device types and states.
constexpr uint mouseType = 5;
constexpr uint charging = 1, fullyCharged = 4;

} // namespace

UPowerBatteries::UPowerBatteries(QObject *parent) : BatterySource(parent) {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
        return;
    bus.connect(service, upowerPath, service, "DeviceAdded", this, SLOT(deviceAdded(QDBusMessage)));
    bus.connect(service, upowerPath, service, "DeviceRemoved", this, SLOT(deviceRemoved(QDBusMessage)));

    auto call = QDBusMessage::createMethodCall(service, upowerPath, service, "EnumerateDevices");
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QList<QDBusObjectPath>> reply = *w;
        if (reply.isValid())
            for (const QDBusObjectPath &path : reply.value())
                watch(path.path());
        w->deleteLater();
    });
}

void UPowerBatteries::watch(const QString &path) {
    if (!m_watched.contains(path)) {
        m_watched << path;
        QDBusConnection::systemBus().connect(service, path, propertiesInterface, "PropertiesChanged", this,
                                             SLOT(propertiesChanged(QDBusMessage)));
    }
    fetch(path);
}

void UPowerBatteries::fetch(const QString &path) {
    auto call = QDBusMessage::createMethodCall(service, path, propertiesInterface, "GetAll");
    call << deviceInterface;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, path](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QVariantMap> reply = *w;
        w->deleteLater();
        if (!reply.isValid())
            return;
        const QVariantMap p = reply.value();
        const bool wasKnown = m_batteries.contains(path);
        if (p.value("Type").toUInt() != mouseType || !p.value("IsPresent", true).toBool()) {
            if (m_batteries.remove(path) && wasKnown)
                emit changed();
            return;
        }
        Battery battery;
        battery.model = p.value("Model").toString();
        battery.percent = qRound(p.value("Percentage").toDouble());
        const uint state = p.value("State").toUInt();
        battery.charging = state == charging;
        battery.full = state == fullyCharged;
        const Battery old = m_batteries.value(path);
        m_batteries.insert(path, battery);
        if (!wasKnown || old.percent != battery.percent || old.charging != battery.charging
            || old.full != battery.full || old.model != battery.model)
            emit changed();
    });
}

void UPowerBatteries::deviceAdded(const QDBusMessage &message) {
    if (!message.arguments().isEmpty())
        watch(message.arguments().constFirst().value<QDBusObjectPath>().path());
}

void UPowerBatteries::deviceRemoved(const QDBusMessage &message) {
    if (message.arguments().isEmpty())
        return;
    const QString path = message.arguments().constFirst().value<QDBusObjectPath>().path();
    m_watched.removeAll(path);
    QDBusConnection::systemBus().disconnect(service, path, propertiesInterface, "PropertiesChanged", this,
                                            SLOT(propertiesChanged(QDBusMessage)));
    if (m_batteries.remove(path))
        emit changed();
}

void UPowerBatteries::propertiesChanged(const QDBusMessage &message) {
    if (!message.arguments().isEmpty() && message.arguments().constFirst().toString() == deviceInterface)
        fetch(message.path());
}
