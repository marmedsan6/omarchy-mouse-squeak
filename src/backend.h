#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <functional>

#include "mousesettings.h"

class BatterySource;
class Hyprland;

// The mouse being set up: which mice there are, the chosen one's battery and
// settings. Every change is saved at once and applied to Hyprland live.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY miceChanged)
    Q_PROPERTY(QStringList mice READ mouseNames NOTIFY miceChanged)
    Q_PROPERTY(int mouseIndex READ mouseIndex WRITE setMouseIndex NOTIFY mouseChanged)
    Q_PROPERTY(QString mouseName READ mouseName NOTIFY mouseChanged)

    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY batteryChanged)
    Q_PROPERTY(bool charging READ charging NOTIFY batteryChanged)
    Q_PROPERTY(bool fullyCharged READ fullyCharged NOTIFY batteryChanged)

    Q_PROPERTY(double sensitivity READ sensitivity WRITE setSensitivity NOTIFY settingsChanged)
    Q_PROPERTY(bool acceleration READ acceleration WRITE setAcceleration NOTIFY settingsChanged)
    Q_PROPERTY(double scrollFactor READ scrollFactor WRITE setScrollFactor NOTIFY settingsChanged)
    Q_PROPERTY(bool naturalScroll READ naturalScroll WRITE setNaturalScroll NOTIFY settingsChanged)
    Q_PROPERTY(bool leftHanded READ leftHanded WRITE setLeftHanded NOTIFY settingsChanged)
    Q_PROPERTY(QString thumbWheelLeft READ thumbWheelLeft WRITE setThumbWheelLeft NOTIFY settingsChanged)
    Q_PROPERTY(QString thumbWheelRight READ thumbWheelRight WRITE setThumbWheelRight NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap buttonActions READ buttonActions NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap buttonCommands READ buttonCommands NOTIFY settingsChanged)
    Q_PROPERTY(bool isDefault READ isDefault NOTIFY settingsChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)

    Q_PROPERTY(bool persistent READ persistent NOTIFY persistentChanged)
    Q_PROPERTY(bool canPersist READ canPersist NOTIFY persistentChanged)
    Q_PROPERTY(QString hyprlandLua READ hyprlandLua CONSTANT)
    // What went wrong last, as a kind the window words in the user's language
    // (hyprland, apply, save, hook) and the detail it came with.
    Q_PROPERTY(QString errorKind READ errorKind NOTIFY errorChanged)
    Q_PROPERTY(QString errorDetail READ errorDetail NOTIFY errorChanged)

public:
    struct Paths {
        QString data;        // The settings, as data.
        QString loader;      // hypr/squeak.lua, which applies them.
        QString hyprlandLua; // The user's hyprland.lua, which the hook goes in.
        QString sysfsInput;  // /sys/class/input, for the mice's own names.
        static Paths standard();
    };

    Backend(const Paths &paths, Hyprland *hyprland, BatterySource *batteries, QObject *parent = nullptr);

    bool ready() const { return m_ready; }
    QStringList mouseNames() const;
    int mouseIndex() const { return m_index; }
    void setMouseIndex(int index);
    QString mouseName() const;
    QString currentDevice() const { return m_index >= 0 ? m_mice.value(m_index) : QString(); }

    int batteryPercent() const { return m_battery; }
    bool charging() const { return m_charging; }
    bool fullyCharged() const { return m_full; }

    double sensitivity() const { return current().sensitivity; }
    void setSensitivity(double value);
    bool acceleration() const { return current().acceleration; }
    void setAcceleration(bool on);
    double scrollFactor() const { return current().scrollFactor; }
    void setScrollFactor(double value);
    bool naturalScroll() const { return current().naturalScroll; }
    void setNaturalScroll(bool on);
    bool leftHanded() const { return current().leftHanded; }
    void setLeftHanded(bool on);
    QString thumbWheelLeft() const { return current().thumbWheelLeft; }
    void setThumbWheelLeft(const QString &action);
    QString thumbWheelRight() const { return current().thumbWheelRight; }
    void setThumbWheelRight(const QString &action);
    QVariantMap buttonActions() const;
    QVariantMap buttonCommands() const;
    bool isDefault() const { return current() == m_defaults; }

    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }

    bool persistent() const { return m_persistent; }
    bool canPersist() const { return m_canPersist; }
    QString hyprlandLua() const { return m_paths.hyprlandLua; }
    QString errorKind() const { return m_errorKind; }
    QString errorDetail() const { return m_errorDetail; }

    // The name to show for a Hyprland device: the one the hardware gives,
    // found by turning it into Hyprland's form, or the device name in words.
    static QString displayName(const QString &device, const QStringList &hardwareNames);
    // The input devices' own names, from sysfs.
    static QStringList hardwareNames(const QString &sysfsInput);
    // Whether UPower's model name is this Hyprland device.
    static bool batteryMatches(const QString &device, const QString &model);

    Q_INVOKABLE void setButtonAction(const QString &button, const QString &action);
    Q_INVOKABLE void setButtonCommand(const QString &button, const QString &command);
    Q_INVOKABLE void nudgeSensitivity(int steps);
    Q_INVOKABLE void nudgeScroll(int steps);
    Q_INVOKABLE void nextMouse();
    Q_INVOKABLE void reset();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void keepAfterRestart();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void dismissError();

signals:
    void miceChanged();
    void mouseChanged();
    void batteryChanged();
    void settingsChanged();
    void historyChanged();
    void persistentChanged();
    void errorChanged();

private:
    struct Step {
        QString device;
        MouseSettings before, after;
    };

    MouseSettings current() const;
    // Changes the current mouse's settings: remembered for undo (a run of
    // changes to one setting is one step), saved, and applied.
    void change(const QString &what, const std::function<void(MouseSettings &)> &edit);
    void store(const QString &device, const MouseSettings &settings);
    void updateBattery();
    void setError(const QString &kind, const QString &detail);
    void chooseMouse(const QStringList &mice);

    Paths m_paths;
    Hyprland *m_hyprland;
    BatterySource *m_batteries;

    bool m_ready = false;
    QStringList m_mice;
    QStringList m_hardwareNames;
    int m_index = -1;
    // Once the user picks a mouse, Squeak stops choosing one for them.
    bool m_userChoseMouse = false;
    QMap<QString, MouseSettings> m_settings;
    MouseSettings m_defaults;

    int m_battery = -1;
    bool m_charging = false;
    bool m_full = false;

    QList<Step> m_undo, m_redo;
    QString m_lastChange;
    QElapsedTimer m_lastChangeTime;

    bool m_persistent = false;
    bool m_canPersist = false;
    QString m_errorKind, m_errorDetail;
    QTimer m_applyLater;
};
