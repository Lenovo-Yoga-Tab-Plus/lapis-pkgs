// SPDX-License-Identifier: GPL-3.0-or-later
// Dolby Atmos Settings — Native CutefishToolkit port for Lenovo Yoga Tab Plus (TB520FU).

#include "lapis_ui.h"

#include <deque>
#include <map>

using namespace lapis::ui;

namespace {

const std::vector<std::pair<std::string, std::string>> kProfiles = {
        {"dynamic", "Dynamic"}, {"movie", "Movie"}, {"music", "Music"},
        {"game", "Game"},       {"voice", "Voice"}, {"spatial", "Spatial"},
};

const std::vector<std::pair<std::string, std::string>> kPresets = {
        {"flat", "Flat"},         {"rock", "Rock"},           {"jazz", "Jazz"},
        {"pop", "Pop"},           {"classical", "Classical"}, {"hiphop", "Hip-Hop"},
        {"blues", "Blues"},       {"electronic", "Electronic"}, {"metal", "Metal"},
        {"acoustic", "Acoustic"}, {"bass", "Bass"},           {"beats", "Beats"},
        {"clear", "Clear"},       {"deep", "Deep"},           {"dubstep", "Dubstep"},
        {"hardstyle", "Hardstyle"}, {"movie", "Movie"},       {"rb", "R&B"},
        {"vocal", "Vocal"},
};

const std::vector<std::pair<std::string, std::string>> kIeq = {
        {"auto", "Profile default"}, {"off", "Off"}, {"balanced", "Balanced"},
        {"detailed", "Detailed"},    {"warm", "Warm"},
};

const std::vector<std::pair<std::string, std::string>> kVbass = {
        {"auto", "Profile default"}, {"0", "Off"},    {"30", "Subtle"},
        {"55", "Standard"},          {"80", "Deep"},  {"100", "Maximum"},
};

const std::vector<std::pair<std::string, std::string>> kDialog = {
        {"auto", "Profile default"}, {"0", "Off"},          {"4", "Low (+1 dB)"},
        {"8", "Medium (+2 dB)"},     {"12", "High (+3 dB)"}, {"16", "Maximum (+4 dB)"},
};

const std::vector<std::pair<std::string, std::string>> kSurround = {
        {"auto", "Profile default"}, {"0", "Off"},           {"48", "Subtle"},
        {"96", "Movie / Game"},      {"144", "Spatial"},     {"224", "Maximum"},
};

const std::vector<std::pair<std::string, std::string>> kLeveler = {
        {"auto", "Profile default"}, {"off", "Off"}, {"low", "Low"},
        {"medium", "Medium"},        {"high", "High"},
};

std::vector<std::string> labelsOf(const std::vector<std::pair<std::string, std::string>>& opts)
{
    std::vector<std::string> out;
    out.reserve(opts.size());
    for (const auto& [k, lbl] : opts)
        out.push_back(lbl);
    return out;
}

int indexOfKey(const std::vector<std::pair<std::string, std::string>>& opts, const std::string& val)
{
    std::string target = val.empty() ? "auto" : val;
    for (int i = 0; i < int(opts.size()); ++i) {
        if (opts[i].first == target)
            return i;
    }
    try {
        int num = std::stoi(target);
        int bestIdx = 0, bestDist = 1000000;
        for (int i = 0; i < int(opts.size()); ++i) {
            if (opts[i].first == "auto")
                continue;
            int d = std::abs(std::stoi(opts[i].first) - num);
            if (d < bestDist) {
                bestDist = d;
                bestIdx = i;
            }
        }
        return bestIdx;
    } catch (...) {
        return 0;
    }
}

struct DolbyState {
    bool enabled = false;
    std::string engine;
    std::string profile = "dynamic";
    std::string endpoint = "speaker";
    std::string preset = "flat";
    std::string ieq = "auto";
    int bassLevel = 0;
    int bassCurve = 0;
    int midLevel = 0;
    int trebleLevel = 0;
    std::string vbassLevel = "auto";
    std::string dialogLevel = "auto";
    std::string surroundLevel = "auto";
    std::string leveler = "auto";
    bool volmaxOn = true;
    int externalGain = 3;
    int bypassGain = 0;
    std::string node, playback, mix, volmax;
};

DolbyState parseDolbyStatus(const std::string& text)
{
    DolbyState s;
    std::istringstream iss(text);
    std::string line;
    bool first = true;
    while (std::getline(iss, line)) {
        line = trim(line);
        if (line.empty())
            continue;
        if (first) {
            first = false;
            s.enabled = (line == "on");
            continue;
        }
        auto eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        auto toInt = [&](int lo, int hi, int fb) {
            try { return std::clamp(std::stoi(v), lo, hi); } catch (...) { return fb; }
        };
        if (k == "engine") s.engine = v;
        else if (k == "profile") s.profile = v;
        else if (k == "endpoint") s.endpoint = v;
        else if (k == "preset") s.preset = v;
        else if (k == "ieq") s.ieq = v;
        else if (k == "bass_level") s.bassLevel = toInt(0, 100, 0);
        else if (k == "bass_curve") s.bassCurve = toInt(0, 2, 0);
        else if (k == "mid_level") s.midLevel = toInt(0, 100, 0);
        else if (k == "treble_level") s.trebleLevel = toInt(0, 100, 0);
        else if (k == "vbass_level") s.vbassLevel = v;
        else if (k == "dialog_level") s.dialogLevel = v;
        else if (k == "surround_level") s.surroundLevel = v;
        else if (k == "leveler") s.leveler = v;
        else if (k == "volmax_on") s.volmaxOn = (v == "on" || v == "true" || v == "1");
        else if (k == "external_gain") s.externalGain = toInt(0, 6, 0);
        else if (k == "bypass_gain") s.bypassGain = toInt(0, 6, 0);
        else if (k == "node") s.node = v;
        else if (k == "playback") s.playback = v;
        else if (k == "mix") s.mix = v;
        else if (k == "volmax") s.volmax = v;
    }
    return s;
}

std::string routingDescription(const DolbyState& s)
{
    std::string where = s.endpoint == "headphone" ? "Headphones"
                        : s.endpoint == "other"   ? "External / Bluetooth"
                                                  : "Speakers";
    if (s.engine == "stock") where += " (Stock Dolby DAP)";
    else if (s.engine == "pipewire") where += " (PipeWire DSP)";

    std::string path;
    if (s.node.empty())
        path = "Dolby filter is not loaded.";
    else if (s.playback.empty())
        path = "Dolby filter is not linked to an output.";
    else
        path = s.enabled ? "Audio is going through the Dolby filter." : "Filter linked, effect bypassed.";

    std::string boost;
    if (!s.node.empty() && !s.volmax.empty()) {
        try {
            double db = std::stod(s.volmax);
            char b[32];
            std::snprintf(b, sizeof(b), " (%.1f dB boost)", db);
            boost = b;
        } catch (...) {}
    }
    return where + " · " + path + boost;
}

class DolbyRoot : public ShellRoot
{
public:
    explicit DolbyRoot(Window* win)
        : ShellRoot(win, "Dolby Atmos", true)
        , m_pollTimer(base::EventLoop::current())
        , m_toneDebounce(base::EventLoop::current())
    {
        buildPages();

        m_toneDebounce.setSingleShot(true);
        m_toneDebounce.setInterval(std::chrono::milliseconds(160));
        m_toneDebounce.onTimeout = [this] { flushTones(); };

        refreshStatus();

        m_pollTimer.setSingleShot(false);
        m_pollTimer.setInterval(std::chrono::milliseconds(2000));
        m_pollTimer.onTimeout = [this] {
            if (!m_busy && m_pendingTones.empty())
                refreshStatus();
        };
        m_pollTimer.start();
    }

    ~DolbyRoot() override
    {
        m_pollTimer.stop();
        m_toneDebounce.stop();
    }

private:
    void buildPages()
    {
        // Page 1: Sound & Tone
        PageColumn* pMain = addPage("Sound & Tone", accent::blue, "sound.svg");
        pMain->addSection("Effect", "On and off crossfade the filter live without restarting PipeWire.");
        auto* cEff = pMain->addCard();
        m_swEnabled = cEff->addSwitchRow("Dolby Atmos", "Reading current state…", [this](bool on) {
            if (!m_loading)
                enqueue({"/usr/bin/lapis-dolby", on ? "on" : "off"});
        }, &m_rowEnabled);
        m_rowStatus = cEff->addRow("Audio Path", "Checking the audio path…");
        m_cmbProfile = cEff->addComboRow("Profile", "Dynamic, Movie, Music, Game, Voice, and Spatial",
                                         labelsOf(kProfiles), [this](int idx) {
                                             if (!m_loading && idx >= 0 && idx < int(kProfiles.size()))
                                                 enqueue({"/usr/bin/lapis-dolby", "profile", kProfiles[idx].first});
                                         });

        pMain->addSection("Equalizer", "Stock Dolby Intelligent EQ and Lunaris 20-band EQ presets, saved per output.");
        auto* cEq = pMain->addCard();
        m_cmbIeq = cEq->addComboRow("Intelligent EQ", "Stock TB520FU tonal target (Balanced, Detailed, or Warm)",
                                    labelsOf(kIeq), [this](int idx) {
                                        if (!m_loading && idx >= 0 && idx < int(kIeq.size()))
                                            enqueue({"/usr/bin/lapis-dolby", "ieq", kIeq[idx].first});
                                    });
        m_cmbPreset = cEq->addComboRow("Graphic EQ Preset", "20-band graphic EQ curve",
                                       labelsOf(kPresets), [this](int idx) {
                                           if (!m_loading && idx >= 0 && idx < int(kPresets.size()))
                                               enqueue({"/usr/bin/lapis-dolby", "preset", kPresets[idx].first});
                                       });

        pMain->addSection("Tone", "Bass, Mid, and Treble boost sliders updated live.");
        auto* cTone = pMain->addCard();
        auto pctFmt = [](double v) { return std::to_string(int(std::lround(v))); };
        m_slBass = cTone->addSliderRow("Bass", "Low-frequency boost (0–100)", 0, 100, 1, 0, pctFmt,
                                       [this](double v) { scheduleTone("bass", int(std::lround(v))); });
        m_cmbBassCurve = cTone->addComboRow("Bass Curve", "Shapes how Bass distributes gain across low frequencies",
                                            {"Balanced", "Deep", "Wide"}, [this](int idx) {
                                                if (!m_loading && idx >= 0 && idx <= 2)
                                                    enqueue({"/usr/bin/lapis-dolby", "tone", "curve", std::to_string(idx)});
                                            });
        m_slMid = cTone->addSliderRow("Mid", "Mid-range boost (0–100)", 0, 100, 1, 0, pctFmt,
                                      [this](double v) { scheduleTone("mid", int(std::lround(v))); });
        m_slTreble = cTone->addSliderRow("Treble", "High-frequency boost (0–100)", 0, 100, 1, 0, pctFmt,
                                         [this](double v) { scheduleTone("treble", int(std::lround(v))); });

        // Page 2: Enhancements
        PageColumn* pEnh = addPage("Enhancements", accent::purple, "appearance.svg");
        pEnh->addSection("Spatial & Dynamics",
                         "Override Virtual Bass, speech clarity, surround virtualizer, and loudness boost.");
        auto* cEnh = pEnh->addCard();
        m_cmbVbass = cEnh->addComboRow("Virtual Bass", "Psychoacoustic sub-bass harmonics (35–140 Hz)",
                                       labelsOf(kVbass), [this](int idx) {
                                           if (!m_loading && idx >= 0 && idx < int(kVbass.size()))
                                               enqueue({"/usr/bin/lapis-dolby", "vbass", kVbass[idx].first});
                                       });
        m_cmbDialog = cEnh->addComboRow("Dialogue Enhancer", "Speech presence (2.5 kHz) with low-mid clarity trim",
                                        labelsOf(kDialog), [this](int idx) {
                                            if (!m_loading && idx >= 0 && idx < int(kDialog.size()))
                                                enqueue({"/usr/bin/lapis-dolby", "dialog", kDialog[idx].first});
                                        });
        m_cmbSurround = cEnh->addComboRow("Surround Virtualizer", "Auto keeps external outputs and Bluetooth in stereo",
                                          labelsOf(kSurround), [this](int idx) {
                                              if (!m_loading && idx >= 0 && idx < int(kSurround.size()))
                                                  enqueue({"/usr/bin/lapis-dolby", "surround", kSurround[idx].first});
                                          });
        m_cmbLeveler = cEnh->addComboRow("Volume Leveler", "2-band RMS dynamics for clear dialogue and smooth peaks",
                                         labelsOf(kLeveler), [this](int idx) {
                                             if (!m_loading && idx >= 0 && idx < int(kLeveler.size()))
                                                 enqueue({"/usr/bin/lapis-dolby", "leveler", kLeveler[idx].first});
                                         });

        std::vector<std::string> dbLabels = {"No boost", "+1 dB", "+2 dB", "+3 dB", "+4 dB", "+5 dB", "+6 dB"};
        m_swVolmax = cEnh->addSwitchRow("Volume Boost", "Apply profile loudness gain ahead of clip-guard limiter",
                                        [this](bool on) {
                                            if (!m_loading)
                                                enqueue({"/usr/bin/lapis-dolby", "volmax", on ? "on" : "off"});
                                        });
        m_cmbExtGain = cEnh->addComboRow("External Volume Boost", "Used when Dolby & Volume Boost are on without leveling",
                                         dbLabels, [this](int idx) {
                                             if (!m_loading && idx >= 0 && idx <= 6)
                                                 enqueue({"/usr/bin/lapis-dolby", "external-gain", std::to_string(idx)});
                                         });
        m_cmbBypassGain = cEnh->addComboRow("Volume With Dolby Off", "Gain for this output while peak limiter stays active",
                                            dbLabels, [this](int idx) {
                                                if (!m_loading && idx >= 0 && idx <= 6)
                                                    enqueue({"/usr/bin/lapis-dolby", "bypass-gain", std::to_string(idx)});
                                            });

        pEnh->addSection("Reset");
        auto* cReset = pEnh->addCard();
        cReset->addButtonRow("Reset Current Output",
                             "Restore Dynamic profile, Flat EQ, and default enhancements for this output",
                             "Reset", [this] {
                                 m_pendingTones.clear();
                                 m_toneDebounce.stop();
                                 enqueue({"/usr/bin/lapis-dolby", "reset"}, "Output reset to defaults");
                             });
    }

    void scheduleTone(const std::string& band, int val)
    {
        if (m_loading)
            return;
        m_pendingTones[band] = val;
        m_toneDebounce.start();
    }

    void flushTones()
    {
        for (const auto& [band, val] : m_pendingTones)
            m_queue.push_back({{"/usr/bin/lapis-dolby", "tone", band, std::to_string(val)}, ""});
        m_pendingTones.clear();
        drainQueue();
    }

    void enqueue(std::vector<std::string> argv, std::string toastMsg = {})
    {
        m_queue.push_back({std::move(argv), std::move(toastMsg)});
        drainQueue();
    }

    void drainQueue()
    {
        if (m_busy || m_queue.empty())
            return;
        auto item = std::move(m_queue.front());
        m_queue.pop_front();
        m_busy = true;
        m_cmdJob = base::runInThread(
                [argv = std::move(item.first)] { return runProcess(argv); },
                [this, msg = std::move(item.second)](CmdResult r) {
                    m_busy = false;
                    if (!r.ok())
                        showToast(r.err.empty() ? "lapis-dolby failed" : r.err);
                    else if (!msg.empty())
                        showToast(msg);
                    if (!m_queue.empty())
                        drainQueue();
                    else
                        refreshStatus();
                });
    }

    void refreshStatus()
    {
        m_statusJob = base::runInThread(
                [] { return runProcess({"/usr/bin/lapis-dolby", "status"}); },
                [this](CmdResult r) {
                    if (!r.ok()) {
                        m_rowStatus->setSubtitle("lapis-dolby status unavailable");
                        return;
                    }
                    const DolbyState s = parseDolbyStatus(r.out);
                    m_loading = true;
                    m_swEnabled->setChecked(s.enabled);
                    m_rowEnabled->setSubtitle(s.enabled ? "Active" : "Bypassed");
                    m_rowStatus->setTitle(kProfiles[indexOfKey(kProfiles, s.profile)].second);
                    m_rowStatus->setSubtitle(routingDescription(s));
                    m_cmbProfile->setCurrentIndex(indexOfKey(kProfiles, s.profile));
                    m_cmbIeq->setCurrentIndex(indexOfKey(kIeq, s.ieq));
                    m_cmbPreset->setCurrentIndex(indexOfKey(kPresets, s.preset));
                    if (!m_slBass.slider->isPressed()) m_slBass.setValue(s.bassLevel);
                    m_cmbBassCurve->setCurrentIndex(std::clamp(s.bassCurve, 0, 2));
                    if (!m_slMid.slider->isPressed()) m_slMid.setValue(s.midLevel);
                    if (!m_slTreble.slider->isPressed()) m_slTreble.setValue(s.trebleLevel);
                    m_cmbVbass->setCurrentIndex(indexOfKey(kVbass, s.vbassLevel));
                    m_cmbDialog->setCurrentIndex(indexOfKey(kDialog, s.dialogLevel));
                    m_cmbSurround->setCurrentIndex(indexOfKey(kSurround, s.surroundLevel));
                    m_cmbLeveler->setCurrentIndex(indexOfKey(kLeveler, s.leveler));
                    m_swVolmax->setChecked(s.volmaxOn);
                    m_cmbExtGain->setCurrentIndex(std::clamp(s.externalGain, 0, 6));
                    m_cmbBypassGain->setCurrentIndex(std::clamp(s.bypassGain, 0, 6));
                    m_loading = false;
                });
    }

    base::Timer m_pollTimer;
    base::Timer m_toneDebounce;
    base::Job m_statusJob;
    base::Job m_cmdJob;
    std::deque<std::pair<std::vector<std::string>, std::string>> m_queue;
    std::map<std::string, int> m_pendingTones;
    bool m_busy = false;
    bool m_loading = true;

    ListRow* m_rowEnabled = nullptr;
    Switch* m_swEnabled = nullptr;
    ListRow* m_rowStatus = nullptr;
    RowComboBox* m_cmbProfile = nullptr;
    RowComboBox* m_cmbIeq = nullptr;
    RowComboBox* m_cmbPreset = nullptr;
    Card::SliderHandle m_slBass;
    RowComboBox* m_cmbBassCurve = nullptr;
    Card::SliderHandle m_slMid;
    Card::SliderHandle m_slTreble;
    RowComboBox* m_cmbVbass = nullptr;
    RowComboBox* m_cmbDialog = nullptr;
    RowComboBox* m_cmbSurround = nullptr;
    RowComboBox* m_cmbLeveler = nullptr;
    Switch* m_swVolmax = nullptr;
    RowComboBox* m_cmbExtGain = nullptr;
    RowComboBox* m_cmbBypassGain = nullptr;
};

} // namespace

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setApplicationId("page.lapis.Dolby");

    Window window;
    window.setTitle("Dolby");
    window.setMinimumSize({720, 520});
    window.resize({900, 700});
    window.setContentView(std::make_unique<DolbyRoot>(&window));
    window.show();
    return app.run();
}
