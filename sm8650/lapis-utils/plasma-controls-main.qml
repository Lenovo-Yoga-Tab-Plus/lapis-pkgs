import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.components as PC3
import org.kde.plasma.plasma5support as P5Support
import org.kde.kirigami as Kirigami

PlasmoidItem {
    id: root

    property bool torchLit: false
    property int torchLevel: 0
    property int torchLastOn: 45
    property bool torchBusy: false
    property bool dolbyOn: false
    property string dolbyProfile: "dynamic"
    property bool conservationOn: false
    property bool cabcOn: false
    property bool cabcPresent: false
    property bool autoBrightOn: true
    property bool busy: false

    readonly property var torchLevels: [20, 45, 75, 100]
    readonly property var dolbyProfiles: [
        { key: "dynamic", label: "Dynamic" },
        { key: "movie", label: "Movie" },
        { key: "music", label: "Music" },
        { key: "game", label: "Game" },
        { key: "voice", label: "Voice" },
        { key: "spatial", label: "Spatial" }
    ]

    Plasmoid.icon: "tablet"
    toolTipMainText: "Lapis"
    toolTipSubText: {
        var bits = []
        if (torchLit)
            bits.push("Torch " + torchLevel + "%")
        if (dolbyOn)
            bits.push("Dolby " + dolbyProfile)
        if (conservationOn)
            bits.push("Conservation")
        if (cabcOn)
            bits.push("CABC")
        return bits.length ? bits.join(" · ") : "Tablet controls"
    }

    function shellQuote(s) {
        return "'" + String(s).replace(/'/g, "'\\''") + "'"
    }

    function run(cmd) {
        act.connectSource(cmd)
    }

    function refresh() {
        if (busy || torchBusy)
            return
        poll.connectSource("bash -lc " + shellQuote(
            "printf 'TORCH '\n" +
            "t=0; " +
            "for d in /sys/class/leds/white:torch /sys/class/leds/white:flash; do " +
            "  if [ -f \"$d/brightness\" ]; then " +
            "    b=$(cat \"$d/brightness\" 2>/dev/null || echo 0); " +
            "    m=$(cat \"$d/max_brightness\" 2>/dev/null || echo 1); " +
            "    [ \"$m\" -gt 0 ] || m=1; " +
            "    t=$(( b * 100 / m )); break; " +
            "  fi; " +
            "done; echo \"$t\"\n" +
            "printf 'DOLBY '; /usr/bin/lapis-dolby status 2>/dev/null | awk 'BEGIN{o=0;p=\"dynamic\"} /^on$/{o=1} /^off$/{o=0} /^profile=/{p=substr($0,9)} END{print o, p}'; echo\n" +
            "printf 'CONS '; " +
            "s=$(cat /sys/class/power_supply/qcom-battmgr-bat/charge_control_start_threshold 2>/dev/null || echo); " +
            "e=$(cat /sys/class/power_supply/qcom-battmgr-bat/charge_control_end_threshold 2>/dev/null || echo); " +
            "if [ \"$s\" = 75 ] && [ \"$e\" = 80 ]; then echo 1; else echo 0; fi\n" +
            "printf 'CABC '; " +
            "p=$(ls /sys/class/backlight/*/cabc_mode 2>/dev/null | head -1); " +
            "if [ -n \"$p\" ]; then echo present $(cat \"$p\"); else echo absent; fi\n" +
            "printf 'AUTO '; " +
            "if command -v lapis-kwin-autobright >/dev/null; then " +
            "  lapis-kwin-autobright status 2>/dev/null | awk 'NR==1{print $1; exit}'; " +
            "else " +
            "  f=\"$HOME/.config/lapis/autobright\"; " +
            "  if [ -f \"$f\" ]; then cat \"$f\"; else echo 1; fi; " +
            "fi"
        ))
    }

    function setTorch(level) {
        level = Math.max(0, Math.min(100, Math.round(level)))
        torchBusy = true
        torchLevel = level
        torchLit = level > 0
        if (level > 0)
            torchLastOn = level
        if (level > 0)
            run("pkexec /usr/bin/lapis-flashlight on " + level)
        else
            run("pkexec /usr/bin/lapis-flashlight off")
    }

    function setDolby(on) {
        busy = true
        run("/usr/bin/lapis-dolby " + (on ? "on" : "off"))
    }

    function setDolbyProfile(key) {
        busy = true
        dolbyProfile = key
        run("/usr/bin/lapis-dolby profile " + key)
    }

    function setConservation(on) {
        busy = true
        if (on)
            run("pkexec /usr/bin/lapis-charge preset conservation --save")
        else
            run("pkexec /usr/bin/lapis-charge reset --save")
    }

    function setCabc(on) {
        busy = true
        run("pkexec /usr/bin/lapis-charge cabc " + (on ? "ui" : "off"))
    }

    function setAutoBright(on) {
        busy = true
        autoBrightOn = on
        run("bash -lc " + shellQuote(
            "if command -v lapis-kwin-autobright >/dev/null; then " +
            "  lapis-kwin-autobright " + (on ? "on" : "off") + "; " +
            "else " +
            "  mkdir -p \"$HOME/.config/lapis\" && " +
            "  printf '%s\\n' '" + (on ? "1" : "0") + "' > \"$HOME/.config/lapis/autobright\"; " +
            "fi"
        ))
    }

    P5Support.DataSource {
        id: act
        engine: "executable"
        onNewData: (src, data) => {
            disconnectSource(src)
            root.busy = false
            root.torchBusy = false
            root.refresh()
        }
    }

    P5Support.DataSource {
        id: poll
        engine: "executable"
        onNewData: (src, data) => {
            disconnectSource(src)
            var out = (data && data.stdout) ? data.stdout : ""
            var lines = out.trim().split("\n")
            for (var i = 0; i < lines.length; i++) {
                var line = lines[i]
                if (line.indexOf("TORCH ") === 0) {
                    var lv = parseInt(line.substring(6), 10)
                    if (!isNaN(lv) && !root.torchBusy) {
                        root.torchLevel = lv
                        root.torchLit = lv > 0
                        if (lv > 0)
                            root.torchLastOn = lv
                    }
                } else if (line.indexOf("DOLBY ") === 0) {
                    var parts = line.substring(6).trim().split(/\s+/)
                    if (parts.length >= 1 && (parts[0] === "0" || parts[0] === "1"))
                        root.dolbyOn = parts[0] === "1"
                    if (parts.length >= 2 && parts[1].length)
                        root.dolbyProfile = parts[1]
                } else if (line.indexOf("CONS ") === 0) {
                    root.conservationOn = line.substring(5).trim() === "1"
                } else if (line.indexOf("CABC ") === 0) {
                    var rest = line.substring(5).trim().split(/\s+/)
                    root.cabcPresent = rest[0] === "present"
                    root.cabcOn = root.cabcPresent && rest.length > 1 && rest[1] !== "0"
                } else if (line.indexOf("AUTO ") === 0) {
                    var auto = line.substring(5).trim().toLowerCase()
                    root.autoBrightOn = (auto === "on" || auto === "1" || auto === "true")
                }
            }
        }
    }

    Timer {
        interval: 4000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: root.refresh()
    }

    onExpandedChanged: {
        if (expanded)
            root.refresh()
    }

    preferredRepresentation: compactRepresentation

    compactRepresentation: PC3.ToolButton {
        id: compact
        icon.name: "tablet"
        text: Plasmoid.title
        display: PC3.AbstractButton.IconOnly
        onClicked: root.expanded = !root.expanded
        PC3.ToolTip {
            text: root.toolTipMainText + "\n" + root.toolTipSubText
        }
    }

    fullRepresentation: ColumnLayout {
        Layout.minimumWidth: Kirigami.Units.gridUnit * 16
        Layout.preferredWidth: Kirigami.Units.gridUnit * 18
        spacing: Kirigami.Units.smallSpacing

        PC3.Label {
            text: "Lapis"
            font.bold: true
        }

        PC3.Switch {
            Layout.fillWidth: true
            text: "Torch"
            checked: root.torchLit
            onToggled: root.setTorch(checked ? root.torchLastOn : 0)
        }

        RowLayout {
            Layout.fillWidth: true
            visible: root.torchLit
            Repeater {
                model: root.torchLevels
                PC3.Button {
                    text: modelData + "%"
                    checkable: true
                    checked: root.torchLevel === modelData
                    onClicked: root.setTorch(modelData)
                }
            }
        }

        PC3.Switch {
            Layout.fillWidth: true
            text: "Dolby"
            checked: root.dolbyOn
            onToggled: root.setDolby(checked)
        }

        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            visible: root.dolbyOn
            Repeater {
                model: root.dolbyProfiles
                PC3.Button {
                    text: modelData.label
                    checkable: true
                    checked: root.dolbyProfile === modelData.key
                    onClicked: root.setDolbyProfile(modelData.key)
                }
            }
        }

        PC3.Switch {
            Layout.fillWidth: true
            text: "Auto brightness"
            checked: root.autoBrightOn
            onToggled: root.setAutoBright(checked)
        }

        PC3.Switch {
            Layout.fillWidth: true
            text: "Conservation (75–80%)"
            checked: root.conservationOn
            onToggled: root.setConservation(checked)
        }

        PC3.Switch {
            Layout.fillWidth: true
            text: "CABC"
            visible: root.cabcPresent
            checked: root.cabcOn
            onToggled: root.setCabc(checked)
        }

        RowLayout {
            Layout.fillWidth: true
            PC3.Button {
                text: "Pen settings"
                icon.name: "input-tablet"
                onClicked: root.run("gtk-launch page.lapis.Pen.desktop || lapis-pen-settings")
            }
            PC3.Button {
                text: "Dolby settings"
                icon.name: "audio-volume-high"
                onClicked: root.run("gtk-launch page.lapis.Dolby.desktop || lapis-dolby-settings")
            }
        }
    }
}
