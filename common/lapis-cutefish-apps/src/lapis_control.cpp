// SPDX-License-Identifier: GPL-3.0-or-later
// Lapis Control Center — Native CutefishToolkit port for Lenovo Yoga Tab Plus (TB520FU).

#include "lapis_ui.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/utsname.h>

using namespace lapis::ui;

namespace {

const fs::path kTouch("/sys/bus/spi/devices/spi0.0");
const fs::path kGpu("/sys/class/devfreq/3d00000.gpu");
const fs::path kBat("/sys/class/power_supply/qcom-battmgr-bat");
const fs::path kUsb("/sys/class/power_supply/qcom-battmgr-usb");

const std::vector<std::string> kProfiles = {"power-saver", "balanced", "performance"};
const std::vector<std::string> kProfileLabels = {"Power Saver", "Balanced", "Performance"};
const std::vector<std::string> kChargePresets = {"conservation", "balanced", "travel", "full"};
const std::vector<std::string> kCabcModes = {"off", "ui", "still", "moving"};
const std::vector<std::string> kCabcLabels = {"Off", "Interface", "Still images", "Motion"};

struct SampleData {
    std::string cpuTemp = "—";
    std::string gpuTemp = "—";
    std::string boardTemp = "—";
    std::string hotspot = "Unavailable";
    std::string cpu0 = "—", cpu2 = "—", cpu5 = "—", cpu7 = "—";
    std::string gpuFreq = "—", gpuFloor = "—";
    std::string cooling = "Unavailable";
    std::string touchMode = "Unavailable";
    std::string wakeSource = "Unavailable";
    std::string dt2w;
    std::string cabc;
    std::string touchStats = "Unavailable";
    std::string memory = "—";
    std::string usb = "Unavailable";
    std::string batTitle;
    double batTempC = 0.0;
    bool hasBatTemp = false;
};

std::string fmtFreq(const fs::path& p, double divisor)
{
    auto v = readIntFile(p);
    if (!v || *v <= 0)
        return "—";
    char b[32];
    std::snprintf(b, sizeof(b), "%.0f MHz", double(*v) / divisor);
    return b;
}

SampleData sampleHardware()
{
    SampleData d;
    std::error_code ec;
    double cpussSum = 0; int cpussN = 0;
    double gpuMax = -1e9, boardMax = -1e9, coreMax = -1e9;
    std::string hotName;

    for (const auto& z : fs::directory_iterator("/sys/class/thermal", ec)) {
        const std::string fname = z.path().filename().string();
        if (!fname.starts_with("thermal_zone"))
            continue;
        const std::string type = readSmallFile(z.path() / "type");
        auto raw = readIntFile(z.path() / "temp");
        if (!raw || *raw < -40000 || *raw > 150000)
            continue;
        const double c = double(*raw) / 1000.0;
        if (type == "quiet-therm") {
            boardMax = std::max(boardMax, c);
        } else if (type.starts_with("gpuss")) {
            gpuMax = std::max(gpuMax, c);
        } else if (type.starts_with("cpuss")) {
            cpussSum += c;
            ++cpussN;
        } else if (type.starts_with("cpu") && type.size() > 3 && std::isdigit(static_cast<unsigned char>(type[3]))) {
            if (c > coreMax) {
                coreMax = c;
                hotName = type;
            }
        }
    }

    auto fmtC = [](double c) {
        char b[24];
        std::snprintf(b, sizeof(b), "%.1f °C", c);
        return std::string(b);
    };
    if (cpussN > 0) d.cpuTemp = fmtC(cpussSum / cpussN);
    else if (coreMax > -1e8) d.cpuTemp = fmtC(coreMax);
    if (gpuMax > -1e8) d.gpuTemp = fmtC(gpuMax);
    if (boardMax > -1e8) d.boardTemp = fmtC(boardMax);
    if (coreMax > -1e8) {
        if (hotName.ends_with("-thermal"))
            hotName.resize(hotName.size() - 8);
        d.hotspot = hotName + " · " + fmtC(coreMax);
    }

    d.cpu0 = fmtFreq("/sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq", 1000.0);
    d.cpu2 = fmtFreq("/sys/devices/system/cpu/cpufreq/policy2/scaling_cur_freq", 1000.0);
    d.cpu5 = fmtFreq("/sys/devices/system/cpu/cpufreq/policy5/scaling_cur_freq", 1000.0);
    d.cpu7 = fmtFreq("/sys/devices/system/cpu/cpufreq/policy7/scaling_cur_freq", 1000.0);
    d.gpuFreq = fmtFreq(kGpu / "cur_freq", 1000000.0);
    d.gpuFloor = fmtFreq(kGpu / "min_freq", 1000000.0);

    int coolTotal = 0, coolActive = 0;
    for (const auto& dev : fs::directory_iterator("/sys/class/thermal", ec)) {
        if (!dev.path().filename().string().starts_with("cooling_device"))
            continue;
        std::string type = readSmallFile(dev.path() / "type");
        if (!type.starts_with("cpufreq-") && !type.starts_with("devfreq-"))
            continue;
        if (auto st = readIntFile(dev.path() / "cur_state")) {
            ++coolTotal;
            if (*st > 0)
                ++coolActive;
        }
    }
    if (coolTotal > 0)
        d.cooling = std::to_string(coolActive) + " of " + std::to_string(coolTotal) + " devices active";

    std::string gm = readSmallFile(kTouch / "game_mode");
    d.touchMode = gm == "0" ? "Normal" : gm == "1" ? "Pen" : gm == "2" ? "Gaming" : "Unavailable";

    std::string wake = readSmallFile(kTouch / "power/wakeup");
    if (!wake.empty()) {
        std::string cap = wake;
        cap[0] = char(std::toupper(static_cast<unsigned char>(cap[0])));
        d.wakeSource = cap;
        if (fs::exists(kTouch / "gesture_stats", ec) && (wake == "enabled" || wake == "disabled"))
            d.dt2w = wake;
    }

    for (const auto& bl : fs::directory_iterator("/sys/class/backlight", ec)) {
        std::string cm = readSmallFile(bl.path() / "cabc_mode");
        if (!cm.empty()) {
            d.cabc = cm;
            break;
        }
    }

    std::string tstats = readSmallFile(kTouch / "touch_stats");
    if (!tstats.empty()) {
        std::istringstream iss(tstats);
        std::string tok, frames = "—", spiErr = "—", csumErr = "—";
        while (iss >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos) continue;
            std::string k = tok.substr(0, eq), v = tok.substr(eq + 1);
            if (k == "frames") frames = v;
            else if (k == "spi_errors") spiErr = v;
            else if (k == "checksum_errors") csumErr = v;
        }
        d.touchStats = frames + " frames · " + spiErr + " SPI errors · " + csumErr + " checksum errors";
    }

    std::ifstream mem("/proc/meminfo");
    int64_t memTotal = 0, memAvail = 0;
    std::string line;
    while (std::getline(mem, line)) {
        if (line.starts_with("MemTotal:")) std::sscanf(line.c_str(), "MemTotal: %lld", (long long*)&memTotal);
        else if (line.starts_with("MemAvailable:")) std::sscanf(line.c_str(), "MemAvailable: %lld", (long long*)&memAvail);
    }
    if (memTotal > 0) {
        char b[64];
        std::snprintf(b, sizeof(b), "%.1f of %.1f GiB in use",
                      double(memTotal - memAvail) / (1024.0 * 1024.0),
                      double(memTotal) / (1024.0 * 1024.0));
        d.memory = b;
    }

    auto online = readIntFile(kUsb / "online");
    auto volts = readIntFile(kUsb / "voltage_now");
    auto amps = readIntFile(kUsb / "current_now");
    if (online && *online == 0) {
        d.usb = "Unplugged";
    } else if (volts && *volts > 0 && amps && *amps > 0) {
        char b[64];
        std::snprintf(b, sizeof(b), "%.2f V · %.2f A · %.1f W",
                      double(*volts) / 1e6, double(*amps) / 1e6,
                      double(*volts) * double(*amps) / 1e12);
        d.usb = b;
    } else if (online && *online == 1) {
        d.usb = "Connected · idle";
    }

    auto cap = readIntFile(kBat / "capacity");
    std::string st = readSmallFile(kBat / "status");
    auto btemp = readIntFile(kBat / "temp");
    auto pnow = readIntFile(kBat / "power_now");
    if (!pnow) {
        auto bv = readIntFile(kBat / "voltage_now");
        auto bi = readIntFile(kBat / "current_now");
        if (bv && bi)
            pnow = (*bv * *bi) / 1000000LL;
    }
    if (cap && !st.empty()) {
        std::string w;
        if (pnow && std::llabs(*pnow) >= 100000) {
            char b[24];
            std::snprintf(b, sizeof(b), " · %.1f W", std::fabs(double(*pnow)) / 1e6);
            w = b;
        }
        d.batTitle = std::to_string(*cap) + "% · " + st + w;
    }
    if (btemp) {
        d.batTempC = double(*btemp) / 10.0;
        d.hasBatTemp = true;
    }
    return d;
}

class LapisControlRoot : public ShellRoot
{
public:
    LapisControlRoot(Window* win, base::dbus::Connection* sessionBus, base::dbus::Connection* systemBus)
        : ShellRoot(win, "Lapis Control", true)
        , m_ppd(systemBus, "org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles",
                "org.freedesktop.UPower.PowerProfiles")
        , m_screenSaver(sessionBus, "org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver",
                        "org.freedesktop.ScreenSaver")
        , m_tablet(sessionBus, "org.cutefish.LapisTablet1", "/org/cutefish/LapisTablet1",
                   "org.cutefish.LapisTablet1")
        , m_nightLight(sessionBus, "org.cutefish.Services", "/org/cutefish/Services/NightLight",
                       "org.cutefish.Services.NightLight")
        , m_pollTimer(base::EventLoop::current())
    {
        buildPages();
        refreshBattery();
        syncPowerAndTablet();
        pollHardware();

        m_pollTimer.setSingleShot(false);
        m_pollTimer.setInterval(std::chrono::milliseconds(2000));
        m_pollTimer.onTimeout = [this] {
            pollHardware();
            syncPowerAndTablet();
        };
        m_pollTimer.start();
    }

    ~LapisControlRoot() override
    {
        m_pollTimer.stop();
        stopGameMode();
    }

private:
    void buildPages()
    {
        // 1. Overview
        PageColumn* pHome = addPage("Overview", accent::blue, "general.svg");
        pHome->addSection("Live Temperatures", "CPU cluster (cpuss) and GPU sensors · Board uses quiet-therm");
        m_tempTiles = pHome->addMetricTiles({"CPU", "GPU", "Board"});

        pHome->addSection("System");
        auto* cSys = pHome->addCard();
        m_cmbProfile = cSys->addComboRow("Power Profile", "Active tuned-ppd power profile", kProfileLabels,
                                         [this](int idx) {
                                             if (m_loading || m_gameActive || idx < 0 || idx >= 3)
                                                 return;
                                             m_ppd.setProperty("ActiveProfile",
                                                               base::dbus::Variant(kProfiles[idx]));
                                             showToast("Power profile: " + kProfileLabels[idx]);
                                         });
        m_rowMemory = cSys->addRow("Memory", "—");
        m_rowUsb = cSys->addRow("USB Input", "—");

        pHome->addSection("Battery");
        auto* cBat = pHome->addCard();
        m_btnBatRefresh = cBat->addButtonRow("Reading battery…", "—", "Refresh",
                                             [this] { refreshBattery(); }, &m_rowBattery);
        m_cmbCharge = cBat->addComboRow("Charging Range", "Persisted across reboots via lapis-charge",
                                        {"Conservation · 75–80%", "Balanced · 80–85%",
                                         "Travel · 90–95%", "Full · 95–100%"},
                                        [this](int idx) {
                                            if (m_loading || idx < 0 || idx >= 4)
                                                return;
                                            applyChargePreset(idx);
                                        });
        m_rowHealth = cBat->addRow("Full Charge & Design Capacity", "—");

        // 2. Gaming
        PageColumn* pGame = addPage("Gaming", accent::purple, "touchpad.svg");
        pGame->addSection("Game Mode",
                          "Holds Performance profile, gaming touch mode, and keeps screen awake while open.");
        auto* cGame = pGame->addCard();
        m_btnGame = cGame->addButtonRow("Game Mode",
                                        "Request performance, gaming touch, and an awake display",
                                        "Start", [this] { toggleGameMode(); }, &m_rowGame);
        m_rowGameProfile = cGame->addRow("Power Profile", "—");
        m_rowGameAwake = cGame->addRow("Keep Screen Awake", "Off");
        m_rowGameTouch = cGame->addRow("Touch Input", "—");
        m_rowGameGpuFloor = cGame->addRow("GPU Minimum", "—");

        pGame->addSection("Live Clocks", "Snapdragon 8 Gen 3 clusters · Refreshes every 2 seconds");
        auto* cClocks = pGame->addCard();
        m_rowCpu0 = cClocks->addRow("CPU 0–1 · Cortex-A520", "—");
        m_rowCpu2 = cClocks->addRow("CPU 2–4 · Cortex-A720", "—");
        m_rowCpu5 = cClocks->addRow("CPU 5–6 · Cortex-A720", "—");
        m_rowCpu7 = cClocks->addRow("CPU 7 · Cortex-X4", "—");
        m_rowGpuFreq = cClocks->addRow("Adreno 750 GPU", "—");
        m_rowHotspot = cClocks->addRow("Hottest CPU Sensor", "—");
        m_rowCooling = cClocks->addRow("Linux CPU & GPU Cooling", "—");

        // 3. Device
        PageColumn* pDev = addPage("Device", accent::green, "display.svg");
        pDev->addSection("Display & Wake");
        auto* cDisp = pDev->addCard();
        m_cmbCabc = cDisp->addComboRow("Adaptive Panel Contrast (CABC)", "Reading current mode…",
                                       kCabcLabels, [this](int idx) {
                                           if (m_loading || idx < 0 || idx >= 4)
                                               return;
                                           runModify({"pkexec", "/usr/bin/lapis-charge", "cabc", kCabcModes[idx]},
                                                     "CABC set to " + kCabcLabels[idx]);
                                       }, &m_rowCabc);
        m_swDt2w = cDisp->addSwitchRow("Double-Tap to Wake",
                                       "Wake display with a double tap on the touchscreen",
                                       [this](bool on) {
                                           if (m_loading)
                                               return;
                                           runModify({"pkexec", "/usr/bin/lapis-charge", "dt2w",
                                                      on ? "enabled" : "disabled", "--save"},
                                                     on ? "Double-tap to wake enabled" : "Double-tap to wake disabled");
                                       });
        m_swAutoBright = cDisp->addSwitchRow("Adaptive Auto-Brightness",
                                             "Lenovo TB520FU ambient light spline curve",
                                             [this](bool on) {
                                                 if (!m_loading)
                                                     m_tablet.send("setAutoBrightness", on);
                                             });
        m_swAutoRotate = cDisp->addSwitchRow("Auto-Rotate Screen",
                                             "Pauses automatically when physical keyboard is connected",
                                             [this](bool on) {
                                                 if (!m_loading)
                                                     m_tablet.send("setAutoRotate", on);
                                             });
        m_swNightLight = cDisp->addSwitchRow("Night Light",
                                             "Warm display color temperature",
                                             [this](bool on) {
                                                 if (!m_loading)
                                                     m_nightLight.send("setEnabled", on);
                                             });
        cDisp->addLinkRow("Resolution & Refresh Rate", "Open Cutefish Display settings",
                          [] { spawnDetached({"cutefish-settings", "-m", "display"}); });

        pDev->addSection("Accessories & Sound");
        auto* cAcc = pDev->addCard();
        cAcc->addLinkRow("Tab Pen Pro", "Buttons, palm rejection, and writing haptics",
                         [] { spawnDetached({"lapis-pen-settings"}); });
        cAcc->addLinkRow("Dolby Atmos Audio", "Speaker and headphone profiles, EQ, and enhancements",
                         [] { spawnDetached({"lapis-dolby-settings"}); });
        cAcc->addButtonRow("Flashlight", "Rear LED · 45% brightness", "Toggle", [this] {
            runModify({"pkexec", "/usr/bin/lapis-flashlight", "toggle"}, "Flashlight toggled");
        });

        // 4. Diagnostics
        PageColumn* pDiag = addPage("Diagnostics", accent::orange, "about.svg");
        pDiag->addSection("Hardware Checks");
        auto* cDiag = pDiag->addCard();
        m_rowTouchStats = cDiag->addRow("Touch Controller", "—");
        m_rowWakeSource = cDiag->addRow("Double-Tap Wake Source", "—");
        struct utsname u{};
        uname(&u);
        cDiag->addRow("Kernel", u.release);
        m_btnGyro = cDiag->addButtonRow("Gyroscope", "Move the tablet during the 1.5-second test",
                                        "Test", [this] { measureGyro(); }, &m_rowGyro);
    }

    void pollHardware()
    {
        m_sampleJob = base::runInThread(
                [] { return sampleHardware(); },
                [this](SampleData d) {
                    m_loading = true;
                    m_tempTiles->setValue(0, d.cpuTemp);
                    m_tempTiles->setValue(1, d.gpuTemp);
                    m_tempTiles->setValue(2, d.boardTemp);
                    m_rowMemory->setSubtitle(d.memory);
                    m_rowUsb->setSubtitle(d.usb);
                    m_rowCpu0->setSubtitle(d.cpu0);
                    m_rowCpu2->setSubtitle(d.cpu2);
                    m_rowCpu5->setSubtitle(d.cpu5);
                    m_rowCpu7->setSubtitle(d.cpu7);
                    m_rowGpuFreq->setSubtitle(d.gpuFreq);
                    m_rowHotspot->setSubtitle(d.hotspot);
                    m_rowCooling->setSubtitle(d.cooling);
                    m_rowGameTouch->setSubtitle(d.touchMode);
                    m_rowGameGpuFloor->setSubtitle(d.gpuFloor);
                    m_rowTouchStats->setSubtitle(d.touchStats);
                    m_rowWakeSource->setSubtitle(d.wakeSource);

                    if (!d.batTitle.empty())
                        m_rowBattery->setTitle(d.batTitle);
                    if (d.hasBatTemp && m_hasBatMeta) {
                        char b[128];
                        std::snprintf(b, sizeof(b), "%.1f °C · %d cycles · Limits %d–%d%%",
                                      d.batTempC, m_batCycles, m_batLow, m_batHigh);
                        m_rowBattery->setSubtitle(b);
                    }
                    if (d.cabc == "0" || d.cabc == "1" || d.cabc == "2" || d.cabc == "3") {
                        int idx = d.cabc[0] - '0';
                        m_cmbCabc->setCurrentIndex(idx);
                        m_rowCabc->setSubtitle("Current · " + kCabcLabels[idx]);
                    }
                    if (d.dt2w == "enabled" || d.dt2w == "disabled")
                        m_swDt2w->setChecked(d.dt2w == "enabled");
                    m_loading = false;
                });
    }

    void syncPowerAndTablet()
    {
        m_loading = true;
        if (auto prof = m_ppd.property<std::string>("ActiveProfile")) {
            int idx = *prof == "power-saver" ? 0 : *prof == "performance" ? 2 : 1;
            m_cmbProfile->setCurrentIndex(idx);
            m_rowGameProfile->setSubtitle(kProfileLabels[idx]);
        }
        if (auto ab = m_tablet.property<bool>("autoBrightness"))
            m_swAutoBright->setChecked(*ab);
        if (auto ar = m_tablet.property<bool>("autoRotate"))
            m_swAutoRotate->setChecked(*ar);
        if (auto nl = m_nightLight.property<bool>("enabled"))
            m_swNightLight->setChecked(*nl);
        m_loading = false;
    }

    void refreshBattery()
    {
        m_batJob = base::runInThread(
                [] { return runProcess({"/usr/bin/lapis-charge", "status"}); },
                [this](CmdResult r) {
                    if (!r.ok()) {
                        m_rowBattery->setTitle("Battery unavailable");
                        return;
                    }
                    m_loading = true;
                    const int cap = jsonInt(r.out, "capacity", -1);
                    const std::string st = jsonString(r.out, "status", "Unknown");
                    const double tempC = jsonDouble(r.out, "temp_c", 0.0);
                    const double watts = jsonDouble(r.out, "power_watts", 0.0);
                    m_batCycles = jsonInt(r.out, "cycle_count", 0);
                    m_batLow = jsonInt(r.out, "charge_control_start_threshold", 95);
                    m_batHigh = jsonInt(r.out, "charge_control_end_threshold", 100);
                    m_hasBatMeta = true;

                    if (cap >= 0) {
                        char tb[96];
                        if (std::fabs(watts) >= 0.1)
                            std::snprintf(tb, sizeof(tb), "%d%% · %s · %.1f W", cap, st.c_str(), std::fabs(watts));
                        else
                            std::snprintf(tb, sizeof(tb), "%d%% · %s", cap, st.c_str());
                        m_rowBattery->setTitle(tb);
                    }
                    char sb[128];
                    std::snprintf(sb, sizeof(sb), "%.1f °C · %d cycles · Limits %d–%d%%",
                                  tempC, m_batCycles, m_batLow, m_batHigh);
                    m_rowBattery->setSubtitle(sb);

                    const int full = jsonInt(r.out, "charge_full", 0);
                    const int design = jsonInt(r.out, "charge_full_design", 0);
                    const double pct = jsonDouble(r.out, "full_to_design_percent", 0.0);
                    const int soh = jsonInt(r.out, "state_of_health", -1);
                    std::string health;
                    if (full > 0 && design > 0) {
                        char hb[128];
                        std::snprintf(hb, sizeof(hb), "%d of %d mAh (%.1f%%)", full / 1000, design / 1000, pct);
                        health = hb;
                    }
                    if (soh >= 0) {
                        if (!health.empty()) health += " · ";
                        health += "Firmware health estimate " + std::to_string(soh) + "%";
                    }
                    m_rowHealth->setSubtitle(health.empty() ? "Unavailable" : health);

                    const int presetIdx = m_batHigh <= 82 ? 0 : m_batHigh <= 88 ? 1 : m_batHigh <= 97 ? 2 : 3;
                    m_cmbCharge->setCurrentIndex(presetIdx);
                    m_loading = false;
                });
    }

    void applyChargePreset(int idx)
    {
        runModify({"pkexec", "/usr/bin/lapis-charge", "preset", kChargePresets[idx], "--save"},
                  "Charging limit updated", [this] { refreshBattery(); });
    }

    void runModify(std::vector<std::string> argv, std::string okMsg, std::function<void()> extra = {})
    {
        m_cmdJob = base::runInThread(
                [argv = std::move(argv)] { return runProcess(argv); },
                [this, okMsg = std::move(okMsg), extra = std::move(extra)](CmdResult r) {
                    if (r.ok())
                        showToast(okMsg);
                    else
                        showToast(r.err.empty() ? "Command failed" : r.err);
                    pollHardware();
                    if (extra)
                        extra();
                });
    }

    void toggleGameMode()
    {
        if (!m_gameActive) {
            auto reply = m_ppd.call("HoldProfile", std::string("performance"),
                                    std::string("Lapis Game Mode"), std::string("page.lapis.Control"));
            if (auto cookie = reply.value<uint32_t>()) {
                m_gameCookie = *cookie;
                m_gameActive = true;
                const char* rt = std::getenv("XDG_RUNTIME_DIR");
                if (rt) {
                    std::string p = std::string(rt) + "/lapis-game.lock";
                    m_gameLockFd = open(p.c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0644);
                    if (m_gameLockFd >= 0 && flock(m_gameLockFd, LOCK_EX | LOCK_NB) != 0) {
                        close(m_gameLockFd);
                        m_gameLockFd = -1;
                    }
                }
                if (auto ic = m_screenSaver.call("Inhibit", std::string("page.lapis.Control"),
                                                 std::string("Lapis Game Mode")).value<uint32_t>()) {
                    m_inhibitCookie = *ic;
                }
                m_btnGame->setText("End");
                m_rowGame->setSubtitle("Active · Performance profile & gaming touch held");
                m_rowGameAwake->setSubtitle(m_inhibitCookie ? "Requested" : "Unavailable");
                syncPowerAndTablet();
                showToast("Game Mode started");
            } else {
                showToast("Performance profile unavailable");
            }
        } else {
            stopGameMode();
            syncPowerAndTablet();
            showToast("Game Mode ended");
        }
    }

    void stopGameMode()
    {
        if (!m_gameActive)
            return;
        m_gameActive = false;
        if (m_gameCookie) {
            m_ppd.send("ReleaseProfile", m_gameCookie);
            m_gameCookie = 0;
        }
        if (m_inhibitCookie) {
            m_screenSaver.send("UnInhibit", m_inhibitCookie);
            m_inhibitCookie = 0;
        }
        if (m_gameLockFd >= 0) {
            close(m_gameLockFd);
            m_gameLockFd = -1;
        }
        if (m_btnGame)
            m_btnGame->setText("Start");
        if (m_rowGame)
            m_rowGame->setSubtitle("Request performance, gaming touch, and an awake display");
        if (m_rowGameAwake)
            m_rowGameAwake->setSubtitle("Off");
    }

    void measureGyro()
    {
        m_rowGyro->setSubtitle("Measuring motion (1.5s)…");
        m_gyroJob = base::runInThread(
                [] { return runProcess({"timeout", "8", "/usr/bin/lapis-gyro"}); },
                [this](CmdResult r) {
                    if (!r.ok()) {
                        m_rowGyro->setSubtitle("Measurement failed");
                        showToast(r.err.empty() ? "Gyroscope test failed" : r.err);
                        return;
                    }
                    std::istringstream iss(r.out);
                    std::string line;
                    int n = 0;
                    double mx = 0, my = 0, mz = 0;
                    while (std::getline(iss, line)) {
                        double t, x, y, z;
                        if (std::sscanf(line.c_str(), "%lf %lf %lf %lf", &t, &x, &y, &z) == 4) {
                            mx = std::max(mx, std::fabs(x));
                            my = std::max(my, std::fabs(y));
                            mz = std::max(mz, std::fabs(z));
                            ++n;
                        }
                    }
                    if (n > 0) {
                        char b[96];
                        std::snprintf(b, sizeof(b), "%d samples · Raw peaks X %.3f  Y %.3f  Z %.3f", n, mx, my, mz);
                        m_rowGyro->setSubtitle(b);
                    } else {
                        m_rowGyro->setSubtitle("No valid samples");
                    }
                });
    }

    base::dbus::Proxy m_ppd;
    base::dbus::Proxy m_screenSaver;
    base::dbus::Proxy m_tablet;
    base::dbus::Proxy m_nightLight;
    base::Timer m_pollTimer;
    base::Job m_sampleJob, m_batJob, m_cmdJob, m_gyroJob;
    bool m_loading = true;

    bool m_hasBatMeta = false;
    int m_batCycles = 0, m_batLow = 95, m_batHigh = 100;

    bool m_gameActive = false;
    uint32_t m_gameCookie = 0;
    uint32_t m_inhibitCookie = 0;
    int m_gameLockFd = -1;

    MetricTilesRow* m_tempTiles = nullptr;
    RowComboBox* m_cmbProfile = nullptr;
    ListRow* m_rowMemory = nullptr;
    ListRow* m_rowUsb = nullptr;
    ListRow* m_rowBattery = nullptr;
    Button* m_btnBatRefresh = nullptr;
    RowComboBox* m_cmbCharge = nullptr;
    ListRow* m_rowHealth = nullptr;

    ListRow* m_rowGame = nullptr;
    Button* m_btnGame = nullptr;
    ListRow* m_rowGameProfile = nullptr;
    ListRow* m_rowGameAwake = nullptr;
    ListRow* m_rowGameTouch = nullptr;
    ListRow* m_rowGameGpuFloor = nullptr;
    ListRow* m_rowCpu0 = nullptr;
    ListRow* m_rowCpu2 = nullptr;
    ListRow* m_rowCpu5 = nullptr;
    ListRow* m_rowCpu7 = nullptr;
    ListRow* m_rowGpuFreq = nullptr;
    ListRow* m_rowHotspot = nullptr;
    ListRow* m_rowCooling = nullptr;

    ListRow* m_rowCabc = nullptr;
    RowComboBox* m_cmbCabc = nullptr;
    Switch* m_swDt2w = nullptr;
    Switch* m_swAutoBright = nullptr;
    Switch* m_swAutoRotate = nullptr;
    Switch* m_swNightLight = nullptr;

    ListRow* m_rowTouchStats = nullptr;
    ListRow* m_rowWakeSource = nullptr;
    ListRow* m_rowGyro = nullptr;
    Button* m_btnGyro = nullptr;
};

} // namespace

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setApplicationId("page.lapis.Control");

    base::dbus::Connection* sessionBus = app.sessionBus();
    base::dbus::Connection* systemBus = base::dbus::Connection::system(base::EventLoop::current());

    Window window;
    window.setTitle("Lapis Control Center");
    window.setMinimumSize({720, 520});
    window.resize({920, 700});
    window.setContentView(std::make_unique<LapisControlRoot>(&window, sessionBus, systemBus));
    window.show();
    return app.run();
}
