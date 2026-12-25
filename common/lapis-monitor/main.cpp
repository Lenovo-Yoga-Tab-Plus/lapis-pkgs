// SPDX-License-Identifier: GPL-3.0-or-later
#include "metrics.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/file.h>
#include "base/event_loop.h"
#include "base/process.h"
#include "base/settings.h"
#include "base/timer.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/event.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/status_item.h"
#include "ui/theme.h"
#include "ui/view.h"

using namespace cutefish;
using namespace cutefish::ui;
using namespace monitor;

namespace {
std::string value(int n, const char* unit)
{
    return n < 0 ? "—" : std::to_string(n) + unit;
}

std::string decimal(double n)
{
    char buf[48];
    std::snprintf(buf, sizeof buf, "%.1f", n);
    return buf;
}

std::string sizeText(Count used, Count total)
{
    return total ? decimal(used / 1048576.0) + " / " + decimal(total / 1048576.0) + " GiB" : "—";
}

std::string rate(double n)
{
    if (n < 0) return "—";
    if (n >= 1048576) return decimal(n / 1048576) + " MiB/s";
    return decimal(n / 1024) + " KiB/s";
}

void graph(Painter& p, const std::deque<int>& history, RectF r, Color color)
{
    double step = r.width / 30;
    double x = r.x + (30 - history.size()) * step;
    for (int v : history) {
        if (v >= 0) {
            double h = std::max(1.0, r.height * v / 100);
            p.fillRoundedRect({x, r.y + r.height - h, step * .76, h}, step * .25, color);
        }
        x += step;
    }
}

struct Prefs {
    bool compact = false;
    bool cpu = true;
    bool ram = true;
    bool temp = true;
    bool gpu = false;
    bool battery = false;
    bool net = false;
    int interval = 2;
    std::string style = "text";
};

Prefs loadPrefs(base::Settings& settings)
{
    Prefs prefs;
    prefs.compact = settings.boolValue("compact", false);
    prefs.cpu = settings.boolValue("showCpu", true);
    prefs.ram = settings.boolValue("showRam", true);
    prefs.temp = settings.boolValue("showTemp", true);
    prefs.gpu = settings.boolValue("showGpu", false);
    prefs.battery = settings.boolValue("showBattery", false);
    prefs.net = settings.boolValue("showNet", false);
    prefs.interval = int(settings.intValue("interval", 2));
    if (prefs.interval != 1 && prefs.interval != 5)
        prefs.interval = 2;
    prefs.style = settings.stringValue("style", "text");
    if (prefs.style != "icon" && prefs.style != "both")
        prefs.style = "text";
    if (!prefs.cpu && !prefs.ram && !prefs.temp && !prefs.gpu && !prefs.battery && !prefs.net)
        prefs.cpu = true;
    return prefs;
}

std::string netText(double bytesPerSecond)
{
    if (bytesPerSecond < 0) return "—";
    if (bytesPerSecond >= 1048576) return decimal(bytesPerSecond / 1048576) + "M";
    return decimal(bytesPerSecond / 1024) + "K";
}

void registerMonitorGlyphs()
{
    Icon::registerGlyph("mon-cpu",
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'>"
        "<rect x='4' y='4' width='8' height='8' rx='1.5' fill='none' stroke='black' stroke-width='1.4'/>"
        "<path d='M6 1.5v2M10 1.5v2M6 12.5v2M10 12.5v2M1.5 6h2M1.5 10h2M12.5 6h2M12.5 10h2' "
        "stroke='black' stroke-width='1.4' stroke-linecap='round'/></svg>");
    Icon::registerGlyph("mon-ram",
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'>"
        "<rect x='1.5' y='4.5' width='13' height='7' rx='1.2' fill='none' stroke='black' stroke-width='1.4'/>"
        "<path d='M4 7v2M6.5 7v2M9 7v2M11.5 7v2' stroke='black' stroke-width='1.3' stroke-linecap='round'/></svg>");
    Icon::registerGlyph("mon-temp",
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'>"
        "<path d='M6.2 9.2V3.6a1.8 1.8 0 1 1 3.6 0v5.6a2.8 2.8 0 1 1-3.6 0z' fill='none' stroke='black' stroke-width='1.4'/>"
        "<circle cx='8' cy='11.4' r='1.3' fill='black'/></svg>");
    Icon::registerGlyph("mon-gpu",
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'>"
        "<rect x='1.5' y='3.5' width='13' height='9' rx='1.4' fill='none' stroke='black' stroke-width='1.4'/>"
        "<path d='M4 8h8' stroke='black' stroke-width='1.4' stroke-linecap='round'/></svg>");
    Icon::registerGlyph("mon-battery",
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'>"
        "<rect x='1.5' y='4.5' width='11' height='7' rx='1.2' fill='none' stroke='black' stroke-width='1.4'/>"
        "<rect x='13' y='6.5' width='1.6' height='3' rx='0.4' fill='black'/>"
        "<rect x='3' y='6' width='6' height='4' rx='0.6' fill='black'/></svg>");
    Icon::registerGlyph("mon-net",
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'>"
        "<path d='M8 2.5v8M5 7.5 8 10.5 11 7.5M3 13h10' fill='none' stroke='black' stroke-width='1.4' "
        "stroke-linecap='round' stroke-linejoin='round'/></svg>");
}

class Indicator : public View {
    StatusItem& item;
    const Monitor& data;
    Prefs prefs;
    Label *cpu, *ram, *temp, *gpu, *battery, *net;
    Icon *cpuIcon, *ramIcon, *tempIcon, *gpuIcon, *batteryIcon, *netIcon;
    bool pressed = false;
public:
    std::function<void()> toggle;
    Indicator(StatusItem& bar, const Monitor& m) : item(bar), data(m)
    {
        cpu = addChild<Label>();
        ram = addChild<Label>();
        temp = addChild<Label>();
        gpu = addChild<Label>();
        battery = addChild<Label>();
        net = addChild<Label>();
        cpuIcon = addChild<Icon>("mon-cpu", 16);
        ramIcon = addChild<Icon>("mon-ram", 16);
        tempIcon = addChild<Icon>("mon-temp", 16);
        gpuIcon = addChild<Icon>("mon-gpu", 16);
        batteryIcon = addChild<Icon>("mon-battery", 16);
        netIcon = addChild<Icon>("mon-net", 16);
        for (auto label : labels()) {
            label->setFontSize(13);
            label->setWeight(550);
            label->setFontFeatures({{"tnum", 1}});
            label->setVerticallyCentered(true);
        }
        refresh();
    }
    void setPrefs(const Prefs& next)
    {
        prefs = next;
        refresh();
        requestLayout();
    }
    double preferredWidth() const
    {
        if (prefs.compact) return prefs.style == "icon" ? 64 : 78;
        double width = 8;
        auto add = [&](bool on, double textWidth) {
            if (!on) return;
            if (prefs.style == "icon") width += 62;
            else if (prefs.style == "both") width += textWidth + 20;
            else width += textWidth;
        };
        add(prefs.cpu, 74);
        add(prefs.ram, 76);
        add(prefs.temp, 52);
        add(prefs.gpu, 78);
        add(prefs.battery, 52);
        add(prefs.net, 64);
        return width;
    }
    void refresh()
    {
        const bool valuesOnly = prefs.style == "icon";
        cpu->setText(valuesOnly ? value(data.cpu, "%") : "CPU " + value(data.cpu, "%"));
        ram->setText(valuesOnly ? value(data.ram.percent(), "%") : "RAM " + value(data.ram.percent(), "%"));
        temp->setText(value(data.hottest, "°C"));
        gpu->setText(data.gpuMHz < 0 ? "—" : (valuesOnly ? std::to_string(data.gpuMHz) : "GPU " + std::to_string(data.gpuMHz)));
        battery->setText(value(data.battery, "%"));
        net->setText(netText(data.down));
        for (auto label : labels()) label->setColor(item.foregroundColor());
        for (auto icon : icons()) icon->setColor(item.foregroundColor());
        requestPaint();
    }
    bool acceptsPointer() const override { return true; }
    void pointerPress(const PointerEvent& e) override { pressed = e.button == MouseButton::Left; }
    void pointerRelease(const PointerEvent& e) override
    {
        if (std::exchange(pressed, false) && localRect().contains(e.position)) toggle();
    }
    void layout() override
    {
        const double h = geometry().height;
        const double limit = geometry().width;
        const bool showIcon = prefs.style != "text";
        const bool showText = true;
        for (auto label : labels()) label->setVisible(false);
        for (auto icon : icons()) icon->setVisible(false);
        double x = 4;
        auto place = [&](Icon* icon, Label* label, bool wanted, double textWidth) {
            if (!wanted) return;
            const double width = prefs.style == "icon" ? 62 : prefs.style == "both" ? textWidth + 20 : textWidth;
            if (x + width > limit + 1) return;
            if (showIcon) {
                icon->setVisible(true);
                icon->setGeometry({x, (h - 16) / 2, 16, 16});
            }
            if (showText) {
                label->setVisible(true);
                label->setGeometry({x + (showIcon ? 18 : 0), 0, showIcon && prefs.style == "icon" ? 42 : textWidth, h});
            }
            x += width;
        };
        if (prefs.compact) {
            Icon* onlyIcon = prefs.cpu ? cpuIcon : prefs.ram ? ramIcon : prefs.temp ? tempIcon
                    : prefs.gpu ? gpuIcon : prefs.battery ? batteryIcon : netIcon;
            Label* only = prefs.cpu ? cpu : prefs.ram ? ram : prefs.temp ? temp
                    : prefs.gpu ? gpu : prefs.battery ? battery : net;
            if (showIcon) {
                onlyIcon->setVisible(true);
                onlyIcon->setGeometry({4, (h - 16) / 2, 16, 16});
            }
            if (showText) {
                only->setVisible(true);
                only->setGeometry({showIcon ? 22 : 3, 0, std::max(0.0, limit - (showIcon ? 25 : 6)), h});
            }
            return;
        }
        place(cpuIcon, cpu, prefs.cpu, 74);
        place(ramIcon, ram, prefs.ram, 76);
        place(tempIcon, temp, prefs.temp, 52);
        place(gpuIcon, gpu, prefs.gpu, 78);
        place(batteryIcon, battery, prefs.battery, 52);
        place(netIcon, net, prefs.net, 64);
    }
    void paint(Painter& p) override
    {
        if (prefs.compact) return;
        auto divider = item.foregroundColor().withAlpha(.26);
        bool first = true;
        auto mark = [&](bool visible, double x) {
            if (!visible) return;
            if (!first) p.fillRect({x - 4, 10, 1, geometry().height - 20}, divider);
            first = false;
        };
        for (size_t i = 0; i < 6; ++i) {
            const bool visible = labels()[i]->isVisible() || icons()[i]->isVisible();
            const double x = labels()[i]->isVisible() ? labels()[i]->geometry().x : icons()[i]->geometry().x;
            mark(visible, x);
        }
    }

private:
    std::array<Label*, 6> labels() { return {cpu, ram, temp, gpu, battery, net}; }
    std::array<Icon*, 6> icons() { return {cpuIcon, ramIcon, tempIcon, gpuIcon, batteryIcon, netIcon}; }
};

class Details : public View {
    const Monitor& data;
    Label *usage, *memoryUsage;
    std::array<Label*, 10> values;
public:
    Button *mode, *open;
    Details(const Monitor& m) : data(m)
    {
        auto title = addChild<Label>("CPU");
        title->setWeight(650);
        title->setFontSize(16);
        title->setGeometry({20, 12, 80, 24});
        usage = addChild<Label>();
        usage->setWeight(650);
        usage->setFontSize(16);
        usage->setTextAlignment(Label::TextAlignment::Right);
        usage->setGeometry({220, 12, 100, 24});
        auto memory = addChild<Label>("Memory");
        memory->setWeight(650);
        memory->setFontSize(16);
        memory->setGeometry({20, 92, 100, 24});
        memoryUsage = addChild<Label>();
        memoryUsage->setWeight(650);
        memoryUsage->setFontSize(16);
        memoryUsage->setTextAlignment(Label::TextAlignment::Right);
        memoryUsage->setGeometry({200, 92, 120, 24});
        const char* names[] = {"Memory", "Swap", "Battery", "Disk", "Load", "CPU temperature",
                               "GPU temperature", "GPU clock", "Download", "Upload"};
        for (size_t i = 0; i < values.size(); ++i) {
            double y = 176 + i * 30;
            auto name = addChild<Label>(names[i]);
            name->setFontSize(14);
            name->setGeometry({20, y, 150, 30});
            auto v = values[i] = addChild<Label>();
            v->setFontSize(14);
            v->setWeight(550);
            v->setTextAlignment(Label::TextAlignment::Right);
            v->setGeometry({168, y, 152, 30});
        }
        mode = addChild<Button>();
        mode->setGeometry({16, 486, 118, 40});
        open = addChild<Button>("System Monitor");
        open->setGeometry({144, 486, 180, 40});
    }
    void refresh(bool compact)
    {
        mode->setText(compact ? "Expand bar" : "Compact bar");
        usage->setText(value(data.cpu, "%"));
        memoryUsage->setText(value(data.ram.percent(), "%"));
        values[0]->setText(sizeText(data.ram.used, data.ram.total));
        values[1]->setText(sizeText(data.ram.swapUsed, data.ram.swap));
        if (data.battery < 0) values[2]->setText("—");
        else {
            std::string text = std::to_string(data.battery) + "%";
            if (!data.batteryStatus.empty()) text += " · " + data.batteryStatus;
            if (data.batteryWatts >= 0) text += " · " + decimal(data.batteryWatts) + " W";
            values[2]->setText(text);
        }
        values[3]->setText(data.diskPercent < 0 ? "—"
            : std::to_string(data.diskPercent) + "% · " + decimal(data.diskUsedGiB) + " GiB");
        values[4]->setText(data.load1 < 0 ? "—" : decimal(data.load1));
        values[5]->setText(value(data.hottest, " °C"));
        values[6]->setText(value(data.gpuTemp, " °C"));
        values[7]->setText(value(data.gpuMHz, " MHz"));
        values[8]->setText(rate(data.down));
        values[9]->setText(rate(data.up));
        requestPaint();
    }
    void paint(Painter& p) override
    {
        const auto& theme = Theme::current();
        p.fillRoundedRect(localRect(), 17, theme.background);
        p.fillRoundedRect({18, 40, 304, 46}, 9, theme.highlight.withAlpha(.09));
        graph(p, data.history, {24, 44, 294, 38}, theme.highlight);
        p.fillRoundedRect({18, 120, 304, 46}, 9, theme.highlight.withAlpha(.09));
        graph(p, data.ramHistory, {24, 124, 294, 38}, theme.text.withAlpha(.72));
        p.fillRect({20, 172, 300, 1}, theme.text.withAlpha(.10));
    }
};
} // namespace

int main(int argc, char** argv)
{
    auto runtime = std::getenv("XDG_RUNTIME_DIR");
    auto home = std::getenv("HOME");
    if (!runtime || !home) return 1;
    int lock = open((std::string(runtime) + "/lapis-monitor.lock").c_str(),
                    O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0) return 1;
    if (flock(lock, LOCK_EX | LOCK_NB)) return errno == EWOULDBLOCK ? 0 : 1;
    Application app(argc, argv);
    app.setApplicationId("lapis-monitor");
    registerMonitorGlyphs();
    if (!StatusItem::isSupported()) return 1;
    const std::string configPath = std::string(home) + "/.config/lapis-monitor.conf";
    base::Settings settings(configPath);
    if (!settings.boolValue("enabled", true))
        return 0;
    Prefs prefs = loadPrefs(settings);
    std::filesystem::file_time_type configStamp{};
    Monitor data;
    data.sample(true);
    StatusItem bar;
    bar.setIdentifier("lapis-monitor");
    auto content = std::make_unique<Indicator>(bar, data);
    auto indicator = content.get();
    indicator->setPrefs(prefs);
    bar.setContentView(std::move(content));
    auto resize = [&] {
        const double want = indicator->preferredWidth();
        const double max = bar.maximumWidth();
        bar.setWidth(max > 0 ? std::min(want, max) : want);
    };
    resize();
    bar.onConfigured = resize;
    bar.onAppearanceChanged = [=] { indicator->refresh(); };
    std::unique_ptr<Window> popup;
    Details* details = nullptr;
    auto close = [&] {
        app.loop().post([&] { details = nullptr; popup.reset(); });
    };
    indicator->toggle = [&] {
        if (popup) { close(); return; }
        popup = Window::createPopup(&bar.window(), bar.popupPlacement(6));
        popup->resize({340, 540});
        popup->onCloseRequested = close;
        auto panel = std::make_unique<Details>(data);
        details = panel.get();
        details->mode->onClicked = [&] {
            prefs.compact = !prefs.compact;
            settings.setValue("compact", prefs.compact);
            settings.sync();
            indicator->setPrefs(prefs);
            resize();
            close();
        };
        details->open->onClicked = [&] {
            base::Process::startDetached("/usr/bin/cutefish-system-monitor");
            close();
        };
        details->refresh(prefs.compact);
        popup->setContentView(std::move(panel));
        popup->show();
    };
    bar.show();
    base::Timer timer;
    timer.onTimeout = [&] {
        std::error_code ec;
        const auto stamp = std::filesystem::exists(configPath, ec)
                ? std::filesystem::last_write_time(configPath, ec)
                : std::filesystem::file_time_type{};
        if (stamp != configStamp) {
            configStamp = stamp;
            base::Settings fresh(configPath);
            if (!fresh.boolValue("enabled", true)) {
                app.quit();
                return;
            }
            prefs = loadPrefs(fresh);
            indicator->setPrefs(prefs);
            resize();
            timer.start(std::chrono::seconds(prefs.interval));
        }
        data.sample(true);
        indicator->refresh();
        if (details) details->refresh(prefs.compact);
    };
    timer.start(std::chrono::seconds(prefs.interval));
    return app.run();
}
