#include "hyprland.h"

#include <QEventLoopLocker>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>

#include <algorithm>
#include <memory>

Hyprland::Hyprland(const QString &hyprctl, QObject *parent) : QObject(parent), m_hyprctl(hyprctl) {}

// The app waits for a running apply before it quits (each holds a
// QEventLoopLocker), so what is left here is a question nobody waits for.
Hyprland::~Hyprland() {
    for (QProcess *process : findChildren<QProcess *>()) {
        process->disconnect();
        process->kill();
        process->waitForFinished(1000);
    }
}

void Hyprland::run(const QStringList &arguments,
                   std::function<void(const QString &output, const QString &error)> done) {
    auto *process = new QProcess(this);
    // A change being applied still lands when the window closes right after it.
    auto locker = std::make_shared<QEventLoopLocker>();
    auto finished = std::make_shared<bool>(false);
    auto finish = [process, done, locker, finished](const QString &error) {
        if (*finished)
            return;
        *finished = true;
        const QString output = QString::fromUtf8(process->readAllStandardOutput());
        done(output, error);
        process->deleteLater();
    };
    connect(process, &QProcess::finished, this, [process, finish](int code, QProcess::ExitStatus status) {
        if (status != QProcess::NormalExit || code != 0) {
            const QString err = QString::fromUtf8(process->readAllStandardError()).trimmed();
            const QString out = QString::fromUtf8(process->peek(4096)).trimmed();
            finish(!err.isEmpty() ? err : !out.isEmpty() ? out : QString("exit %1").arg(code));
        } else {
            finish({});
        }
    });
    connect(process, &QProcess::errorOccurred, this, [process, finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(process->errorString());
    });
    // hyprctl answers at once; one that doesn't has lost Hyprland.
    QTimer::singleShot(5000, process, [process] {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    });
    process->start(m_hyprctl, arguments);
}

void Hyprland::listMice() {
    run({"-j", "devices"}, [this](const QString &output, const QString &error) {
        emit miceListed(error.isEmpty() ? mice(output.toUtf8()) : QStringList(), error);
    });
}

void Hyprland::readDefaults() {
    run({"-j", "--batch",
         "getoption input:sensitivity;getoption input:accel_profile;getoption input:scroll_factor;"
         "getoption input:natural_scroll;getoption input:left_handed"},
        [this](const QString &output, const QString &error) {
            emit defaultsRead(error.isEmpty() ? defaults(output.toUtf8()) : MouseSettings());
        });
}

void Hyprland::apply(const QString &loader) {
    if (m_readOnly) {
        emit applied({});
        return;
    }
    if (m_applying) {
        m_pendingApply = loader;
        return;
    }
    m_applying = true;
    // The path is Squeak's own, quoted as a Lua string; nothing read from the
    // hardware goes into the code.
    run({"eval", "dofile(" + Settings::luaQuote(loader) + ")"}, [this](const QString &output, QString error) {
        // hyprctl eval answers "ok", or the Lua error, which it may also exit 0 with.
        if (error.isEmpty() && output.trimmed() != "ok")
            error = output.trimmed();
        m_applying = false;
        emit applied(error);
        if (!m_pendingApply.isEmpty()) {
            const QString next = m_pendingApply;
            m_pendingApply.clear();
            apply(next);
        }
    });
}

QStringList Hyprland::mice(const QByteArray &devicesJson) {
    static const QStringList notMice{"consumer-control", "system-control", "keyboard", "virtual", "(absolute)",
                                     "touchpad",         "trackpad",       "touchscreen", "stylus", "-pen",
                                     "tablet",           "power-button",   "wmi-hotkeys"};
    QStringList names;
    const QJsonArray devices = QJsonDocument::fromJson(devicesJson).object().value("mice").toArray();
    for (const QJsonValue &device : devices) {
        const QString name = device.toObject().value("name").toString();
        if (name.isEmpty() || names.contains(name))
            continue;
        if (std::none_of(notMice.begin(), notMice.end(), [&](const QString &word) { return name.contains(word); }))
            names << name;
    }
    return names;
}

MouseSettings Hyprland::defaults(const QByteArray &batchJson) {
    MouseSettings settings;
    // A batch answers with one JSON object per command, separated by blank lines.
    for (const QByteArray &block : batchJson.split('}')) {
        const QJsonObject option = QJsonDocument::fromJson(block.trimmed() + '}').object();
        const QString name = option.value("option").toString();
        if (name == "input:sensitivity")
            settings.sensitivity = std::clamp(option.value("float").toDouble(), MouseSettings::minSensitivity,
                                              MouseSettings::maxSensitivity);
        else if (name == "input:accel_profile")
            settings.acceleration = option.value("str").toString() != "flat";
        else if (name == "input:scroll_factor")
            settings.scrollFactor = std::clamp(option.value("float").toDouble(1), MouseSettings::minScroll,
                                               MouseSettings::maxScroll);
        else if (name == "input:natural_scroll")
            settings.naturalScroll = option.value("bool").toBool();
        else if (name == "input:left_handed")
            settings.leftHanded = option.value("bool").toBool();
    }
    return settings;
}
