// SPDX-License-Identifier: GPL-3.0-or-later
// Tab Pen Pro Settings — Native CutefishToolkit port for Lenovo Yoga Tab Plus (TB520FU).

#include "lapis_ui.h"

using namespace lapis::ui;

namespace {

const fs::path kPenSupply("/sys/class/power_supply/tb520fu-pen");

const std::vector<std::pair<std::string, std::string>> kActions = {
        {"toolbox", "Toolbox"},
        {"screenshot", "Screenshot"},
        {"note", "New note"},
        {"easyjot", "Easy Jot"},
        {"magnifier", "Magnifier"},
        {"overview", "Activities overview"},
        {"toggle_palm", "Toggle palm rejection"},
        {"undo", "Undo (Ctrl+Z)"},
        {"play_pause", "Play / Pause media"},
        {"next_slide", "Next slide (Right)"},
        {"prev_slide", "Previous slide (Left)"},
        {"app", "Open an app"},
        {"none", "Nothing"},
};

const std::vector<std::string> kGameModes = {
        "Normal",
        "Pen — stronger palm rejection",
        "Game — palm rejection off",
};

struct PenConfig {
    std::string click = "toolbox";
    std::string doubleClick = "none";
    std::string app;
    std::string doubleApp;
    bool palm = false;
    int haptic = 0;
    bool penVibrator = false;
    int penUplink = 0;
    int gameMode = 0;
    bool floatVisible = true;
    bool snapEdge = true;
    std::string noteApp;
    std::string easyjotApp;
    bool lostAlert = true;
    int lowBattery = 20;
};

fs::path configPath()
{
    return fs::path(cutefish::base::paths::configHome()) / "lapis" / "pen.json";
}

PenConfig loadPenConfig()
{
    PenConfig c;
    std::string raw = readSmallFile(configPath());
    if (raw.empty())
        return c;
    c.click = jsonString(raw, "click", c.click);
    c.doubleClick = jsonString(raw, "double", c.doubleClick);
    c.app = jsonString(raw, "app", "");
    c.doubleApp = jsonString(raw, "double_app", "");
    c.palm = jsonBool(raw, "palm", false);
    c.haptic = std::clamp(jsonInt(raw, "haptic", 0), 0, 3);
    c.penVibrator = jsonBool(raw, "pen_vibrator", false);
    c.penUplink = jsonInt(raw, "pen_uplink", 0) ? 1 : 0;
    c.gameMode = std::clamp(jsonInt(raw, "game_mode", 0), 0, 2);
    c.floatVisible = jsonBool(raw, "float_visible", true);
    c.snapEdge = jsonBool(raw, "snap_edge", true);
    c.noteApp = jsonString(raw, "note_app", "");
    c.easyjotApp = jsonString(raw, "easyjot_app", "");
    c.lostAlert = jsonBool(raw, "lost_alert", true);
    c.lowBattery = std::clamp(jsonInt(raw, "low_battery", 20), 0, 100);
    return c;
}

void savePenConfig(const PenConfig& c)
{
    std::error_code ec;
    fs::path p = configPath();
    fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    std::ofstream out(tmp);
    if (!out)
        return;
    out << "{\n"
        << "  \"click\": \"" << jsonEscape(c.click) << "\",\n"
        << "  \"double\": \"" << jsonEscape(c.doubleClick) << "\",\n"
        << "  \"app\": \"" << jsonEscape(c.app) << "\",\n"
        << "  \"double_app\": \"" << jsonEscape(c.doubleApp) << "\",\n"
        << "  \"palm\": " << (c.palm ? "true" : "false") << ",\n"
        << "  \"haptic\": " << c.haptic << ",\n"
        << "  \"pen_vibrator\": " << (c.penVibrator ? "true" : "false") << ",\n"
        << "  \"pen_uplink\": " << c.penUplink << ",\n"
        << "  \"game_mode\": " << c.gameMode << ",\n"
        << "  \"float_visible\": " << (c.floatVisible ? "true" : "false") << ",\n"
        << "  \"snap_edge\": " << (c.snapEdge ? "true" : "false") << ",\n"
        << "  \"note_app\": \"" << jsonEscape(c.noteApp) << "\",\n"
        << "  \"easyjot_app\": \"" << jsonEscape(c.easyjotApp) << "\",\n"
        << "  \"lost_alert\": " << (c.lostAlert ? "true" : "false") << ",\n"
        << "  \"low_battery\": " << c.lowBattery << "\n"
        << "}\n";
    out.flush();
    const bool ok = out.good();
    out.close();
    if (ok)
        fs::rename(tmp, p, ec);
    else
        fs::remove(tmp, ec);
}

struct PenLiveStatus {
    std::string status = "Not connected";
    std::string hwId;
};

PenLiveStatus queryPenStatus()
{
    PenLiveStatus st;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/sys/bus/spi/devices", ec)) {
        std::string id = readSmallFile(entry.path() / "pen_id");
        if (!id.empty() && id != "none") {
            st.hwId = id;
            break;
        }
    }

    if (fs::exists(kPenSupply / "capacity", ec)) {
        std::string cap = readSmallFile(kPenSupply / "capacity");
        std::string chg = readSmallFile(kPenSupply / "status");
        std::string out = "Docked";
        if (!cap.empty())
            out += ", " + cap + "%";
        if (!chg.empty()) {
            std::transform(chg.begin(), chg.end(), chg.begin(),
                           [](unsigned char c) { return char(std::tolower(c)); });
            out += ", " + chg;
        }
        st.status = out;
        return st;
    }

    // Query BlueZ for paired/connected Lenovo Tab Pen Pro
    auto res = runProcess({"busctl", "--system", "call", "org.bluez", "/",
                           "org.freedesktop.DBus.ObjectManager", "GetManagedObjects"});
    if (res.ok() && res.out.find("Lenovo Tab Pen Pro") != std::string::npos) {
        auto pos = res.out.find("Lenovo Tab Pen Pro");
        std::string slice = res.out.substr(pos, std::min<size_t>(1800, res.out.size() - pos));
        if (slice.find("\"Connected\" b true") != std::string::npos) {
            st.status = "Connected";
            auto bp = slice.find("\"Percentage\" y ");
            if (bp != std::string::npos) {
                int pct = std::atoi(slice.c_str() + bp + 15);
                st.status = "Connected, " + std::to_string(pct) + "%";
            }
        } else {
            st.status = "Paired, not connected";
        }
    } else {
        st.status = "Not paired";
    }
    return st;
}

class PenRoot : public ShellRoot
{
public:
    explicit PenRoot(Window* win)
        : ShellRoot(win, "Tab Pen Pro", true)
        , m_cfg(loadPenConfig())
        , m_apps(discoverDesktopApps("page.lapis.Pen.desktop"))
        , m_pollTimer(base::EventLoop::current())
    {
        m_optionalApps.push_back({"", "Automatic"});
        for (const auto& a : m_apps)
            m_optionalApps.push_back(a);

        buildPages();
        syncVisibility();
        refreshStatus();

        m_pollTimer.setSingleShot(false);
        m_pollTimer.setInterval(std::chrono::milliseconds(2000));
        m_pollTimer.onTimeout = [this] { refreshStatus(); };
        m_pollTimer.start();
    }

    ~PenRoot() override { m_pollTimer.stop(); }

private:
    static int actionIndex(const std::string& key)
    {
        for (int i = 0; i < int(kActions.size()); ++i) {
            if (kActions[i].first == key)
                return i;
        }
        return 0;
    }

    static int appIndex(const std::vector<DesktopAppInfo>& list, const std::string& id)
    {
        for (int i = 0; i < int(list.size()); ++i) {
            if (list[i].id == id)
                return i;
        }
        return 0;
    }

    static std::vector<std::string> appNames(const std::vector<DesktopAppInfo>& list)
    {
        std::vector<std::string> out;
        for (const auto& a : list)
            out.push_back(a.name);
        if (out.empty())
            out.push_back("No apps");
        return out;
    }

    void save() { savePenConfig(m_cfg); }

    void buildPages()
    {
        std::vector<std::string> actionLabels;
        for (const auto& [k, lbl] : kActions)
            actionLabels.push_back(lbl);
        auto names = appNames(m_apps);
        auto optNames = appNames(m_optionalApps);

        // Page 1: Button & Toolbox
        PageColumn* pBtn = addPage("Button & Toolbox", accent::blue, "touchscreen.svg");
        pBtn->addSection("Tab Pen Pro");
        auto* cStat = pBtn->addCard();
        m_rowStatus = cStat->addRow("Status", "Checking…");
        m_rowHwId = cStat->addRow("Stylus Hardware ID", "Hover the pen over the display to detect");

        pBtn->addSection("Tail Button",
                         "Single press and double press actions, including shell shortcuts, palm rejection toggle, undo, and media controls.");
        m_cardButtons = pBtn->addCard();
        auto* cmbClick = m_cardButtons->addComboRow("One Press", "", actionLabels, [this](int idx) {
            if (idx >= 0 && idx < int(kActions.size())) {
                m_cfg.click = kActions[idx].first;
                syncVisibility();
                save();
            }
        });
        cmbClick->setCurrentIndex(actionIndex(m_cfg.click));

        auto* cmbDouble = m_cardButtons->addComboRow("Two Presses", "", actionLabels, [this](int idx) {
            if (idx >= 0 && idx < int(kActions.size())) {
                m_cfg.doubleClick = kActions[idx].first;
                syncVisibility();
                save();
            }
        });
        cmbDouble->setCurrentIndex(actionIndex(m_cfg.doubleClick));

        auto* cmbApp = m_cardButtons->addComboRow("App for One Press", "", names, [this](int idx) {
            if (idx >= 0 && idx < int(m_apps.size())) {
                m_cfg.app = m_apps[idx].id;
                save();
            }
        }, &m_rowApp);
        cmbApp->setCurrentIndex(appIndex(m_apps, m_cfg.app));

        auto* cmbDApp = m_cardButtons->addComboRow("App for Two Presses", "", names, [this](int idx) {
            if (idx >= 0 && idx < int(m_apps.size())) {
                m_cfg.doubleApp = m_apps[idx].id;
                save();
            }
        }, &m_rowDoubleApp);
        cmbDApp->setCurrentIndex(appIndex(m_apps, m_cfg.doubleApp));

        pBtn->addSection("Floating Toolbox & Apps",
                         "Quick-access pen shortcut bubble and default apps for New Note & Easy Jot.");
        auto* cTool = pBtn->addCard();
        auto* swFloat = cTool->addSwitchRow("Show Floating Icon",
                                            "Keep the draggable pen shortcut bubble on screen",
                                            [this](bool v) { m_cfg.floatVisible = v; save(); });
        swFloat->setChecked(m_cfg.floatVisible);

        auto* swSnap = cTool->addSwitchRow("Snap to Screen Edge",
                                           "Dock the floating icon along the nearest left or right edge",
                                           [this](bool v) { m_cfg.snapEdge = v; save(); });
        swSnap->setChecked(m_cfg.snapEdge);

        auto* cmbNote = cTool->addComboRow("Note App", "Automatic prefers Rnote, Xournal++, or Text Editor",
                                           optNames, [this](int idx) {
                                               if (idx >= 0 && idx < int(m_optionalApps.size())) {
                                                   m_cfg.noteApp = m_optionalApps[idx].id;
                                                   save();
                                               }
                                           });
        cmbNote->setCurrentIndex(appIndex(m_optionalApps, m_cfg.noteApp));

        auto* cmbJot = cTool->addComboRow("Easy Jot App", "Automatic prefers Rnote, Xournal++, or Drawing",
                                          optNames, [this](int idx) {
                                              if (idx >= 0 && idx < int(m_optionalApps.size())) {
                                                  m_cfg.easyjotApp = m_optionalApps[idx].id;
                                                  save();
                                              }
                                          });
        cmbJot->setCurrentIndex(appIndex(m_optionalApps, m_cfg.easyjotApp));

        // Page 2: Writing & Alerts
        PageColumn* pFeel = addPage("Writing & Alerts", accent::green, "keyboard.svg");
        pFeel->addSection("While Writing", "Palm rejection, writing haptics, and Novatek digitizer controls.");
        auto* cFeel = pFeel->addCard();

        auto* swPalm = cFeel->addSwitchRow("Palm Rejection",
                                           "Disable finger touch while the pen is hovering or writing",
                                           [this](bool v) { m_cfg.palm = v; save(); });
        swPalm->setChecked(m_cfg.palm);

        auto* swVib = cFeel->addSwitchRow("Pen Tip Vibration",
                                          "Enable the stylus built-in writing texture motor via digitizer uplink",
                                          [this](bool v) { m_cfg.penVibrator = v; save(); });
        swVib->setChecked(m_cfg.penVibrator);

        m_slHaptic = cFeel->addSliderRow(
                "Tablet Haptic Tick",
                m_cfg.haptic == 0 ? "Off" : ("Level " + std::to_string(m_cfg.haptic) + " (plays preview tick on change)"),
                0, 3, 1, double(m_cfg.haptic),
                [](double v) {
                    int n = int(std::lround(v));
                    return n == 0 ? std::string("Off") : ("Lvl " + std::to_string(n));
                },
                [this](double v) {
                    m_cfg.haptic = std::clamp(int(std::lround(v)), 0, 3);
                    m_slHaptic.row->setSubtitle(
                            m_cfg.haptic == 0 ? "Off"
                                              : ("Level " + std::to_string(m_cfg.haptic) + " (plays preview tick on change)"));
                    save();
                });

        auto* swUplink = cFeel->addSwitchRow("Extended Pen Uplink (483 µs)",
                                             "Switch digitizer uplink from standard 372 µs to extended protocol mode",
                                             [this](bool v) { m_cfg.penUplink = v ? 1 : 0; save(); });
        swUplink->setChecked(m_cfg.penUplink != 0);

        auto* cmbGm = cFeel->addComboRow("Touch Palm Rejection",
                                         "Game mode accepts palm contacts and may cause accidental touches",
                                         kGameModes, [this](int idx) {
                                             if (idx >= 0 && idx <= 2) {
                                                 m_cfg.gameMode = idx;
                                                 save();
                                             }
                                         });
        cmbGm->setCurrentIndex(m_cfg.gameMode);

        pFeel->addSection("Alerts");
        auto* cAlert = pFeel->addCard();
        auto* swLost = cAlert->addSwitchRow("Disconnect Notice",
                                            "Notify when the pen leaves Bluetooth and is not on the dock",
                                            [this](bool v) { m_cfg.lostAlert = v; save(); });
        swLost->setChecked(m_cfg.lostAlert);

        m_slLowBat = cAlert->addSliderRow(
                "Low Battery Notice",
                m_cfg.lowBattery <= 0 ? "Off (0% disables notice)"
                                      : ("At or below " + std::to_string(m_cfg.lowBattery) + "%"),
                0, 50, 5, double(std::min(50, m_cfg.lowBattery)),
                [](double v) {
                    int n = int(std::lround(v));
                    return n <= 0 ? std::string("Off") : (std::to_string(n) + "%");
                },
                [this](double v) {
                    m_cfg.lowBattery = std::clamp(int(std::lround(v)), 0, 50);
                    m_slLowBat.row->setSubtitle(
                            m_cfg.lowBattery <= 0 ? "Off (0% disables notice)"
                                                  : ("At or below " + std::to_string(m_cfg.lowBattery) + "%"));
                    save();
                });
    }

    void syncVisibility()
    {
        if (m_rowApp)
            m_rowApp->setVisible(m_cfg.click == "app" && !m_apps.empty());
        if (m_rowDoubleApp)
            m_rowDoubleApp->setVisible(m_cfg.doubleClick == "app" && !m_apps.empty());
        if (m_cardButtons)
            m_cardButtons->refreshVisibility();
        relayoutPages();
    }

    void refreshStatus()
    {
        m_statusJob = base::runInThread(
                [] { return queryPenStatus(); },
                [this](PenLiveStatus st) {
                    m_rowStatus->setSubtitle(st.status);
                    m_rowHwId->setSubtitle(st.hwId.empty() ? "Hover the pen over the display to detect" : st.hwId);
                });
    }

    PenConfig m_cfg;
    std::vector<DesktopAppInfo> m_apps;
    std::vector<DesktopAppInfo> m_optionalApps;
    base::Timer m_pollTimer;
    base::Job m_statusJob;

    ListRow* m_rowStatus = nullptr;
    ListRow* m_rowHwId = nullptr;
    Card* m_cardButtons = nullptr;
    ListRow* m_rowApp = nullptr;
    ListRow* m_rowDoubleApp = nullptr;
    Card::SliderHandle m_slHaptic;
    Card::SliderHandle m_slLowBat;
};

} // namespace

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setApplicationId("page.lapis.Pen");

    Window window;
    window.setTitle("Pen");
    window.setMinimumSize({720, 520});
    window.resize({900, 700});
    window.setContentView(std::make_unique<PenRoot>(&window));
    window.show();
    return app.run();
}
