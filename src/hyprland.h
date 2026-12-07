#pragma once

#include <QObject>
#include <QStringList>

#include <functional>

#include "mousesettings.h"

// Talks to Hyprland through hyprctl, always asynchronously: which mice it
// sees, its global input settings (what a mouse starts from), and running
// Squeak's loader so a change takes effect at once.
class Hyprland : public QObject {
    Q_OBJECT

public:
    // Tests pass a fake hyprctl.
    explicit Hyprland(const QString &hyprctl = "hyprctl", QObject *parent = nullptr);
    ~Hyprland() override;

    void listMice();
    void readDefaults();
    // Runs the loader at this path in Hyprland. A call while one is running
    // runs once more after it, so the last change always lands.
    void apply(const QString &loader);
    // Reads from Hyprland but changes nothing, for `omarchy agent look`.
    void setReadOnly(bool readOnly) { m_readOnly = readOnly; }

    // Of Hyprland's pointer devices, the ones that are mice: not keyboards'
    // media keys, touchpads, tablets or virtual devices.
    static QStringList mice(const QByteArray &devicesJson);
    // Hyprland's global input settings, from `hyprctl -j --batch getoption …`.
    static MouseSettings defaults(const QByteArray &batchJson);

signals:
    void miceListed(const QStringList &names, const QString &error);
    void defaultsRead(const MouseSettings &settings);
    void applied(const QString &error);

private:
    void run(const QStringList &arguments, std::function<void(const QString &output, const QString &error)> done);

    QString m_hyprctl;
    bool m_readOnly = false;
    bool m_applying = false;
    QString m_pendingApply;
};
