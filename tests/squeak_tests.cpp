#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

#include "backend.h"
#include "batteries.h"
#include "cli.h"
#include "hyprland.h"
#include "mousesettings.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QByteArray readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Hyprland's pointer devices as `hyprctl -j devices` lists them on a desk
// with a wireless mouse, a keyboard's media keys and a virtual mouse.
const QByteArray devicesJson = R"({"mice": [
    {"address": "0x1", "name": "libvirtualhid-mouse", "defaultSpeed": 0.0, "scrollFactor": -1.0},
    {"address": "0x2", "name": "by-tech-r83-mouse", "defaultSpeed": 0.0, "scrollFactor": -1.0},
    {"address": "0x3", "name": "by-tech-r83-consumer-control-1", "defaultSpeed": 0.0, "scrollFactor": -1.0},
    {"address": "0x4", "name": "elan-touchpad", "defaultSpeed": 0.0, "scrollFactor": -1.0},
    {"address": "0x5", "name": "logitech-mx-master-3s", "defaultSpeed": 0.0, "scrollFactor": -1.0}
], "keyboards": []})";

// What `hyprctl -j --batch getoption …` answers: one object per option.
const QByteArray defaultsJson = "{\"option\": \"input:sensitivity\", \"float\": 0.250000, \"set\": true }\n\n\n"
                                "{\"option\": \"input:accel_profile\", \"str\": \"[[EMPTY]]\", \"set\": false }\n\n\n"
                                "{\"option\": \"input:scroll_factor\", \"float\": 1.500000, \"set\": true }\n\n\n"
                                "{\"option\": \"input:natural_scroll\", \"bool\": false, \"set\": false }\n\n\n"
                                "{\"option\": \"input:left_handed\", \"bool\": false, \"set\": false }\n";

// A hyprctl that answers devices and getoption from files beside it, takes
// every eval, and logs each call's arguments, one call a line.
QString fakeHyprland(const QString &directory) {
    write(directory + "/devices.json", devicesJson);
    write(directory + "/defaults.json", defaultsJson);
    const QByteArray dir = directory.toUtf8();
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\n"
                   "printf '%s\\n' \"$*\" >> '" + dir + "/calls'\n"
                   "case \"$1 $2\" in\n"
                   "  '-j devices') cat '" + dir + "/devices.json' ;;\n"
                   "  '-j --batch') cat '" + dir + "/defaults.json' ;;\n"
                   "  eval*) if [[ -f '" + dir + "/eval-error' ]]; then cat '" + dir + "/eval-error'; exit 7; fi; echo ok ;;\n"
                   "esac\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QStringList calls(const QString &directory, const QString &startingWith) {
    QStringList found;
    for (const QString &line : QString::fromUtf8(readAll(directory + "/calls")).split('\n', Qt::SkipEmptyParts))
        if (line.startsWith(startingWith))
            found << line;
    return found;
}

// /sys/class/input with the mice's hardware names.
void fakeSysfs(const QString &directory) {
    const QStringList names{"Logitech MX Master 3S", "BY Tech R83 Mouse", "ELAN Touchpad"};
    for (int i = 0; i < names.size(); ++i) {
        QDir(directory).mkpath(QString("input%1").arg(i));
        write(QString("%1/input%2/name").arg(directory).arg(i), names[i].toUtf8() + "\n");
    }
}

class FakeBatteries : public BatterySource {
public:
    QList<Battery> list;
    QList<Battery> batteries() const override { return list; }
    void set(const QList<Battery> &batteries) {
        list = batteries;
        emit changed();
    }
};

// A Backend on temp files, a fake Hyprland and a fake UPower.
struct Rig {
    QTemporaryDir dir;
    Backend::Paths paths;
    Hyprland hyprland;
    FakeBatteries batteries;
    std::unique_ptr<Backend> backend;

    explicit Rig(bool withHyprlandLua = true, bool batteryKnown = true) : hyprland(fakeHyprland(dir.path())) {
        fakeSysfs(dir.filePath("sys"));
        paths = {dir.filePath("state/squeak/mouse-settings"), dir.filePath("hypr/squeak.lua"),
                 dir.filePath("hypr/hyprland.lua"), dir.filePath("sys")};
        QDir(dir.path()).mkpath("hypr");
        if (withHyprlandLua)
            write(paths.hyprlandLua, "require(\"hypr.input\")\n");
        if (batteryKnown)
            batteries.list = {{"MX Master 3S", 80, false, false}};
        backend = std::make_unique<Backend>(paths, &hyprland, &batteries);
    }
};

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class SqueakTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        // With no Omarchy language picked, Squeak follows the locale; the
        // tests read English whatever the machine runs.
        qunsetenv("LC_ALL");
        qunsetenv("LC_MESSAGES");
        qputenv("LANG", "C.UTF-8");
    }

    void settingsSurviveARoundTrip() {
        QTemporaryDir dir;
        MouseSettings mx;
        mx.sensitivity = -0.35;
        mx.acceleration = false;
        mx.scrollFactor = 2.5;
        mx.naturalScroll = true;
        mx.buttons["back"] = {"workspace_previous", {}};
        mx.buttons["forward"] = {"command", "notify-send 'one\ntwo'"};
        mx.buttons["extra"] = {"screenshot", {}};
        mx.thumbWheel = "volume";
        QMap<QString, MouseSettings> mice{{"logitech-mx-master-3s", mx}, {"bad\tname", MouseSettings()}};
        QString error;
        const QString path = dir.filePath("deep/folder/mouse-settings");
        QVERIFY2(Settings::write(path, mice, &error), qPrintable(error));

        const auto read = Settings::read(path);
        QCOMPARE(read.keys(), QStringList{"logitech-mx-master-3s"});
        MouseSettings expected = mx;
        // A command is one line: a line break in it becomes a space.
        expected.buttons["forward"].command = "notify-send 'one two'";
        QVERIFY(read.value("logitech-mx-master-3s") == expected);
    }

    void settingsSkipWhatTheyDontUnderstand() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("s"), "# comment\n"
                                         "m\tsensitivity\t7\n"
                                         "m\tscroll_factor\tfast\n"
                                         "m\tbutton.back\trm -rf\n"
                                         "m\tbutton.side\tscreenshot\n"
                                         "m\tbutton.middle\tscreenshot\n"
                                         "m\tleft_handed\ttrue\n"
                                         "m\tthumb_wheel\tlaunch_rockets\n"
                                         "not a setting\n"));
        const MouseSettings m = Settings::read(dir.filePath("s")).value("m");
        QCOMPARE(m.sensitivity, 1.0);
        QCOMPARE(m.scrollFactor, 1.0);
        QCOMPARE(m.buttons.value("back").action, QString("default"));
        QCOMPARE(m.buttons.value("middle").action, QString("screenshot"));
        QVERIFY(m.leftHanded);
        QCOMPARE(m.thumbWheel, QString("default"));
        QVERIFY(!Settings::read(dir.filePath("s")).contains("# comment"));
        QVERIFY(Settings::read(dir.filePath("missing")).isEmpty());
    }

    void luaQuoteKeepsTheTextAndNothingElse() {
        QCOMPARE(Settings::luaQuote("/home/me/a"), QString("\"/home/me/a\""));
        QCOMPARE(Settings::luaQuote("a\"b\\c"), QString("\"a\\\"b\\\\c\""));
        QCOMPARE(Settings::luaQuote("x\ny"), QString("\"x\\010y\""));
        QCOMPARE(Settings::luaQuote(QString::fromUtf8("rat\xc3\xb3n")), QString::fromUtf8("\"rat\xc3\xb3n\""));
    }

    void loaderKnowsEveryAction() {
        const QString lua = Settings::loaderLua("/state/squeak/mouse-settings");
        QVERIFY(lua.contains("local path = \"/state/squeak/mouse-settings\"\n"));
        for (const QString &id : MouseSettings::actionIds())
            if (id != "default" && id != "command")
                QVERIFY2(lua.contains("  " + id + " = function()"), qPrintable(id));
        for (const QString &id : MouseSettings::thumbWheelIds())
            if (id != "default")
                QVERIFY2(lua.contains("  " + id + " = function()"), qPrintable(id));
        QVERIFY(lua.contains("extra = \"mouse:277\""));
        QVERIFY(lua.contains("hl.bind(\"mouse_left\"") && lua.contains("hl.bind(\"mouse_right\""));
        // The data is read with a pattern, never loaded as code.
        QVERIFY(!lua.contains("load(") && !lua.contains("loadstring"));
        QVERIFY(lua.contains("hl.unbind(key)"));
    }

    void loaderIsWrittenOnlyWhenItChanges() {
        QTemporaryDir dir;
        QString error;
        const QString path = dir.filePath("hypr/squeak.lua");
        QVERIFY2(Settings::writeLoader(path, "/a", &error), qPrintable(error));
        const QDateTime written = QFileInfo(path).lastModified();
        QTest::qWait(20);
        QVERIFY(Settings::writeLoader(path, "/a", &error));
        QCOMPARE(QFileInfo(path).lastModified(), written);
        QVERIFY(Settings::writeLoader(path, "/b", &error));
        QVERIFY(readAll(path).contains("\"/b\""));
    }

    void hookIsAddedOnceAndKeepsTheRest() {
        QTemporaryDir dir;
        const QString lua = dir.filePath("hyprland.lua");
        QVERIFY(write(lua, "require(\"hypr.input\")"));
        QVERIFY(!Settings::hooked(lua));
        QString error;
        QVERIFY2(Settings::hook(lua, &error), qPrintable(error));
        QVERIFY(Settings::hooked(lua));
        QVERIFY(Settings::hook(lua, &error));
        const QByteArray contents = readAll(lua);
        QVERIFY(contents.startsWith("require(\"hypr.input\")\n\n-- Mouse settings from Squeak"));
        QCOMPARE(contents.count("hypr.squeak"), 1);
        QVERIFY(!Settings::hook(dir.filePath("missing.lua"), &error));
        QVERIFY(!QFile::exists(dir.filePath("missing.lua")));
    }

    void hyprlandKeepsOnlyMice() {
        QCOMPARE(Hyprland::mice(devicesJson), (QStringList{"by-tech-r83-mouse", "logitech-mx-master-3s"}));
        QVERIFY(Hyprland::mice("not json").isEmpty());
    }

    void hyprlandReadsItsGlobalSettings() {
        const MouseSettings defaults = Hyprland::defaults(defaultsJson);
        QCOMPARE(defaults.sensitivity, 0.25);
        QVERIFY(defaults.acceleration);
        QCOMPARE(defaults.scrollFactor, 1.5);
        QVERIFY(!defaults.naturalScroll);
    }

    void hyprlandRunsTheLoaderAndReportsItsError() {
        QTemporaryDir dir;
        Hyprland hyprland(fakeHyprland(dir.path()));
        QSignalSpy applied(&hyprland, &Hyprland::applied);
        hyprland.apply("/x/squeak \"one\".lua");
        QTRY_COMPARE(applied.count(), 1);
        QCOMPARE(applied.at(0).at(0).toString(), QString());
        QCOMPARE(calls(dir.path(), "eval"), QStringList{"eval dofile(\"/x/squeak \\\"one\\\".lua\")"});

        QVERIFY(write(dir.filePath("eval-error"), "error: [string]:1: boom\n"));
        hyprland.apply("/x/squeak.lua");
        QTRY_COMPARE(applied.count(), 2);
        QCOMPARE(applied.at(1).at(0).toString(), QString("error: [string]:1: boom"));
    }

    void hyprlandLandsTheLastOfManyApplies() {
        QTemporaryDir dir;
        Hyprland hyprland(fakeHyprland(dir.path()));
        QSignalSpy applied(&hyprland, &Hyprland::applied);
        hyprland.apply("/one");
        hyprland.apply("/two");
        hyprland.apply("/three");
        QTRY_COMPARE(applied.count(), 2);
        QCOMPARE(calls(dir.path(), "eval"), (QStringList{"eval dofile(\"/one\")", "eval dofile(\"/three\")"}));
    }

    void hyprlandThatIsMissingSaysSo() {
        QTemporaryDir dir;
        Hyprland hyprland(dir.filePath("no-hyprctl"));
        QSignalSpy listed(&hyprland, &Hyprland::miceListed);
        hyprland.listMice();
        QTRY_COMPARE(listed.count(), 1);
        QVERIFY(listed.at(0).at(0).toStringList().isEmpty());
        QVERIFY(!listed.at(0).at(1).toString().isEmpty());
    }

    void backendPicksTheMouseWithABattery() {
        Rig rig;
        Backend &backend = *rig.backend;
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.mouseNames(), (QStringList{"BY Tech R83 Mouse", "Logitech MX Master 3S"}));
        QCOMPARE(backend.currentDevice(), QString("logitech-mx-master-3s"));
        QCOMPARE(backend.mouseName(), QString("Logitech MX Master 3S"));
        QCOMPARE(backend.batteryPercent(), 80);
        // A mouse starts from Hyprland's own settings.
        QTRY_COMPARE(backend.sensitivity(), 0.25);
        QVERIFY(backend.isDefault());

        rig.batteries.set({{"MX Master 3S", 79, true, false}});
        QCOMPARE(backend.batteryPercent(), 79);
        QVERIFY(backend.charging());

        backend.nextMouse();
        QCOMPARE(backend.mouseName(), QString("BY Tech R83 Mouse"));
        QCOMPARE(backend.batteryPercent(), -1);
    }

    void backendMovesToTheMouseWithABatteryWhenUPowerAnswersLate() {
        // Hyprland often answers before UPower: the first mouse is shown
        // until the battery arrives, and then the mouse that has it.
        Rig rig(true, false);
        Backend &backend = *rig.backend;
        QTRY_VERIFY(backend.ready());
        QCOMPARE(backend.currentDevice(), QString("by-tech-r83-mouse"));
        rig.batteries.set({{"MX Master 3S", 80, false, false}});
        QCOMPARE(backend.currentDevice(), QString("logitech-mx-master-3s"));
        QCOMPARE(backend.batteryPercent(), 80);

        // A mouse the user picked stays picked, whatever UPower says later.
        backend.nextMouse();
        QCOMPARE(backend.currentDevice(), QString("by-tech-r83-mouse"));
        rig.batteries.set({{"MX Master 3S", 79, false, false}});
        QCOMPARE(backend.currentDevice(), QString("by-tech-r83-mouse"));
        backend.refresh();
        QTest::qWait(300);
        QCOMPARE(backend.currentDevice(), QString("by-tech-r83-mouse"));
    }

    void backendNamesADeviceWithoutHardwareName() {
        QCOMPARE(Backend::displayName("acme-travel-mouse", {}), QString("Acme Travel Mouse"));
        QVERIFY(Backend::batteryMatches("logitech-mx-master-3s", "MX Master 3S"));
        QVERIFY(!Backend::batteryMatches("logitech-mx-master-3s", ""));
        QVERIFY(!Backend::batteryMatches("by-tech-r83-mouse", "MX Master 3S"));
    }

    void backendSavesAndAppliesEachChange() {
        Rig rig;
        Backend &backend = *rig.backend;
        QTRY_VERIFY(backend.ready());
        QTRY_COMPARE(backend.sensitivity(), 0.25);
        // Writing the loader needs no Hyprland; it is there from the start.
        QVERIFY(readAll(rig.paths.loader).contains(Settings::luaQuote(rig.paths.data).toUtf8()));

        backend.setSensitivity(0.5);
        backend.setSensitivity(0.6);
        backend.setButtonAction("back", "workspace_previous");
        backend.setButtonAction("back", "format_disk");
        backend.setButtonAction("side", "screenshot");
        backend.setButtonAction("extra", "omarchy_menu");
        backend.setThumbWheel("workspaces");
        backend.setThumbWheel("launch_rockets");
        const MouseSettings saved = Settings::read(rig.paths.data).value("logitech-mx-master-3s");
        QCOMPARE(saved.sensitivity, 0.6);
        QCOMPARE(saved.buttons.value("back").action, QString("workspace_previous"));
        QCOMPARE(backend.buttonActions().value("back").toString(), QString("workspace_previous"));
        QCOMPARE(saved.buttons.value("extra").action, QString("omarchy_menu"));
        QCOMPARE(saved.thumbWheel, QString("workspaces"));
        QCOMPARE(backend.thumbWheel(), QString("workspaces"));

        // Changes in a row reach Hyprland as one apply of the loader.
        const QString apply = "eval dofile(" + Settings::luaQuote(rig.paths.loader) + ")";
        QTRY_COMPARE(calls(rig.dir.path(), "eval"), QStringList{apply});
        QCOMPARE(backend.errorKind(), QString());

        QVERIFY(write(rig.dir.filePath("eval-error"), "error: no hl\n"));
        backend.setLeftHanded(true);
        QTRY_COMPARE(backend.errorKind(), QString("apply"));
        QCOMPARE(backend.errorDetail(), QString("error: no hl"));
    }

    void backendUndoesARunOfNudgesInOneStep() {
        Rig rig;
        Backend &backend = *rig.backend;
        QTRY_VERIFY(backend.ready());
        QTRY_COMPARE(backend.sensitivity(), 0.25);
        QVERIFY(!backend.canUndo());

        backend.nudgeSensitivity(1);
        backend.nudgeSensitivity(1);
        backend.nudgeSensitivity(1);
        QCOMPARE(backend.sensitivity(), 0.4);
        backend.setNaturalScroll(true);
        backend.nudgeSensitivity(-1);

        backend.undo();
        QCOMPARE(backend.sensitivity(), 0.4);
        backend.undo();
        QVERIFY(!backend.naturalScroll());
        backend.undo();
        QCOMPARE(backend.sensitivity(), 0.25);
        QVERIFY(!backend.canUndo());
        QCOMPARE(Settings::read(rig.paths.data).value("logitech-mx-master-3s").sensitivity, 0.25);

        backend.redo();
        QCOMPARE(backend.sensitivity(), 0.4);
        QVERIFY(backend.canRedo());

        backend.nudgeScroll(100);
        QCOMPARE(backend.scrollFactor(), MouseSettings::maxScroll);
        QVERIFY(!backend.canRedo());
        backend.reset();
        QVERIFY(backend.isDefault());
        backend.undo();
        QCOMPARE(backend.scrollFactor(), MouseSettings::maxScroll);
    }

    void backendKeepsSettingsAfterARestartOnlyWhenAsked() {
        Rig rig;
        Backend &backend = *rig.backend;
        QVERIFY(backend.canPersist());
        QVERIFY(!backend.persistent());
        backend.setSensitivity(0.1);
        QVERIFY(!Settings::hooked(rig.paths.hyprlandLua));
        backend.keepAfterRestart();
        QVERIFY(backend.persistent());
        QVERIFY(Settings::hooked(rig.paths.hyprlandLua));

        Rig bare(false);
        QVERIFY(!bare.backend->canPersist());
        bare.backend->keepAfterRestart();
        QCOMPARE(bare.backend->errorKind(), QString("hook"));
        QVERIFY(!QFile::exists(bare.paths.hyprlandLua));
    }

    void cliReportsEveryMouseWithItsSettings() {
        QTemporaryDir dir;
        const QString hyprctl = fakeHyprland(dir.path());
        fakeSysfs(dir.filePath("sys"));
        const Backend::Paths paths{dir.filePath("mouse-settings"), dir.filePath("squeak.lua"),
                                   dir.filePath("hyprland.lua"), dir.filePath("sys")};
        MouseSettings mx;
        mx.leftHanded = true;
        mx.buttons["back"].action = "screenshot";
        QString error;
        QVERIFY(Settings::write(paths.data, {{"logitech-mx-master-3s", mx}}, &error));

        const QJsonObject status = Cli::status(paths, hyprctl);
        QCOMPARE(status.value("error").toString(), QString());
        const QJsonArray mice = status.value("mice").toArray();
        QCOMPARE(mice.size(), 2);
        const QJsonObject r83 = mice[0].toObject(), master = mice[1].toObject();
        QCOMPARE(r83.value("device").toString(), QString("by-tech-r83-mouse"));
        QCOMPARE(r83.value("saved").toBool(), false);
        // A mouse never set up shows Hyprland's own settings.
        QCOMPARE(r83.value("settings").toObject().value("sensitivity").toDouble(), 0.25);
        QCOMPARE(master.value("name").toString(), QString("Logitech MX Master 3S"));
        QCOMPARE(master.value("settings").toObject().value("leftHanded").toBool(), true);
        QCOMPARE(master.value("settings").toObject().value("buttons").toObject().value("back").toString(),
                 QString("screenshot"));
        // Asking changes nothing.
        QVERIFY(!QFile::exists(paths.loader));
        QVERIFY(calls(dir.path(), "eval").isEmpty());
    }

    void cliSavesAndAppliesOneSetting() {
        QTemporaryDir dir;
        const QString hyprctl = fakeHyprland(dir.path());
        const Backend::Paths paths{dir.filePath("state/mouse-settings"), dir.filePath("hypr/squeak.lua"),
                                   dir.filePath("hypr/hyprland.lua"), dir.filePath("sys")};
        int code = -1;
        // A first change starts the mouse from Hyprland's settings.
        QCOMPARE(Cli::set(paths, hyprctl, "logitech-mx-master-3s", "natural_scroll", "true", &code), QString());
        QCOMPARE(code, 0);
        MouseSettings saved = Settings::read(paths.data).value("logitech-mx-master-3s");
        QVERIFY(saved.naturalScroll);
        QCOMPARE(saved.sensitivity, 0.25);
        QVERIFY(readAll(paths.loader).contains(Settings::luaQuote(paths.data).toUtf8()));
        QCOMPARE(calls(dir.path(), "eval"), QStringList{"eval dofile(" + Settings::luaQuote(paths.loader) + ")"});

        QCOMPARE(Cli::set(paths, hyprctl, "logitech-mx-master-3s", "sensitivity", "7", &code), QString());
        QCOMPARE(Settings::read(paths.data).value("logitech-mx-master-3s").sensitivity, 1.0);
        QCOMPARE(Cli::set(paths, hyprctl, "logitech-mx-master-3s", "button.extra", "play_pause", &code), QString());
        QCOMPARE(Settings::read(paths.data).value("logitech-mx-master-3s").buttons.value("extra").action,
                 QString("play_pause"));

        // Bad requests change nothing.
        const QByteArray before = readAll(paths.data);
        for (const QStringList &bad : QList<QStringList>{{"logitech-mx-master-3s", "button.back", "command"},
                                                         {"logitech-mx-master-3s", "button.side", "screenshot"},
                                                         {"logitech-mx-master-3s", "sensitivity", "nan"},
                                                         {"logitech-mx-master-3s", "left_handed", "yes"},
                                                         {"logitech-mx-master-3s", "thumb_wheel", "rockets"},
                                                         {"logitech-mx-master-3s", "format", "disk"},
                                                         {"evil\tname", "left_handed", "true"},
                                                         {"evil\nname", "left_handed", "true"},
                                                         {"", "left_handed", "true"}}) {
            QVERIFY2(!Cli::set(paths, hyprctl, bad[0], bad[1], bad[2], &code).isEmpty(), qPrintable(bad.join(' ')));
            QCOMPARE(code, 2);
        }
        QCOMPARE(readAll(paths.data), before);

        // Hyprland's error comes back.
        QVERIFY(write(dir.filePath("eval-error"), "error: no hl\n"));
        QCOMPARE(Cli::set(paths, hyprctl, "logitech-mx-master-3s", "left_handed", "true", &code), QString("error: no hl"));
        QCOMPARE(code, 1);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "not a code\n"));
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheSystemLocaleUntilALanguageIsPicked() {
        QCOMPARE(Translator::languageFromLocale("", "", "es_ES.UTF-8"), QString("es-ES"));
        QCOMPARE(Translator::languageFromLocale("", "pt_BR.UTF-8", "es_ES.UTF-8"), QString("pt-BR"));
        QCOMPARE(Translator::languageFromLocale("da_DK.UTF-8@euro", "pt_BR", "es_ES"), QString("da-DK"));
        QCOMPARE(Translator::languageFromLocale("", "", "C.UTF-8"), QString("en"));
        QCOMPARE(Translator::languageFromLocale("", "", "POSIX"), QString("en"));
        QCOMPARE(Translator::languageFromLocale("", "", ""), QString("en"));

        // es-ES has no catalog of its own, so its strings come from es.json.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/es.json", R"({"Save": "Guardar"})"));
        const QByteArray lcAll = qgetenv("LC_ALL"), lcMessages = qgetenv("LC_MESSAGES"), lang = qgetenv("LANG");
        qunsetenv("LC_ALL");
        qunsetenv("LC_MESSAGES");
        qputenv("LANG", "es_ES.UTF-8");
        {
            Translator translator(dir.path() + "/language", dir.path());
            QCOMPARE(translator.language(), QString("es-ES"));
            QCOMPARE(translator.translate("Main", "Save"), QString("Guardar"));
        }
        // A pick wins over the locale.
        QVERIFY(write(dir.path() + "/language", "en\n"));
        {
            Translator translator(dir.path() + "/language", dir.path());
            QCOMPARE(translator.language(), QString("en"));
        }
        qputenv("LC_ALL", lcAll);
        qputenv("LC_MESSAGES", lcMessages);
        qputenv("LANG", lang);
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Rig rig;
        Backend &backend = *rig.backend;

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTRY_VERIFY(backend.ready());
        QTRY_COMPARE(backend.sensitivity(), 0.25);

        auto *content = window->contentItem();
        auto text = [&](const QString &name) {
            auto *found = item(content, name);
            return found ? found->property("text").toString() : QString("<no %1>").arg(name);
        };
        QTRY_COMPARE(text("mouseName"), QString("Logitech MX Master 3S"));
        QCOMPARE(text("batteryPercent"), QString("80%"));
        QCOMPARE(text("speedValue"), QString("+0.25"));
        QCOMPARE(text("scrollValue"), QString("1.5×"));

        QTest::keyClick(window, Qt::Key_Right);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(backend.sensitivity(), 0.35);
        QCOMPARE(text("speedValue"), QString("+0.35"));
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(backend.scrollFactor(), 1.4);
        QTest::keyClick(window, Qt::Key_A);
        QVERIFY(!backend.acceleration());
        QVERIFY(!item(content, "accelerationSwitch")->property("checked").toBool());
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(backend.acceleration());

        // A click on a switch changes the setting.
        auto *natural = item(content, "naturalSwitch");
        QVERIFY(natural);
        QTest::mouseClick(window, Qt::LeftButton, {},
                          natural->mapToScene(QPointF(natural->width() / 2, natural->height() / 2)).toPoint());
        QVERIFY(backend.naturalScroll());

        // 2 opens the back button's menu; while it is open the arrows choose
        // in it, and Enter takes the choice.
        auto *combo = item(content, "backCombo");
        QVERIFY(combo);
        QTest::keyClick(window, Qt::Key_2);
        auto *popup = combo->property("popup").value<QObject *>();
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(backend.scrollFactor(), 1.4);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(backend.buttonActions().value("back").toString(), QString("workspace_previous"));

        // 5 opens the thumb wheel's menu, which has the wheel's own actions.
        auto *thumbCombo = item(content, "thumbCombo");
        QVERIFY(thumbCombo);
        QTest::keyClick(window, Qt::Key_5);
        auto *thumbPopup = thumbCombo->property("popup").value<QObject *>();
        QTRY_VERIFY(thumbPopup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!thumbPopup->property("visible").toBool());
        QCOMPARE(backend.thumbWheel(), QString("workspaces"));
        QVERIFY(item(content, "extraCombo"));

        // A side button pressed over the window lights its row, and a left
        // click still reaches the controls beneath.
        auto *extra = item(content, "extra");
        QVERIFY(!extra->property("lit").toBool());
        QTest::mouseClick(window, Qt::ExtraButton3, {}, QPoint(20, 20));
        QTRY_VERIFY(extra->property("lit").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!extra->property("lit").toBool(), 3000);
        QTest::mouseClick(window, Qt::BackButton, {}, QPoint(20, 20));
        QTRY_VERIFY(item(content, "back")->property("lit").toBool());
        QTest::mouseClick(window, Qt::LeftButton, {},
                          natural->mapToScene(QPointF(natural->width() / 2, natural->height() / 2)).toPoint());
        QVERIFY(!backend.naturalScroll());

        // Run a command shows a field that takes the keyboard: single keys
        // type into it rather than changing settings.
        backend.setButtonAction("forward", "command");
        auto *field = item(content, "commandforward");
        QTRY_VERIFY(field && field->isVisible());
        field->forceActiveFocus();
        for (const char c : QByteArray("qa notify"))
            QTest::keyClick(window, c);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.buttonCommands().value("forward").toString(), QString("qa notify"));
        QVERIFY(backend.acceleration());
        QVERIFY(window->isVisible());

        // The banner offers to keep the settings, and K does.
        QVERIFY(item(content, "keepBanner")->isVisible());
        QTest::keyClick(window, Qt::Key_K);
        QVERIFY(backend.persistent());
        QTRY_VERIFY(!item(content, "keepBanner")->isVisible());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // While the shortcuts show, the keys behind them do nothing.
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(backend.sensitivity(), 0.35);
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowSaysWhenThereIsNoMouse() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Rig rig;
        QVERIFY(write(rig.dir.filePath("devices.json"), R"({"mice": []})"));
        rig.backend->refresh();

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", rig.backend.get());
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_COMPARE(rig.backend->mouseNames(), QStringList());
        QTRY_VERIFY(item(window->contentItem(), "noMouse")->isVisible());
        QCOMPARE(item(window->contentItem(), "noMouse")->property("text").toString(), QString("No mouse found"));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(SqueakTests)
#include "squeak_tests.moc"
