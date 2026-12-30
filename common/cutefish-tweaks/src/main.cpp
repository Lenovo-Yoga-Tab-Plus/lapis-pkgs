// SPDX-License-Identifier: GPL-3.0-or-later
// Cutefish Tweaks — Native CutefishToolkit (C++20 / Skia) tweaker for CutefishOS & Lapis.

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <spawn.h>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "base/dbus.h"
#include "base/paths.h"
#include "base/process.h"
#include "base/settings.h"
#include "base/signal.h"
#include "base/thread_pool.h"
#include "base/timer.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/cell_layout.h"
#include "ui/color_id.h"
#include "ui/event.h"
#include "ui/header_backdrop.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/row_combo_box.h"
#include "ui/scroll_view.h"
#include "ui/sidebar_divider.h"
#include "ui/slider.h"
#include "ui/switch.h"
#include "ui/theme.h"
#include "ui/toast.h"
#include "ui/view.h"
#include "ui/window.h"
#include "ui/window_controls.h"
#include "ui/window_header.h"

namespace fs = std::filesystem;
using namespace cutefish;
using namespace cutefish::ui;

namespace {

constexpr double kHeaderHeight = 52.0;
constexpr double kSidebarDefault = 244.0;
constexpr double kSidebarMin = 210.0;
constexpr double kSidebarMax = 300.0;
constexpr double kRowHeight = 52.0;
constexpr double kCardPadding = 16.0;

constexpr std::array<Color, 7> kAccentColors = {
        accent::blue, accent::red, accent::green, accent::purple,
        accent::pink, accent::orange, accent::grey};
constexpr std::array<const char*, 7> kAccentNames = {
        "Blue", "Red", "Green", "Purple", "Pink", "Orange", "Gray"};

const std::vector<int> kTimeouts = {60, 120, 300, 600, 900, 1200, 1800, -1};
const std::vector<std::string> kTimeoutLabels = {
        "1 minute", "2 minutes", "5 minutes", "10 minutes",
        "15 minutes", "20 minutes", "30 minutes", "Never"};

struct LookPreset {
    const char* id;
    const char* label;
    const char* json; // nullptr for default built-in look
};

const std::vector<LookPreset> kLookPresets = {
        {"", "Cutefish Default", nullptr},
        {"lapis/liquid-glass", "Liquid Glass (Tahoe)",
         R"({
  "dock": {
    "radius": 0.36,
    "shadow": 0.75,
    "material": { "blur": 2.5, "refraction": 62, "chroma": 0.055, "saturation": 1.38, "rim": 0.72, "rim_style": "reflection", "bevel": 22, "depth": 36, "profile": 2.6 }
  },
  "controlcenter": {
    "modules": "separate",
    "knob": "lens",
    "details": "from_module",
    "module_on": "accent",
    "radius": 24,
    "module_radius": 22,
    "media_radius": 22,
    "frost": { "blur": 4.5, "spread": 96, "shade": 0.16 },
    "material": { "blur": 3.0, "refraction": 55, "chroma": 0.04, "saturation": 1.32, "rim": 0.65, "rim_style": "reflection", "bevel": 18, "depth": 28 },
    "module": { "blur": 2.4, "refraction": 48, "chroma": 0.035, "saturation": 1.28, "rim": 0.62, "rim_style": "reflection", "bevel": 16, "depth": 24 }
  },
  "menubar_panel": {
    "radius": 20,
    "material": { "blur": 3.0, "refraction": 42, "chroma": 0.03, "saturation": 1.25, "rim": 0.55, "rim_style": "reflection", "bevel": 14, "depth": 20 }
  },
  "osd": {
    "position": "bar_item",
    "radius": 22,
    "shadow": 0.55,
    "material": { "blur": 2.5, "refraction": 45, "chroma": 0.03, "saturation": 1.25, "rim": 0.55, "rim_style": "reflection", "bevel": 14, "depth": 20 }
  }
}
)"},
        {"lapis/crystal", "Crystal Clear",
         R"({
  "dock": {
    "radius": 0.44,
    "shadow": 0.55,
    "material": { "blur": 1.2, "refraction": 84, "chroma": 0.085, "saturation": 1.5, "rim": 0.85, "rim_style": "reflection", "bevel": 28, "depth": 48, "profile": 3.2 }
  },
  "controlcenter": {
    "modules": "separate",
    "knob": "lens",
    "details": "from_module",
    "module_on": "white",
    "radius": 26,
    "module_radius": 24,
    "media_radius": 24,
    "frost": { "blur": 1.8, "spread": 64, "shade": 0.08 },
    "module": { "blur": 1.4, "refraction": 74, "chroma": 0.065, "saturation": 1.42, "rim": 0.8, "rim_style": "reflection", "bevel": 22, "depth": 36 }
  },
  "osd": {
    "position": "bar_item",
    "radius": 24,
    "material": { "blur": 1.4, "refraction": 65, "chroma": 0.05, "rim": 0.75, "rim_style": "reflection", "bevel": 18, "depth": 28 }
  }
}
)"},
        {"lapis/frosted-dark", "Frosted Midnight",
         R"({
  "dock": {
    "radius": 0.28,
    "shadow": 0.85,
    "material": { "blur": 6.5, "refraction": 18, "chroma": 0.01, "saturation": 1.15, "rim": 0.35, "rim_style": "line", "bevel": 10, "depth": 12 }
  },
  "controlcenter": {
    "modules": "grouped",
    "appearance": "dark",
    "knob": "solid",
    "details": "slide",
    "module_on": "accent",
    "radius": 22,
    "module_radius": 16,
    "frost": { "blur": 7.0, "spread": 120, "shade": 0.30 },
    "material": { "blur": 6.8, "refraction": 14, "saturation": 1.1, "rim": 0.32, "rim_style": "line", "bevel": 8, "depth": 10 }
  },
  "osd": {
    "position": "top",
    "radius": 18,
    "material": { "blur": 6.0, "refraction": 10, "rim": 0.28, "rim_style": "line" }
  }
}
)"},
        {"lapis/solid", "Crisp Solid (Battery Saver)",
         R"({
  "dock": {
    "radius": 0.25,
    "shadow": 0.45,
    "material": { "blur": 0.5, "refraction": 0, "chroma": 0.0, "saturation": 1.0, "rim": 0.2, "rim_style": "line", "bevel": 4, "depth": 0 }
  },
  "controlcenter": {
    "modules": "grouped",
    "knob": "solid",
    "details": "slide",
    "radius": 18,
    "module_radius": 14,
    "frost": { "blur": 0.5, "spread": 0, "shade": 0.14 },
    "material": { "blur": 0.5, "refraction": 0, "chroma": 0.0, "saturation": 1.0, "rim": 0.2, "rim_style": "line", "bevel": 4, "depth": 0 }
  },
  "osd": {
    "position": "top",
    "radius": 16,
    "material": { "blur": 0.5, "refraction": 0, "rim": 0.2, "rim_style": "line" }
  }
}
)"},
};

void spawnDetached(const std::vector<std::string>& argv)
{
    if (argv.empty())
        return;
    std::vector<std::string> args(argv.begin() + 1, argv.end());
    base::Process::startDetached(argv[0], args);
}

std::string runProcessCapture(const std::vector<std::string>& argv, bool trimTrailing = true)
{
    std::string out;
    if (argv.empty())
        return out;
    int pipefd[2];
    if (pipe2(pipefd, O_CLOEXEC) != 0)
        return out;

    posix_spawn_file_actions_t actions;
    const bool initialized = posix_spawn_file_actions_init(&actions) == 0;
    const bool configured = initialized
        && posix_spawn_file_actions_adddup2(&actions, pipefd[1], STDOUT_FILENO) == 0
        && posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0
        && posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0;

    std::vector<char*> cargs;
    cargs.reserve(argv.size() + 1);
    for (const auto& s : argv)
        cargs.push_back(const_cast<char*>(s.c_str()));
    cargs.push_back(nullptr);

    pid_t pid = -1;
    const int rc = configured ? posix_spawnp(&pid, cargs[0], &actions, nullptr, cargs.data(), ::environ) : -1;
    if (initialized)
        posix_spawn_file_actions_destroy(&actions);
    close(pipefd[1]);
    if (rc != 0) {
        close(pipefd[0]);
        return out;
    }

    char buf[512];
    for (;;) {
        const ssize_t n = read(pipefd[0], buf, sizeof(buf));
        if (n > 0) {
            out.append(buf, size_t(n));
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    close(pipefd[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}

    if (trimTrailing) {
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' '))
            out.pop_back();
    }
    return out;
}

void writeLookPack(const std::string& id, const std::string& json)
{
    if (id.empty())
        return;
    std::error_code ec;
    fs::path dir = fs::path(base::paths::dataHome()) / "cutefish" / "looks" / id;
    fs::create_directories(dir, ec);
    fs::path target = dir / "look.json";
    fs::path tmp = dir / "look.json.tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out)
        return;
    out << json;
    out.flush();
    const bool ok = out.good();
    out.close();
    if (ok)
        fs::rename(tmp, target, ec);
    else
        fs::remove(tmp, ec);
}

std::vector<std::string> discoverIconThemes()
{
    std::set<std::string> found;
    const char* home = std::getenv("HOME");
    std::vector<fs::path> roots = {"/usr/share/icons"};
    if (home) {
        roots.push_back(fs::path(home) / ".icons");
        roots.push_back(fs::path(home) / ".local/share/icons");
    }
    std::error_code ec;
    for (const auto& root : roots) {
        if (!fs::is_directory(root, ec))
            continue;
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (!entry.is_directory(ec))
                continue;
            const std::string name = entry.path().filename().string();
            if (name == "default" || name == "hicolor" || name == "locolor")
                continue;
            if (fs::is_regular_file(entry.path() / "index.theme", ec))
                found.insert(name);
        }
    }
    if (found.empty())
        return {"Cutefish", "Adwaita"};
    return {found.begin(), found.end()};
}

std::vector<std::string> discoverCursorThemes()
{
    std::set<std::string> found = {"default"};
    const char* home = std::getenv("HOME");
    std::vector<fs::path> roots = {"/usr/share/icons"};
    if (home)
        roots.push_back(fs::path(home) / ".icons");
    std::error_code ec;
    for (const auto& root : roots) {
        if (!fs::is_directory(root, ec))
            continue;
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (entry.is_directory(ec) && fs::is_directory(entry.path() / "cursors", ec))
                found.insert(entry.path().filename().string());
        }
    }
    return {found.begin(), found.end()};
}

std::vector<std::string> discoverFonts()
{
    std::set<std::string> found;
    const std::string raw = runProcessCapture({"fc-list", ":", "family"}, false);
    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        size_t comma = line.find(',');
        if (comma != std::string::npos)
            line.resize(comma);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        if (!line.empty())
            found.insert(line);
    }
    if (found.empty())
        return {"Inter", "Noto Sans", "DejaVu Sans", "Liberation Sans"};
    return {found.begin(), found.end()};
}

template<typename T>
T propOr(const base::dbus::VariantMap& map, const std::string& key, T fallback)
{
    auto it = map.find(key);
    if (it == map.end())
        return fallback;
    if (auto v = it->second.get<T>())
        return *v;
    return fallback;
}

// ============================================================================
// Native Cutefish UI Components (matches Cutefish Settings 1:1)
// ============================================================================

class SectionHeader : public View
{
public:
    explicit SectionHeader(std::string title, std::string subtitle = {})
    {
        m_title = addChild<Label>(std::move(title));
        m_title->setWeight(600);
        if (!subtitle.empty()) {
            m_subtitle = addChild<Label>(std::move(subtitle));
            m_subtitle->setWrap(true);
        }
    }

    SizeF sizeHint() const override
    {
        const double h = m_title->sizeHint().height + (m_subtitle ? m_subtitle->sizeHint().height + 3 : 0) + 12;
        return {200, h};
    }

    double heightForWidth(double width) const override
    {
        double h = m_title->sizeHint().height + 12;
        if (m_subtitle)
            h += m_subtitle->heightForWidth(std::max(100.0, width - 12)) + 3;
        return h;
    }

protected:
    void layout() override
    {
        const Theme& t = Theme::current();
        m_title->setFontSize(t.fontSize() * 0.96);
        m_title->setColor(t.text.withAlpha(0.85));
        const double th = m_title->sizeHint().height;
        m_title->setGeometry({6, 8, std::max(0.0, geometry().width - 12), th});
        if (m_subtitle) {
            m_subtitle->setFontSize(t.smallFontSize() + 0.5);
            m_subtitle->setColor(t.disabledText);
            const double sh = m_subtitle->heightForWidth(std::max(100.0, geometry().width - 12));
            m_subtitle->setGeometry({6, 8 + th + 3, std::max(0.0, geometry().width - 12), sh});
        }
    }

private:
    Label* m_title = nullptr;
    Label* m_subtitle = nullptr;
};

class TweakRow : public View
{
public:
    explicit TweakRow(std::string title, std::string subtitle = {})
    {
        m_title = addChild<Label>(std::move(title));
        if (!subtitle.empty()) {
            m_subtitle = addChild<Label>(std::move(subtitle));
            m_subtitle->setWrap(true);
        }
    }

    void setSubtitle(std::string text)
    {
        if (!m_subtitle) {
            m_subtitle = addChild<Label>(std::move(text));
            m_subtitle->setWrap(true);
        } else {
            m_subtitle->setText(std::move(text));
        }
        requestLayout();
        requestPaint();
    }

    void setClickable(bool clickable) { m_clickable = clickable; }
    bool acceptsPointer() const override { return m_clickable; }
    CursorShape cursorShape() const override
    {
        return m_clickable ? CursorShape::Pointer : CursorShape::Default;
    }

    void setDrawSeparator(bool draw)
    {
        if (m_separator != draw) {
            m_separator = draw;
            requestPaint();
        }
    }

    template<typename T, typename... Args>
    T* setTrailing(Args&&... args)
    {
        auto* child = addChild<T>(std::forward<Args>(args)...);
        m_trailing = child;
        return child;
    }

    SizeF sizeHint() const override
    {
        double h = m_subtitle ? 60.0 : kRowHeight;
        if (m_trailing)
            h = std::max(h, m_trailing->sizeHint().height + 16.0);
        return {320, h};
    }

    double heightForWidth(double width) const override
    {
        const double trailingW = m_trailing ? m_trailing->sizeHint().width + 16.0 : 0.0;
        const double textW = std::max(120.0, width - kCardPadding * 2 - trailingW);
        double textH = m_title->sizeHint().height;
        if (m_subtitle)
            textH += 2.0 + m_subtitle->heightForWidth(textW);
        double h = std::max(m_subtitle ? 58.0 : kRowHeight, textH + 20.0);
        if (m_trailing)
            h = std::max(h, m_trailing->sizeHint().height + 16.0);
        return h;
    }

    std::function<void()> onClicked;

protected:
    void layout() override
    {
        const Theme& t = Theme::current();
        m_title->setFontSize(t.fontSize());
        m_title->setColor(t.text);
        if (m_subtitle) {
            m_subtitle->setFontSize(t.smallFontSize() + 0.5);
            m_subtitle->setColor(t.disabledText);
        }

        const double w = geometry().width;
        const double h = geometry().height;
        double rightEdge = w - kCardPadding;
        if (m_trailing) {
            const SizeF ts = m_trailing->sizeHint();
            const double tw = std::min(ts.width, std::max(80.0, w * 0.55));
            m_trailing->setGeometry({rightEdge - tw, (h - ts.height) / 2.0, tw, ts.height});
            rightEdge -= tw + 14.0;
        }
        const double textW = std::max(60.0, rightEdge - kCardPadding);
        const double th = m_title->sizeHint().height;
        if (m_subtitle) {
            const double sh = m_subtitle->heightForWidth(textW);
            const double total = th + 2.0 + sh;
            const double top = (h - total) / 2.0;
            m_title->setGeometry({kCardPadding, top, textW, th});
            m_subtitle->setGeometry({kCardPadding, top + th + 2.0, textW, sh});
        } else {
            m_title->setGeometry({kCardPadding, (h - th) / 2.0, textW, th});
        }
    }

    void paint(Painter& painter) override
    {
        const Theme& t = Theme::current();
        if (m_clickable && (m_hovered || m_pressed)) {
            const double alpha = m_pressed ? (t.darkMode ? 0.12 : 0.08) : (t.darkMode ? 0.06 : 0.04);
            painter.drawRoundedRect(localRect(), {0, 0, Corners::Circular},
                                    (t.darkMode ? Color::rgb(0xffffff) : Color::rgb(0x000000)).withAlpha(alpha));
        }
        if (m_separator) {
            const Color line = (t.darkMode ? Color::rgb(0xffffff) : Color::rgb(0x000000))
                                       .withAlpha(t.darkMode ? 0.08 : 0.07);
            painter.drawRoundedRect({kCardPadding, geometry().height - 1.0,
                                     std::max(0.0, geometry().width - kCardPadding * 2), 1.0},
                                    {0, 0, Corners::Circular}, line);
        }
    }

    void hoverChanged() override { requestPaint(); }
    void pointerEnter() override { m_hovered = true; requestPaint(); }
    void pointerLeave() override { m_hovered = false; m_pressed = false; requestPaint(); }

    void pointerPress(const PointerEvent& e) override
    {
        if (!m_clickable || e.button != MouseButton::Left)
            return;
        m_pressed = true;
        requestPaint();
    }

    void pointerRelease(const PointerEvent& e) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        requestPaint();
        if (localRect().contains(e.position) && onClicked)
            onClicked();
    }

private:
    Label* m_title = nullptr;
    Label* m_subtitle = nullptr;
    View* m_trailing = nullptr;
    bool m_clickable = false;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_separator = false;
};

class TweakCard : public View
{
public:
    TweakCard() { setClipsChildren(true); }

    TweakRow* addRow(std::string title, std::string subtitle = {})
    {
        auto* row = addChild<TweakRow>(std::move(title), std::move(subtitle));
        m_rows.push_back(row);
        updateSeparators();
        return row;
    }

    Switch* addSwitchRow(std::string title, std::string subtitle, std::function<void(bool)> onToggle)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        auto* sw = row->setTrailing<Switch>();
        sw->onToggled = std::move(onToggle);
        return sw;
    }

    RowComboBox* addComboRow(std::string title, std::string subtitle,
                             std::vector<std::string> items, std::function<void(int)> onActivate)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        auto* box = row->setTrailing<RowComboBox>(std::move(items));
        box->onActivated = std::move(onActivate);
        return box;
    }

    struct SliderHandle {
        Slider* slider = nullptr;
        Label* valueLabel = nullptr;
        std::function<std::string(double)> format;
        void setValue(double v) const
        {
            if (slider)
                slider->setValue(v);
            if (valueLabel && format)
                valueLabel->setText(format(v));
        }
    };

    SliderHandle addSliderRow(std::string title, std::string subtitle,
                              double lo, double hi, double step, double initial,
                              std::function<std::string(double)> fmt,
                              std::function<void(double)> onMove)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        class SliderBox : public View
        {
        public:
            SliderBox()
            {
                slider = addChild<Slider>();
                label = addChild<Label>();
            }
            SizeF sizeHint() const override { return {245, 32}; }
            void layout() override
            {
                const Theme& t = Theme::current();
                label->setFontSize(t.smallFontSize() + 1.0);
                label->setColor(t.disabledText);
                const double lw = 52.0;
                const double sw = std::max(100.0, geometry().width - lw - 10.0);
                const double sh = slider->sizeHint().height;
                slider->setGeometry({0, (geometry().height - sh) / 2.0, sw, sh});
                const double lh = label->sizeHint().height;
                label->setGeometry({sw + 10.0, (geometry().height - lh) / 2.0, lw, lh});
            }
            Slider* slider = nullptr;
            Label* label = nullptr;
        };

        auto* box = row->setTrailing<SliderBox>();
        box->slider->setRange(lo, hi);
        box->slider->setStepSize(step);
        box->slider->setValue(initial);
        box->slider->setValueToolTip(fmt);
        box->label->setText(fmt(initial));
        box->slider->onMoved = [lbl = box->label, fmt, onMove = std::move(onMove)](double v) {
            lbl->setText(fmt(v));
            if (onMove)
                onMove(v);
        };
        return {box->slider, box->label, std::move(fmt)};
    }

    Button* addButtonRow(std::string title, std::string subtitle, std::string buttonText,
                         std::function<void()> onClick)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        auto* btn = row->setTrailing<Button>(std::move(buttonText));
        btn->onClicked = std::move(onClick);
        return btn;
    }

    TweakRow* addLinkRow(std::string title, std::string subtitle, std::function<void()> onClick)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        row->setClickable(true);
        auto* chevron = row->setTrailing<Label>("›");
        chevron->setFontSize(20);
        chevron->setColor(ColorId::DisabledText);
        row->onClicked = std::move(onClick);
        return row;
    }

    SizeF sizeHint() const override
    {
        double h = 0;
        for (auto* r : m_rows)
            h += r->sizeHint().height;
        return {400, h};
    }

    double heightForWidth(double width) const override
    {
        double h = 0;
        for (auto* r : m_rows)
            h += r->heightForWidth(width);
        return h;
    }

protected:
    void layout() override
    {
        double y = 0;
        const double w = geometry().width;
        for (auto* r : m_rows) {
            const double rh = r->heightForWidth(w);
            r->setGeometry({0, y, w, rh});
            y += rh;
        }
    }

    void paint(Painter& painter) override
    {
        const Theme& t = Theme::current();
        const Corners corners = t.continuousCorners ? Corners::Continuous : Corners::Circular;
        const Color border = (t.darkMode ? Color::rgb(0xffffff) : Color::rgb(0x000000))
                                     .withAlpha(t.darkMode ? 0.08 : 0.07);
        painter.drawRoundedRect(localRect(), {t.bigRadius, 0, corners}, t.secondBackground, 1.0, border);
    }

private:
    void updateSeparators()
    {
        for (size_t i = 0; i < m_rows.size(); ++i)
            m_rows[i]->setDrawSeparator(i + 1 < m_rows.size());
    }

    std::vector<TweakRow*> m_rows;
};

class AccentSwatch : public View
{
public:
    explicit AccentSwatch(Color color)
        : m_color(color)
    {
        m_check = addChild<Icon>("check");
    }

    void setChecked(bool checked)
    {
        if (m_checked == checked)
            return;
        m_checked = checked;
        requestLayout();
        requestPaint();
    }

    SizeF sizeHint() const override { return {34, 34}; }
    bool acceptsPointer() const override { return true; }
    CursorShape cursorShape() const override { return CursorShape::Pointer; }

    std::function<void()> onClicked;

protected:
    void layout() override
    {
        const Theme& t = Theme::current();
        const RectF dot = localRect().shrunk(Margins::all(6));
        const double s = dot.height * 0.62;
        m_check->setSize(s);
        m_check->setColor(t.highlightedText);
        m_check->setVisible(m_checked);
        m_check->setGeometry({dot.x + (dot.width - s) / 2.0, dot.y + (dot.height - s) / 2.0, s, s});
    }

    void paint(Painter& painter) override
    {
        const RectF ring = localRect().shrunk(Margins::all(3));
        const RoundedShape circle{ring.width / 2.0, 0, Corners::Circular};
        if (m_checked || m_pressed)
            painter.drawRoundedRect(ring, circle, Color{0, 0, 0, 0}, 2.5, m_color.withAlpha(m_pressed ? 0.65 : 0.45));
        painter.drawRoundedRect(ring.shrunk(Margins::all(3)),
                                {circle.radius, 3, Corners::Circular}, m_color);
    }

    void pointerPress(const PointerEvent& e) override
    {
        if (e.button == MouseButton::Left) {
            m_pressed = true;
            requestPaint();
        }
    }

    void pointerRelease(const PointerEvent& e) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        requestPaint();
        if (localRect().contains(e.position) && onClicked)
            onClicked();
    }

private:
    Color m_color;
    Icon* m_check = nullptr;
    bool m_checked = false;
    bool m_pressed = false;
};

class AccentStrip : public View
{
public:
    explicit AccentStrip(std::function<void(int)> onSelect)
    {
        for (int i = 0; i < int(kAccentColors.size()); ++i) {
            auto* sw = addChild<AccentSwatch>(kAccentColors[i]);
            sw->onClicked = [this, i, onSelect] {
                setSelected(i);
                if (onSelect)
                    onSelect(i);
            };
            m_swatches.push_back(sw);
        }
    }

    void setSelected(int idx)
    {
        for (int i = 0; i < int(m_swatches.size()); ++i)
            m_swatches[i]->setChecked(i == idx);
    }

    SizeF sizeHint() const override { return {double(m_swatches.size()) * 38.0 - 4.0, 34.0}; }

protected:
    void layout() override
    {
        double x = 0;
        for (auto* sw : m_swatches) {
            sw->setGeometry({x, 0, 34, 34});
            x += 38;
        }
    }

private:
    std::vector<AccentSwatch*> m_swatches;
};

class ActionButtonsStrip : public View
{
public:
    ActionButtonsStrip(std::vector<std::pair<std::string, std::function<void()>>> actions)
    {
        for (auto& [text, cb] : actions) {
            auto* b = addChild<Button>(std::move(text));
            b->onClicked = std::move(cb);
            m_buttons.push_back(b);
        }
    }

    SizeF sizeHint() const override
    {
        double w = 0, h = 34;
        for (auto* b : m_buttons) {
            const SizeF s = b->sizeHint();
            w += s.width + 8;
            h = std::max(h, s.height);
        }
        return {std::max(100.0, w - 8), h};
    }

protected:
    void layout() override
    {
        double x = 0;
        const double h = geometry().height;
        for (auto* b : m_buttons) {
            const SizeF s = b->sizeHint();
            b->setGeometry({x, (h - s.height) / 2.0, s.width, s.height});
            x += s.width + 8;
        }
    }

private:
    std::vector<Button*> m_buttons;
};

class PageColumn : public View
{
public:
    SectionHeader* addSection(std::string title, std::string subtitle = {})
    {
        auto* s = addChild<SectionHeader>(std::move(title), std::move(subtitle));
        m_items.push_back({s, true});
        return s;
    }

    TweakCard* addCard()
    {
        auto* c = addChild<TweakCard>();
        m_items.push_back({c, false});
        return c;
    }

    SizeF sizeHint() const override { return {560, heightForWidth(560)}; }

    double heightForWidth(double width) const override
    {
        const double innerW = std::clamp(width - 48.0, 260.0, 740.0);
        double y = kHeaderHeight + 12.0;
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (m_items[i].isSection && i > 0)
                y += 14.0;
            y += m_items[i].view->heightForWidth(innerW) + (m_items[i].isSection ? 4.0 : 8.0);
        }
        return y + 28.0;
    }

protected:
    void layout() override
    {
        const double w = geometry().width;
        const double innerW = std::clamp(w - 48.0, 260.0, 740.0);
        const double left = std::round((w - innerW) / 2.0);
        double y = kHeaderHeight + 12.0;
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (m_items[i].isSection && i > 0)
                y += 14.0;
            const double ih = m_items[i].view->heightForWidth(innerW);
            m_items[i].view->setGeometry({left, y, innerW, ih});
            y += ih + (m_items[i].isSection ? 4.0 : 8.0);
        }
    }

private:
    struct Item {
        View* view = nullptr;
        bool isSection = false;
    };
    std::vector<Item> m_items;
};

class SidebarItem : public View
{
public:
    SidebarItem(std::string title, Color badgeColor, std::string svgName)
        : m_badgeColor(badgeColor)
        , m_svgPath("/usr/share/cutefish-settings/images/sidebar/dark/" + std::move(svgName))
    {
        m_label = addChild<Label>(std::move(title));
        m_label->setWeight(500);
    }

    void setSelected(bool selected)
    {
        if (m_selected != selected) {
            m_selected = selected;
            requestLayout();
            requestPaint();
        }
    }

    SizeF sizeHint() const override { return {220, 42}; }
    bool acceptsPointer() const override { return true; }
    CursorShape cursorShape() const override { return CursorShape::Pointer; }

    std::function<void()> onClicked;

protected:
    void layout() override
    {
        const Theme& t = Theme::current();
        m_label->setFontSize(t.fontSize());
        m_label->setColor(m_selected ? t.highlightedText : t.text);
        const double h = geometry().height;
        const double lh = m_label->sizeHint().height;
        m_label->setGeometry({46, (h - lh) / 2.0, std::max(0.0, geometry().width - 54), lh});
    }

    void paint(Painter& painter) override
    {
        const Theme& t = Theme::current();
        const Corners c = t.continuousCorners ? Corners::Continuous : Corners::Circular;
        if (m_selected) {
            painter.drawRoundedRect(localRect(), {t.mediumRadius, 0, c}, t.highlight);
        } else if (m_hovered || m_pressed) {
            const double a = m_pressed ? 0.12 : 0.06;
            painter.drawRoundedRect(localRect(), {t.mediumRadius, 0, c},
                                    (t.darkMode ? Color::rgb(0xffffff) : Color::rgb(0x000000)).withAlpha(a));
        }
        const double by = (geometry().height - 24.0) / 2.0;
        const RectF tile{12, by, 24, 24};
        if (m_selected) {
            painter.drawRoundedRect(tile, {6, 0, c}, Color::rgb(0xffffff).withAlpha(0.22));
        } else {
            painter.fillRoundedRect(tile, 6, LinearGradient::vertical(tile, m_badgeColor.lighter(1.15), m_badgeColor), c);
        }
        painter.drawSvg(m_svgPath, {16, by + 4.0, 16, 16}, Color::rgb(0xffffff));
    }

    void pointerEnter() override { m_hovered = true; requestPaint(); }
    void pointerLeave() override { m_hovered = false; m_pressed = false; requestPaint(); }
    void pointerPress(const PointerEvent& e) override
    {
        if (e.button == MouseButton::Left) {
            m_pressed = true;
            requestPaint();
        }
    }
    void pointerRelease(const PointerEvent& e) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        requestPaint();
        if (localRect().contains(e.position) && onClicked)
            onClicked();
    }

private:
    Color m_badgeColor;
    std::string m_svgPath;
    Label* m_label = nullptr;
    bool m_selected = false;
    bool m_hovered = false;
    bool m_pressed = false;
};

class PagesStackView : public View
{
public:
    PageColumn* addPageColumn()
    {
        auto* p = addChild<PageColumn>();
        p->setVisible(false);
        m_pages.push_back(p);
        return p;
    }

    void setActiveIndex(int idx)
    {
        m_active = idx;
        for (int i = 0; i < int(m_pages.size()); ++i)
            m_pages[i]->setVisible(i == idx);
        requestLayout();
    }

    SizeF sizeHint() const override
    {
        if (m_active >= 0 && m_active < int(m_pages.size()))
            return m_pages[m_active]->sizeHint();
        return {560, 600};
    }

    double heightForWidth(double width) const override
    {
        if (m_active >= 0 && m_active < int(m_pages.size()))
            return m_pages[m_active]->heightForWidth(width);
        return 600;
    }

protected:
    void layout() override
    {
        if (m_active >= 0 && m_active < int(m_pages.size()))
            m_pages[m_active]->setGeometry({0, 0, geometry().width, geometry().height});
    }

private:
    std::vector<PageColumn*> m_pages;
    int m_active = -1;
};

// ============================================================================
// Main Native Cutefish Tweaks Window
// ============================================================================

class TweaksRoot : public View
{
public:
    TweaksRoot(Window* win, base::dbus::Connection* sessionBus, base::dbus::Connection* systemBus)
        : m_window(win)
        , m_toast(win)
        , m_appearance(sessionBus, "org.cutefish.Services", "/org/cutefish/Services/Appearance",
                       "org.cutefish.Services.Appearance")
        , m_nightLight(sessionBus, "org.cutefish.Services", "/org/cutefish/Services/NightLight",
                       "org.cutefish.Services.NightLight")
        , m_power(sessionBus, "org.cutefish.Services", "/org/cutefish/Services/Power",
                  "org.cutefish.Services.Power")
        , m_dock(sessionBus, "org.cutefish.Dock", "/Dock", "org.cutefish.Dock")
        , m_menuBar(sessionBus, "org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar")
        , m_tablet(sessionBus, "org.cutefish.LapisTablet1", "/org/cutefish/LapisTablet1",
                   "org.cutefish.LapisTablet1")
        , m_shortcuts(sessionBus, "org.cutefish.Shortcuts1", "/org/cutefish/Shortcuts1",
                      "org.cutefish.Shortcuts1")
        , m_screenshot(sessionBus, "org.cutefish.Screenshot", "/Screenshot",
                       "org.cutefish.Screenshot")
        , m_powerProfiles(systemBus, "net.hadess.PowerProfiles", "/net/hadess/PowerProfiles",
                          "net.hadess.PowerProfiles")
    {
        m_sidebarPanel = addChild<View>();
        m_sidebarTitle = m_sidebarPanel->addChild<Label>("Cutefish Tweaks");
        m_sidebarTitle->setWeight(700);

        m_scroll = addChild<ScrollView>();
        m_scroll->setScrollDirections(false, true);
        m_backdrop = addChild<HeaderBackdrop>(m_scroll, HeaderBackdrop::Edge::Top);

        m_header = addChild<WindowHeader>(kHeaderHeight);
        m_header->setContentUnderButtons(true);
        // The header re-lays out its content view whenever it moves or scans;
        // keep the title inside a plain container so our manual placement is
        // not overwritten by WindowHeader::layout().
        m_headerBar = m_header->setContent<View>();
        m_headerTitle = m_headerBar->addChild<Label>("Appearance & Look");
        m_headerTitle->setWeight(600);

        m_divider = addChild<SidebarDivider>(kSidebarMin, kSidebarMax, kSidebarDefault);
        m_divider->onResized = [this](double w) {
            m_sidebarWidth = w;
            requestLayout();
            requestPaint();
        };

        m_pagesHolder = m_scroll->setContent<PagesStackView>();

        buildPages();
        selectPage(0);
        reloadAll();

        m_themeSub = Theme::changed().connect([this] {
            requestLayout();
            requestPaint();
        });
    }

    void showToast(std::string msg) { m_toast.show(std::move(msg), Toast::Short); }

protected:
    void layout() override
    {
        const Theme& t = Theme::current();
        const double w = geometry().width;
        const double h = geometry().height;
        const double sw = std::clamp(m_sidebarWidth, kSidebarMin, std::min(kSidebarMax, w * 0.42));

        // Frosted sidebar blur region
        if (m_window) {
            m_window->setBackgroundColor(ColorId::Background);
            m_window->setBackgroundBlur({0, 0, sw, h}, t.windowRadius);
        }

        m_sidebarPanel->setGeometry({0, 0, sw, h});
        // Place title cleanly below the top-left traffic-light window controls.
        m_sidebarTitle->setFontSize(t.fontSize() * 1.18);
        m_sidebarTitle->setColor(t.text.withAlpha(0.9));
        const double sth = m_sidebarTitle->sizeHint().height;
        m_sidebarTitle->setGeometry({18, kHeaderHeight - 2.0, sw - 32, sth});

        double sy = kHeaderHeight + sth + 12.0;
        for (auto* item : m_sidebarItems) {
            item->setGeometry({10, sy, sw - 20, 42});
            sy += 46.0;
        }

        const double contentW = std::max(240.0, w - sw);
        m_scroll->setGeometry({sw, 0, contentW, h});
        m_scroll->setVerticalBarPadding(kHeaderHeight, 8);
        m_backdrop->setGeometry({sw, 0, contentW, kHeaderHeight});
        m_header->setGeometry({0, 0, w, kHeaderHeight});

        m_headerTitle->setFontSize(t.fontSize() * 1.18);
        m_headerTitle->setColor(t.text);
        const double hth = m_headerTitle->sizeHint().height;
        const double btnCenterY = m_header->buttonsTop() + window_controls::kButton / 2.0;
        const double titleRight = std::max(0.0, m_header->trailingInset());
        m_headerTitle->setGeometry({sw + 22, std::round(btnCenterY - hth / 2.0),
                                    std::max(0.0, contentW - 140 - titleRight), hth});

        m_divider->setSidebarWidth(sw);
        m_divider->setGeometry({sw - SidebarDivider::kWidth / 2.0, 0, SidebarDivider::kWidth, h});
    }

    void paint(Painter& painter) override
    {
        const Theme& t = Theme::current();
        const double w = geometry().width;
        const double h = geometry().height;
        const double sw = std::clamp(m_sidebarWidth, kSidebarMin, std::min(kSidebarMax, w * 0.42));

        // Sidebar translucent glass tint
        const Color sideTint = t.darkMode ? Color::rgb(0x1c1c20).withAlpha(0.72)
                                          : Color::rgb(0xf2f2f7).withAlpha(0.76);
        painter.drawRoundedRect({0, 0, sw, h}, {0, 0, Corners::Circular}, sideTint);
        // Main content surface
        painter.drawRoundedRect({sw, 0, std::max(0.0, w - sw), h}, {0, 0, Corners::Circular}, t.background);
        // Hairline divider
        const Color sep = (t.darkMode ? Color::rgb(0xffffff) : Color::rgb(0x000000))
                                  .withAlpha(t.darkMode ? 0.09 : 0.08);
        painter.drawRoundedRect({sw, 0, 1.0, h}, {0, 0, Corners::Circular}, sep);
    }

private:
    void ifReady(const std::function<void()>& fn)
    {
        if (!m_loading)
            fn();
    }

    void writeAppearanceInt(const char* key, int value)
    {
        base::Settings s(base::paths::cutefishConfig("services"));
        s.setValue(key, value);
        s.sync();
    }

    void writeAppearanceBool(const char* key, bool value)
    {
        base::Settings s(base::paths::cutefishConfig("services"));
        s.setValue(key, value);
        s.sync();
    }

    void applyGtkButtonLayout()
    {
        base::Settings s(base::paths::cutefishConfig("services"));
        const bool right = s.intValue("Appearance/WindowButtonsPosition", 0) == 1;
        const std::string layout = right ? ":minimize,maximize,close" : "close,minimize,maximize:";
        runProcessCapture({"gsettings", "set", "org.gnome.desktop.wm.preferences", "button-layout", layout});
    }

    PageColumn* addPage(std::string title, Color badge, std::string glyph)
    {
        const int idx = int(m_pages.size());
        auto* item = m_sidebarPanel->addChild<SidebarItem>(title, badge, std::move(glyph));
        item->onClicked = [this, idx] { selectPage(idx); };
        m_sidebarItems.push_back(item);
        m_pageTitles.push_back(std::move(title));

        auto* page = m_pagesHolder->addPageColumn();
        m_pages.push_back(page);
        return page;
    }

    void selectPage(int idx)
    {
        if (idx < 0 || idx >= int(m_pages.size()))
            return;
        m_activePage = idx;
        m_pagesHolder->setActiveIndex(idx);
        for (int i = 0; i < int(m_pages.size()); ++i)
            m_sidebarItems[i]->setSelected(i == idx);
        m_headerTitle->setText(m_pageTitles[idx]);
        m_scroll->setScrollPosition({0, 0});
        m_scroll->requestLayout();
        requestLayout();
        requestPaint();
    }

    void buildPages()
    {
        // ====================================================================
        // 1. Appearance & Liquid Glass Look
        // ====================================================================
        PageColumn* pApp = addPage("Appearance & Look", accent::blue, "appearance.svg");
        pApp->addSection("Theme & Colors", "Live Cutefish shell, Qt, GTK3/GTK4, and portal appearance");
        auto* cTheme = pApp->addCard();

        m_swDark = cTheme->addSwitchRow(
                "Dark Mode", "Syncs Cutefish, GTK3/GTK4/libadwaita, and portal color-scheme",
                [this](bool v) { ifReady([this, v] { m_appearance.send("setDarkMode", v); }); });

        m_cmbDarkSched = cTheme->addComboRow(
                "Dark Mode Schedule", "", {"Manual", "Sunset to Sunrise"},
                [this](int idx) { ifReady([this, idx] { m_appearance.send("setDarkModeSchedule", int32_t(idx)); }); });

        auto* accentRow = cTheme->addRow("Accent Color");
        m_accentStrip = accentRow->setTrailing<AccentStrip>([this](int idx) {
            ifReady([this, idx] {
                m_appearance.send("setAccentColor", int32_t(idx));
                showToast(std::string("Accent set to ") + kAccentNames[idx]);
            });
        });

        m_swColoredCtl = cTheme->addSwitchRow(
                "Colored Window Controls", "Show macOS-style traffic light close/minimize/maximize buttons",
                [this](bool v) { ifReady([this, v] { m_appearance.send("setColoredWindowControls", v); }); });

        m_cmbButtonPos = cTheme->addComboRow(
                "Window Buttons Position", "Place close, minimize, and maximize on the left or right of the title bar",
                {"Left", "Right"},                 [this](int idx) {
                    ifReady([this, idx] {
                        writeAppearanceInt("Appearance/WindowButtonsPosition", idx);
                        applyGtkButtonLayout();
                    });
                });

        m_swFullscreenBtn = cTheme->addSwitchRow(
                "Fullscreen Button", "Show a fullscreen button beside the other window controls",
                [this](bool v) { ifReady([this, v] { writeAppearanceBool("Appearance/FullscreenButton", v); }); });

        m_swSquircle = cTheme->addSwitchRow(
                "Continuous Squircle Corners", "Smooth superellipse corners on windows, dock, and panels",
                [this](bool v) { ifReady([this, v] { m_appearance.send("setContinuousCorners", v); }); });

        m_swReduceTrans = cTheme->addSwitchRow(
                "Reduce Transparency", "Replace frosted translucent glass with solid surfaces",
                [this](bool v) { ifReady([this, v] { m_appearance.send("setReduceTransparency", v); }); });

        // Liquid Glass Look Studio
        pApp->addSection("Shell Look & Liquid Glass Studio",
                         "Live compositor glass refraction, Control Center tiles, lens knobs, and OSD presets");
        auto* cLook = pApp->addCard();
        std::vector<std::string> lookNames;
        for (const auto& lp : kLookPresets)
            lookNames.emplace_back(lp.label);
        m_cmbLook = cLook->addComboRow("Shell Look Preset", "Applied immediately across Dock, Control Center & OSD",
                                       std::move(lookNames), [this](int idx) {
                                           ifReady([this, idx] { applyLookPreset(idx); });
                                       });

        m_slGlassBlur = cLook->addSliderRow(
                "Custom Glass Blur", "Backdrop blur strength (0 = clear, 8 = heavy frost)",
                0.0, 8.0, 0.5, 2.5, [](double v) {
                    char b[16];
                    std::snprintf(b, sizeof(b), "%.1f", v);
                    return std::string(b);
                }, nullptr);

        m_slGlassRefr = cLook->addSliderRow(
                "Custom Glass Refraction", "Liquid Glass optical lens refraction (0–100)",
                0, 100, 5, 60, [](double v) { return std::to_string(int(std::lround(v))); },
                nullptr);

        m_cmbCcModules = cLook->addComboRow("Control Center Tile Style", "",
                                            {"Grouped Card", "Separate Glass Circles"}, nullptr);
        m_cmbCcModules->setCurrentIndex(1);

        m_cmbCcKnob = cLook->addComboRow("Control Center Slider Knobs", "",
                                         {"Solid Knob", "Liquid Lens Knob"}, nullptr);
        m_cmbCcKnob->setCurrentIndex(1);

        m_cmbOsdPos = cLook->addComboRow("Volume & Brightness OSD Position", "",
                                         {"Top Center", "Anchored Under Menu Bar"}, nullptr);
        m_cmbOsdPos->setCurrentIndex(1);

        cLook->addButtonRow("Apply Custom Glass Look",
                            "Generates ~/.local/share/cutefish/looks/lapis/custom/look.json live",
                            "Apply Custom", [this] { applyCustomLook(); });

        // Fonts, Icons & Cursors
        pApp->addSection("Fonts, Icons & Cursors");
        auto* cTypo = pApp->addCard();
        m_fonts = discoverFonts();
        m_cmbFont = cTypo->addComboRow("Interface Font", "", m_fonts, [this](int idx) {
            ifReady([this, idx] {
                if (idx >= 0 && idx < int(m_fonts.size()))
                    m_appearance.send("setSystemFont", m_fonts[idx]);
            });
        });

        m_slFontSize = cTypo->addSliderRow(
                "Interface Font Size", "System UI text size in points",
                8.0, 18.0, 0.5, 11.0, [](double v) {
                    char b[16];
                    std::snprintf(b, sizeof(b), "%.1f pt", v);
                    return std::string(b);
                },
                [this](double v) { ifReady([this, v] { m_appearance.send("setSystemFontPointSize", v); }); });

        m_iconThemes = discoverIconThemes();
        m_cmbIcons = cTypo->addComboRow("Icon Theme", "", m_iconThemes, [this](int idx) {
            ifReady([this, idx] {
                if (idx >= 0 && idx < int(m_iconThemes.size()))
                    m_appearance.send("setIconTheme", m_iconThemes[idx]);
            });
        });

        m_cursorThemes = discoverCursorThemes();
        m_cmbCursors = cTypo->addComboRow("Cursor Theme", "", m_cursorThemes, [this](int idx) {
            ifReady([this, idx] {
                if (idx >= 0 && idx < int(m_cursorThemes.size()))
                    m_appearance.send("setCursorTheme", m_cursorThemes[idx]);
            });
        });

        m_cmbCursorSize = cTypo->addComboRow("Cursor Size", "", {"24 px", "32 px", "36 px", "48 px"}, [this](int idx) {
            static const int kSizes[] = {24, 32, 36, 48};
            ifReady([this, idx] {
                if (idx >= 0 && idx < 4)
                    m_appearance.send("setCursorSize", int32_t(kSizes[idx]));
            });
        });

        // ====================================================================
        // 2. Dock
        // ====================================================================
        PageColumn* pDock = addPage("Dock", accent::purple, "dock.svg");
        pDock->addSection("Dock Layout & Behavior", "Changes apply live to the Cutefish Dock");
        auto* cDock = pDock->addCard();

        m_cmbDockDir = cDock->addComboRow("Dock Position", "", {"Left", "Bottom", "Right"}, [this](int idx) {
            ifReady([this, idx] { m_dock.send("setDirection", int32_t(idx)); });
        });
        m_cmbDockStyle = cDock->addComboRow("Dock Style", "", {"Floating Rounded", "Full-Width Panel"}, [this](int idx) {
            ifReady([this, idx] { m_dock.send("setStyle", int32_t(idx)); });
        });
        m_cmbDockVis = cDock->addComboRow("Dock Visibility", "",
                                          {"Always Show", "Always Hide", "Smart Auto-Hide (Intellihide)"},
                                          [this](int idx) {
                                              ifReady([this, idx] { m_dock.send("setVisibility", int32_t(idx)); });
                                          });
        m_cmbDockMin = cDock->addComboRow("Minimize Animation", "", {"Scale", "Genie"}, [this](int idx) {
            ifReady([this, idx] { m_dock.send("setMinimizeEffect", int32_t(idx)); });
        });
        m_swDockMinArea = cDock->addSwitchRow("Show Minimized Windows Area",
                                              "Keep a dock section for minimized windows",
                                              [this](bool v) { ifReady([this, v] { m_dock.send("setMinimizedArea", v); }); });

        pDock->addSection("Dock Sizing & Glass Tint");
        auto* cDockSz = pDock->addCard();
        m_slDockIcon = cDockSz->addSliderRow(
                "Icon Size", "48–56 px recommended for tablet touch",
                32, 72, 2, 48, [](double v) { return std::to_string(int(std::lround(v))) + " px"; },
                [this](double v) { ifReady([this, v] { m_dock.send("setIconSize", int32_t(std::lround(v))); }); });

        m_slDockMag = cDockSz->addSliderRow(
                "Magnified Icon Size", "Peak hover/touch magnification",
                48, 96, 2, 64, [](double v) { return std::to_string(int(std::lround(v))) + " px"; },
                [this](double v) { ifReady([this, v] { m_dock.send("setMagnifiedIconSize", int32_t(std::lround(v))); }); });

        m_slDockTint = cDockSz->addSliderRow(
                "Dock Glass Tint", "0% clear glass to 100% heavy frost tint",
                0.0, 1.0, 0.05, 0.5, [](double v) { return std::to_string(int(std::lround(v * 100))) + "%"; },
                [this](double v) { ifReady([this, v] { m_dock.send("setGlassTint", v); }); });

        // ====================================================================
        // 3. Menu Bar & Display
        // ====================================================================
        PageColumn* pBar = addPage("Menu Bar & Display", accent::orange, "menubar.svg");
        pBar->addSection("Top Menu Bar");
        auto* cBar = pBar->addCard();

        m_swBarBatt = cBar->addSwitchRow("Show Battery Percentage", "", [this](bool v) {
            ifReady([this, v] { m_menuBar.send("setBatteryPercentage", v); });
        });
        m_swBarBg = cBar->addSwitchRow("Show Menu Bar Background",
                                       "Off keeps the top bar cleanly transparent over wallpaper",
                                       [this](bool v) { ifReady([this, v] { m_menuBar.send("setBackgroundShown", v); }); });

        pBar->addSection("Night Light & Panel");
        auto* cDisp = pBar->addCard();
        m_swNightLight = cDisp->addSwitchRow("Night Light", "Reduce blue light with warm color temperature",
                                             [this](bool v) { ifReady([this, v] { m_nightLight.send("setEnabled", v); }); });
        m_slNlTemp = cDisp->addSliderRow(
                "Night Light Warmth", "Higher = warmer amber tint",
                0.0, 1.0, 0.05, 0.6, [](double v) { return std::to_string(int(std::lround(v * 100))) + "%"; },
                [this](double v) { ifReady([this, v] { m_nightLight.send("setTemperature", v); }); });

        m_swAutoBright = cDisp->addSwitchRow("Adaptive Auto-Brightness",
                                             "Smooth Lenovo TB520FU ambient light curve",
                                             [this](bool v) { ifReady([this, v] { m_tablet.send("setAutoBrightness", v); }); });
        m_swDt2w = cDisp->addSwitchRow("Double-Tap Screen to Wake",
                                       "Wake the display from sleep with a Novatek double tap",
                                       [this](bool v) { ifReady([this, v] { m_tablet.send("setDoubleTapWake", v); }); });
        m_cmbCabc = cDisp->addComboRow("Adaptive Backlight Contrast (CABC)", "",
                                       {"Off", "UI", "Still Image", "Moving Video"}, [this](int idx) {
                                           static const char* const kModes[] = {"off", "ui", "still", "moving"};
                                           ifReady([this, idx] {
                                               if (idx >= 0 && idx < 4)
                                                   m_tablet.send("setCabcMode", std::string(kModes[idx]));
                                           });
                                       });

        // ====================================================================
        // System monitor
        // ====================================================================
        PageColumn* pMon = addPage("System Monitor", accent::blue, "general.svg");
        pMon->addSection("Menu Bar Monitor", "Live CPU, memory, temperature, and network in the top bar");
        auto* cMon = pMon->addCard();
        m_swMonitor = cMon->addSwitchRow("Show Monitor in Menu Bar",
                                         "CPU, RAM, and temperature stay visible while Cutefish is running",
                                         [this](bool v) { ifReady([this, v] { setMonitorRunning(v); }); });
        m_swMonCompact = cMon->addSwitchRow("Compact Bar", "Show only the first enabled reading",
                                            [this](bool v) { ifReady([this, v] { saveMonitor("compact", v); }); });
        m_cmbMonStyle = cMon->addComboRow("Bar Style", "Icon only still shows the values, without the CPU and RAM labels",
                                          {"Icon only", "Icon + text", "Text only"},
                                          [this](int idx) {
                                              ifReady([this, idx] {
                                                  const char* styles[] = {"icon", "both", "text"};
                                                  if (idx >= 0 && idx < 3)
                                                      saveMonitor("style", styles[idx]);
                                              });
                                          });
        m_cmbMonInterval = cMon->addComboRow("Refresh Interval", "", {"1 second", "2 seconds", "5 seconds"},
                                             [this](int idx) {
                                                 ifReady([this, idx] {
                                                     const int seconds[] = {1, 2, 5};
                                                     if (idx >= 0 && idx < 3)
                                                         saveMonitor("interval", seconds[idx]);
                                                 });
                                             });

        pMon->addSection("Readings in the Bar");
        auto* cRead = pMon->addCard();
        m_swMonCpu = cRead->addSwitchRow("CPU", "", [this](bool v) { ifReady([this, v] { saveMonitor("showCpu", v); }); });
        m_swMonRam = cRead->addSwitchRow("Memory", "", [this](bool v) { ifReady([this, v] { saveMonitor("showRam", v); }); });
        m_swMonTemp = cRead->addSwitchRow("CPU Temperature", "", [this](bool v) { ifReady([this, v] { saveMonitor("showTemp", v); }); });
        m_swMonGpu = cRead->addSwitchRow("GPU Clock", "", [this](bool v) { ifReady([this, v] { saveMonitor("showGpu", v); }); });
        m_swMonBatt = cRead->addSwitchRow("Battery", "", [this](bool v) { ifReady([this, v] { saveMonitor("showBattery", v); }); });
        m_swMonNet = cRead->addSwitchRow("Download Speed", "", [this](bool v) { ifReady([this, v] { saveMonitor("showNet", v); }); });

        pMon->addSection("Live Readings");
        auto* cLive = pMon->addCard();
        m_monCpu = cLive->addRow("CPU", "—");
        m_monRam = cLive->addRow("Memory", "—");
        m_monTemp = cLive->addRow("CPU Temperature", "—");
        m_monGpu = cLive->addRow("GPU", "—");
        m_monBatt = cLive->addRow("Battery", "—");
        m_monDisk = cLive->addRow("Disk", "—");
        cLive->addButtonRow("Open System Monitor", "Full process list, resources, and history",
                            "Open", [] { spawnDetached({"cutefish-system-monitor"}); });

        // ====================================================================
        // 4. Tablet & Keyboard
        // ====================================================================
        PageColumn* pTab = addPage("Tablet & Keyboard", accent::green, "touchscreen.svg");
        pTab->addSection("Orientation & Touch Gestures");
        auto* cTab = pTab->addCard();

        m_rowOri = cTab->addRow("Current Sensor Orientation", "Landscape (Normal)");
        m_rowPhysKb = cTab->addRow("Physical / Folio Keyboard", "Not connected");

        m_swAutoRotate = cTab->addSwitchRow("Auto-Rotate Screen",
                                            "Automatically pauses when a physical keyboard is attached",
                                            [this](bool v) { ifReady([this, v] { m_tablet.send("setAutoRotate", v); }); });
        m_swGestures = cTab->addSwitchRow("Edge & Multi-Finger Touch Gestures",
                                          "Bottom-edge Dock/Overview/Launchpad, top-edge Control/Notifications, 3-finger swipes",
                                          [this](bool v) { ifReady([this, v] { m_tablet.send("setEdgeGestures", v); }); });

        pTab->addSection("On-Screen Keyboard (LapisKeyboard v2)");
        auto* cOsk = pTab->addCard();
        m_swOskAuto = cOsk->addSwitchRow("Auto-Show on Text Fields", "", [this](bool v) {
            ifReady([this, v] { m_tablet.send("setOskAutoShow", v); });
        });
        m_swOskHideKb = cOsk->addSwitchRow("Auto-Hide with Physical Keyboard", "", [this](bool v) {
            ifReady([this, v] { m_tablet.send("setOskHideWithPhysicalKeyboard", v); });
        });
        m_swOskSplit = cOsk->addSwitchRow("Split Thumb Layout", "Easier two-thumb typing in landscape",
                                          [this](bool v) { ifReady([this, v] { m_tablet.send("setOskSplit", v); }); });
        m_swOskSound = cOsk->addSwitchRow("Key Click Sound", "Low-latency tactile click audio (no vibration)",
                                          [this](bool v) { ifReady([this, v] { m_tablet.send("setOskSoundEnabled", v); }); });
        m_slOskVol = cOsk->addSliderRow(
                "Key Click Volume", "0% silent to 100% loud",
                0, 100, 5, 55, [](double v) { return std::to_string(int(std::lround(v))) + "%"; },
                [this](double v) { ifReady([this, v] { m_tablet.send("setOskSoundVolume", int32_t(std::lround(v))); }); });
        m_swOskGlass = cOsk->addSwitchRow("Cutefish Glass Theme", "Frosted Cutefish glass behind the keys",
                                          [this](bool v) { ifReady([this, v] { m_tablet.send("setOskGlass", v); }); });
        m_slOskOpacity = cOsk->addSliderRow(
                "Keyboard Opacity", "How solid the glass and keys look",
                40, 100, 4, 88, [](double v) { return std::to_string(int(std::lround(v))) + "%"; },
                [this](double v) { ifReady([this, v] { m_tablet.send("setOskOpacity", int32_t(std::lround(v))); }); });
        m_swOskNumberRow = cOsk->addSwitchRow("Show Number Row", "Keep Backspace when the numbers are hidden",
                                              [this](bool v) { ifReady([this, v] { m_tablet.send("setOskNumberRow", v); }); });
        m_swOskPreview = cOsk->addSwitchRow("Key Press Preview", "",
                                            [this](bool v) { ifReady([this, v] { m_tablet.send("setOskKeyPreview", v); }); });
        m_swOskToolbar = cOsk->addSwitchRow("Show Editing Toolbar", "Select all, cut, copy, paste, language, and hide",
                                            [this](bool v) { ifReady([this, v] { m_tablet.send("setOskToolbar", v); }); });
        m_cmbOskOneHand = cOsk->addComboRow("One-Handed Layout", "Dock a narrower keyboard to one side",
                                            {"Off", "Left", "Right"},
                                            [this](int idx) {
                                                ifReady([this, idx] {
                                                    const char* ids[] = {"off", "left", "right"};
                                                    if (idx >= 0 && idx < 3)
                                                        m_tablet.send("setOskOneHand", std::string(ids[idx]));
                                                });
                                            });

        pTab->addSection("Tablet Modes");
        auto* cModes = pTab->addCard();
        m_swGameMode = cModes->addSwitchRow("Game Mode", "Disables system gestures. Hold both volume buttons for 3 seconds to toggle.",
                             [this](bool v) { ifReady([this, v] { m_tablet.send("setGameMode", v); }); });
        m_swReadingMode = cModes->addSwitchRow("Reading Mode", "Hide the dock while reading",
                             [this](bool v) { ifReady([this, v] { m_tablet.send("setReadingMode", v); }); });
        m_swTapMinimize = cModes->addSwitchRow("Tap Dock App to Minimize", "",
                             [this](bool v) { ifReady([this, v] { m_tablet.send("setTapMinimize", v); }); });
        m_swOskFloating = cModes->addSwitchRow("Floating Keyboard", "",
                             [this](bool v) { ifReady([this, v] { m_tablet.send("setOskFloating", v); }); });
        m_swOskHaptic = cModes->addSwitchRow("Keyboard Vibration", "",
                             [this](bool v) { ifReady([this, v] { m_tablet.send("setOskHaptic", v); }); });
        m_swTextActions = cModes->addSwitchRow("Floating Text Actions", "",
                             [this](bool v) { ifReady([this, v] { m_tablet.send("setTextActions", v); }); });
        m_swDoubleTapSleep = cModes->addSwitchRow("Two-Finger Double Tap to Sleep", "",
                             [this](bool v) { ifReady([this, v] { m_tablet.send("setDoubleTapSleep", v); }); });

        pTab->addSection("Quick Shell Actions");
        auto* cAct = pTab->addCard();
        auto* actRow = cAct->addRow("Test Actions", "Trigger Cutefish shell features directly");
        actRow->setTrailing<ActionButtonsStrip>(std::vector<std::pair<std::string, std::function<void()>>>{
                {"Keyboard", [this] { m_tablet.send("toggleKeyboard"); }},
                {"Overview", [this] { m_shortcuts.send("performAction", std::string("toggle-overview")); }},
                {"Screenshot", [this] { m_screenshot.send("startCaptureMode"); }},
                {"Control", [this] { m_tablet.send("toggleControlCenter"); }},
        });

        // ====================================================================
        // 5. Lapis Hardware & Power
        // ====================================================================
        PageColumn* pHw = addPage("Hardware & Power", accent::pink, "battery.svg");
        pHw->addSection("Power & Battery");
        auto* cPwr = pHw->addCard();

        m_cmbPowerProf = cPwr->addComboRow("Power Profile", "", {"Power Saver", "Balanced", "Performance"},
                                           [this](int idx) {
                                               static const char* const kProfs[] = {"power-saver", "balanced", "performance"};
                                               ifReady([this, idx] {
                                                   if (idx >= 0 && idx < 3)
                                                       m_powerProfiles.setProperty("ActiveProfile",
                                                                                   base::dbus::Variant(std::string(kProfs[idx])));
                                               });
                                           });

        m_cmbCharge = cPwr->addComboRow("Battery Charge Limit", "Protect battery longevity while plugged in",
                                        {"Conservation (80%)", "Balanced (85%)", "Travel (95%)", "Full (100%)"},
                                        [this](int idx) {
                                            static const int kStarts[] = {75, 80, 90, 95};
                                            static const int kEnds[] = {80, 85, 95, 100};
                                            ifReady([this, idx] {
                                                if (idx >= 0 && idx < 4) {
                                                    m_tablet.send("setChargeLimit", int32_t(kStarts[idx]), int32_t(kEnds[idx]));
                                                    showToast("Battery charge limit set to " + std::to_string(kEnds[idx]) + "%");
                                                }
                                            });
                                        });

        m_cmbBattOff = cPwr->addComboRow("Screen Off on Battery", "", kTimeoutLabels, [this](int idx) {
            ifReady([this, idx] {
                if (idx >= 0 && idx < int(kTimeouts.size()))
                    m_power.send("setBatteryScreenOff", int32_t(kTimeouts[idx]));
            });
        });

        m_cmbAcOff = cPwr->addComboRow("Screen Off When Plugged In", "", kTimeoutLabels, [this](int idx) {
            ifReady([this, idx] {
                if (idx >= 0 && idx < int(kTimeouts.size()))
                    m_power.send("setACScreenOff", int32_t(kTimeouts[idx]));
            });
        });

        m_swAcNoSleep = cPwr->addSwitchRow("Prevent Sleep While Plugged In", "", [this](bool v) {
            ifReady([this, v] { m_power.send("setACPreventSleep", v); });
        });

        pHw->addSection("Dolby Atmos & Rear Flashlight");
        auto* cAudio = pHw->addCard();
        m_swDolby = cAudio->addSwitchRow("Dolby Atmos Spatial Audio", "", [this](bool v) {
            ifReady([this, v] { m_tablet.send("setDolbyEnabled", v); });
        });
        m_cmbDolbyProf = cAudio->addComboRow("Dolby Atmos Profile", "",
                                             {"Dynamic", "Movie", "Music", "Voice", "Game"}, [this](int idx) {
                                                 static const char* const kProfs[] = {"dynamic", "movie", "music", "voice", "game"};
                                                 ifReady([this, idx] {
                                                     if (idx >= 0 && idx < 5)
                                                         m_tablet.send("setDolbyProfile", std::string(kProfs[idx]));
                                                 });
                                             });
        m_swFlash = cAudio->addSwitchRow("Rear Flashlight", "", [this](bool v) {
            ifReady([this, v] { m_tablet.send("setFlashlight", v); });
        });
        m_slFlash = cAudio->addSliderRow(
                "Flashlight Brightness", "LED torch output level",
                10, 100, 5, 45, [](double v) { return std::to_string(int(std::lround(v))) + "%"; },
                [this](double v) { ifReady([this, v] { m_tablet.send("setFlashlightLevel", int32_t(std::lround(v))); }); });

        // ====================================================================
        // 6. System & Portals
        // ====================================================================
        PageColumn* pSys = addPage("System & Portals", accent::grey, "general.svg");
        pSys->addSection("Session Services & Portals");
        auto* cSvc = pSys->addCard();
        m_svcPortal = cSvc->addRow("Desktop Portal (GTK4 Dark Mode / FileChooser)", "Checking...");
        m_svcCutefishPortal = cSvc->addRow("Cutefish Portal Backend", "Checking...");
        m_svcDolby = cSvc->addRow("Dolby Atmos Audio Daemon", "Checking...");
        m_svcFolio = cSvc->addRow("Folio Cover Sleep Daemon", "Checking...");

        pSys->addSection("Maintenance & One-Tap Presets");
        auto* cMaint = pSys->addCard();
        cMaint->addButtonRow("Sync GTK Dark Mode & Restart Portals",
                             "Ensures GTK3, GTK4, libadwaita, and Flatpak apps match Cutefish Dark Mode",
                             "Fix & Sync", [this] { fixPortals(); });
        cMaint->addButtonRow("Apply Recommended Lapis Tablet Defaults",
                             "48 px Dock, Smart Auto-Hide, Dark Mode, Liquid Glass Look, Auto-Rotate & Gestures ON",
                             "Apply Preset", [this] { applyTabletDefaults(); });
        cMaint->addButtonRow("Refresh All Status & Settings",
                             "Re-read live compositor, portal, and hardware values",
                             "Refresh", [this] {
                                 reloadAll();
                                 showToast("Refreshed live settings");
                             });

        pSys->addSection("Companion Apps");
        auto* cTools = pSys->addCard();
        cTools->addLinkRow("Cutefish Settings", "System settings, Wi-Fi, Bluetooth, Display, and Tablet & Touch",
                           [] { spawnDetached({"cutefish-settings"}); });
        cTools->addLinkRow("Lapis Control", "Hardware telemetry, battery health, and gyroscope calibration",
                           [] { spawnDetached({"lapis-control"}); });
        cTools->addLinkRow("Tab Pen Pro Settings", "Configure stylus buttons, hover actions, and battery status",
                           [] { spawnDetached({"lapis-pen-settings"}); });
        cTools->addLinkRow("Dolby Atmos Equalizer", "10-band graphic EQ and spatial audio tuning",
                           [] { spawnDetached({"lapis-dolby-settings"}); });
    }

    void applyLookPreset(int idx)
    {
        if (idx < 0 || idx >= int(kLookPresets.size()))
            return;
        const auto& preset = kLookPresets[idx];
        if (preset.json)
            writeLookPack(preset.id, preset.json);
        m_appearance.send("setLook", std::string(preset.id));
        m_appearance.send("reloadLook");
        showToast(std::string("Applied ") + preset.label);
    }

    void applyCustomLook()
    {
        const double blur = std::clamp(m_slGlassBlur.slider->value(), 0.0, 8.0);
        const double refr = std::clamp(m_slGlassRefr.slider->value(), 0.0, 100.0);
        const bool sep = m_cmbCcModules->currentIndex() == 1;
        const bool lens = m_cmbCcKnob->currentIndex() == 1;
        const bool barOsd = m_cmbOsdPos->currentIndex() == 1;
        const double chroma = std::clamp(refr / 1000.0, 0.0, 0.09);
        const double bevel = std::clamp(4.0 + refr * 0.26, 2.0, 36.0);
        const double depth = std::clamp(refr * 0.55, 0.0, 60.0);
        const char* rimStyle = refr >= 20.0 ? "reflection" : "line";

        std::ostringstream ss;
        ss << "{\n"
           << "  \"dock\": {\n"
           << "    \"radius\": 0.36, \"shadow\": 0.72,\n"
           << "    \"material\": { \"blur\": " << blur << ", \"refraction\": " << refr
           << ", \"chroma\": " << chroma << ", \"saturation\": " << (blur > 0.5 ? 1.35 : 1.0)
           << ", \"rim\": " << (refr >= 20.0 ? 0.7 : 0.25) << ", \"rim_style\": \"" << rimStyle
           << "\", \"bevel\": " << bevel << ", \"depth\": " << depth << " }\n"
           << "  },\n"
           << "  \"controlcenter\": {\n"
           << "    \"modules\": \"" << (sep ? "separate" : "grouped") << "\",\n"
           << "    \"knob\": \"" << (lens ? "lens" : "solid") << "\",\n"
           << "    \"details\": \"" << (sep ? "from_module" : "slide") << "\",\n"
           << "    \"module_on\": \"accent\", \"radius\": 24, \"module_radius\": " << (sep ? 22 : 16)
           << ", \"media_radius\": " << (sep ? 22 : 16) << ",\n"
           << "    \"frost\": { \"blur\": " << blur << ", \"spread\": " << (blur > 0.5 ? 90 : 0) << ", \"shade\": 0.16 },\n"
           << "    \"material\": { \"blur\": " << blur << ", \"refraction\": " << (refr * 0.85)
           << ", \"chroma\": " << (chroma * 0.8) << ", \"saturation\": 1.28, \"rim\": 0.6, \"rim_style\": \""
           << rimStyle << "\", \"bevel\": " << bevel << ", \"depth\": " << (depth * 0.8) << " },\n"
           << "    \"module\": { \"blur\": " << blur << ", \"refraction\": " << (refr * 0.8)
           << ", \"chroma\": " << (chroma * 0.7) << ", \"saturation\": 1.25, \"rim\": 0.58, \"rim_style\": \""
           << rimStyle << "\", \"bevel\": " << bevel << ", \"depth\": " << (depth * 0.75) << " }\n"
           << "  },\n"
           << "  \"menubar_panel\": { \"radius\": 20, \"material\": { \"blur\": " << blur
           << ", \"refraction\": " << (refr * 0.7) << ", \"saturation\": 1.25, \"rim\": 0.5, \"rim_style\": \""
           << rimStyle << "\" } },\n"
           << "  \"osd\": { \"position\": \"" << (barOsd ? "bar_item" : "top")
           << "\", \"radius\": 22, \"material\": { \"blur\": " << blur
           << ", \"refraction\": " << (refr * 0.7) << ", \"rim\": 0.5, \"rim_style\": \"" << rimStyle << "\" } }\n"
           << "}\n";

        writeLookPack("lapis/custom", ss.str());
        m_appearance.send("setLook", std::string("lapis/custom"));
        m_appearance.send("reloadLook");
        showToast("Applied Custom Glass Look");
    }

    void fixPortals()
    {
        m_bgJob = base::runInThread(
                []() -> int {
                    runProcessCapture({"systemctl", "--user", "start", "cutefish-session.target"});
                    runProcessCapture({"systemctl", "--user", "restart",
                                       "xdg-desktop-portal-cutefish.service", "xdg-desktop-portal.service"});
                    return 0;
                },
                [this](int) {
                    reloadAll();
                    showToast("Desktop portals restarted & GTK dark mode synced");
                });
    }

    void applyTabletDefaults()
    {
        m_appearance.send("setDarkMode", true);
        m_appearance.send("setContinuousCorners", true);
        m_appearance.send("setColoredWindowControls", true);
        m_dock.send("setDirection", int32_t(1));
        m_dock.send("setStyle", int32_t(0));
        m_dock.send("setVisibility", int32_t(2));
        m_dock.send("setIconSize", int32_t(48));
        m_dock.send("setMagnifiedIconSize", int32_t(66));
        m_menuBar.send("setBatteryPercentage", true);
        m_menuBar.send("setBackgroundShown", false);
        m_tablet.send("setAutoRotate", true);
        m_tablet.send("setEdgeGestures", true);
        m_tablet.send("setOskAutoShow", true);
        m_tablet.send("setOskHideWithPhysicalKeyboard", true);
        m_tablet.send("setOskSoundEnabled", true);
        m_tablet.send("setOskSoundVolume", int32_t(55));
        m_tablet.send("setAutoBrightness", true);
        applyLookPreset(1); // Liquid Glass (Tahoe)
        reloadAll();
        showToast("Applied Lapis Tablet + Liquid Glass preset");
    }

    void reloadAll()
    {
        m_loading = true;

        // Appearance
        if (auto map = m_appearance.getAll().value<base::dbus::VariantMap>()) {
            m_swDark->setChecked(propOr(*map, "isDarkMode", true));
            m_cmbDarkSched->setCurrentIndex(std::clamp(int(propOr<int32_t>(*map, "darkModeSchedule", 0)), 0, 1));
            m_accentStrip->setSelected(std::clamp(int(propOr<int32_t>(*map, "accentColor", 0)), 0, 6));
            m_swColoredCtl->setChecked(propOr(*map, "coloredWindowControls", true));
            m_swSquircle->setChecked(propOr(*map, "continuousCorners", true));
            m_swReduceTrans->setChecked(propOr(*map, "reduceTransparency", false));

            const std::string look = propOr<std::string>(*map, "look", "");
            int lookIdx = 0;
            for (int i = 0; i < int(kLookPresets.size()); ++i) {
                if (look == kLookPresets[i].id) {
                    lookIdx = i;
                    break;
                }
            }
            m_cmbLook->setCurrentIndex(lookIdx);

            const std::string font = propOr<std::string>(*map, "systemFont", "Inter");
            if (auto it = std::find(m_fonts.begin(), m_fonts.end(), font); it != m_fonts.end())
                m_cmbFont->setCurrentIndex(int(it - m_fonts.begin()));
            m_slFontSize.setValue(propOr<double>(*map, "systemFontPointSize", 11.0));

            const std::string icon = propOr<std::string>(*map, "iconTheme", "Cutefish");
            if (auto it = std::find(m_iconThemes.begin(), m_iconThemes.end(), icon); it != m_iconThemes.end())
                m_cmbIcons->setCurrentIndex(int(it - m_iconThemes.begin()));

            const std::string cur = propOr<std::string>(*map, "cursorTheme", "default");
            if (auto it = std::find(m_cursorThemes.begin(), m_cursorThemes.end(), cur); it != m_cursorThemes.end())
                m_cmbCursors->setCurrentIndex(int(it - m_cursorThemes.begin()));

            const int curSz = propOr<int32_t>(*map, "cursorSize", 24);
            m_cmbCursorSize->setCurrentIndex(curSz <= 26 ? 0 : curSz <= 34 ? 1 : curSz <= 40 ? 2 : 3);
        }
        {
            base::Settings s(base::paths::cutefishConfig("services"));
            if (m_cmbButtonPos)
                m_cmbButtonPos->setCurrentIndex(
                        std::clamp(int(s.intValue("Appearance/WindowButtonsPosition", 0)), 0, 1));
            if (m_swFullscreenBtn)
                m_swFullscreenBtn->setChecked(s.boolValue("Appearance/FullscreenButton", true));
        }

        // Dock & MenuBar from shell.conf
        {
            base::Settings s(base::paths::cutefishConfig("shell"));
            m_cmbDockDir->setCurrentIndex(std::clamp(int(s.intValue("Dock/Direction", 1)), 0, 2));
            m_cmbDockStyle->setCurrentIndex(std::clamp(int(s.intValue("Dock/Style", 0)), 0, 1));
            m_cmbDockVis->setCurrentIndex(std::clamp(int(s.intValue("Dock/Visibility", 2)), 0, 2));
            m_cmbDockMin->setCurrentIndex(std::clamp(int(s.intValue("Dock/MinimizeEffect", 1)), 0, 1));
            m_swDockMinArea->setChecked(s.boolValue("Dock/MinimizedArea", true));
            m_slDockIcon.setValue(double(s.intValue("Dock/IconSize", 48)));
            m_slDockMag.setValue(double(s.intValue("Dock/MagnifiedIconSize", 64)));
            m_slDockTint.setValue(s.doubleValue("Dock/GlassTint", 0.5));

            m_swBarBatt->setChecked(s.boolValue("MenuBar/BatteryPercentage", true));
            m_swBarBg->setChecked(s.boolValue("MenuBar/ShowBackground", false));
        }

        // Night Light
        if (auto map = m_nightLight.getAll().value<base::dbus::VariantMap>()) {
            m_swNightLight->setChecked(propOr(*map, "enabled", false));
            m_slNlTemp.setValue(propOr<double>(*map, "temperature", 0.6));
        }

        // Power from services.conf
        {
            base::Settings s(base::paths::cutefishConfig("services"));
            const int bOff = int(s.intValue("Power/BatteryScreenOff", 300));
            const int aOff = int(s.intValue("Power/ACScreenOff", 1200));
            if (auto it = std::find(kTimeouts.begin(), kTimeouts.end(), bOff); it != kTimeouts.end())
                m_cmbBattOff->setCurrentIndex(int(it - kTimeouts.begin()));
            if (auto it = std::find(kTimeouts.begin(), kTimeouts.end(), aOff); it != kTimeouts.end())
                m_cmbAcOff->setCurrentIndex(int(it - kTimeouts.begin()));
            m_swAcNoSleep->setChecked(s.boolValue("Power/ACPreventSleep", false));
        }

        // Power Profile
        if (auto prof = m_powerProfiles.property<std::string>("ActiveProfile")) {
            m_cmbPowerProf->setCurrentIndex(*prof == "power-saver" ? 0 : *prof == "performance" ? 2 : 1);
        }

        // LapisTablet1
        if (auto map = m_tablet.getAll().value<base::dbus::VariantMap>()) {
            const std::string ori = propOr<std::string>(*map, "orientation", "normal");
            m_rowOri->setSubtitle(ori == "left-up"    ? "Portrait (90°)"
                                  : ori == "bottom-up" ? "Landscape Inverted (180°)"
                                  : ori == "right-up"  ? "Portrait (270°)"
                                                       : "Landscape (Normal)");
            m_rowPhysKb->setSubtitle(propOr(*map, "physicalKeyboardAttached", false)
                                             ? "Connected (Auto-Rotate & OSK paused)"
                                             : "Not connected");
            m_swAutoRotate->setChecked(propOr(*map, "autoRotate", true));
            m_swGameMode->setChecked(propOr(*map, "gameMode", false));
            if (m_swReadingMode) m_swReadingMode->setChecked(propOr(*map, "readingMode", false));
            if (m_swTapMinimize) m_swTapMinimize->setChecked(propOr(*map, "tapMinimize", true));
            if (m_swOskFloating) m_swOskFloating->setChecked(propOr(*map, "oskFloating", false));
            if (m_swOskHaptic) m_swOskHaptic->setChecked(propOr(*map, "oskHaptic", true));
            if (m_swTextActions) m_swTextActions->setChecked(propOr(*map, "textActions", true));
            if (m_swDoubleTapSleep) m_swDoubleTapSleep->setChecked(propOr(*map, "doubleTapSleep", true));
            m_swGestures->setChecked(propOr(*map, "edgeGestures", true));
            m_swOskAuto->setChecked(propOr(*map, "oskAutoShow", true));
            m_swOskHideKb->setChecked(propOr(*map, "oskHideWithPhysicalKeyboard", true));
            m_swOskSplit->setChecked(propOr(*map, "oskSplit", false));
            m_swOskSound->setChecked(propOr(*map, "oskSoundEnabled", true));
            m_slOskVol.setValue(double(propOr<int32_t>(*map, "oskSoundVolume", 55)));
            if (m_swOskGlass) m_swOskGlass->setChecked(propOr(*map, "oskGlass", true));
            m_slOskOpacity.setValue(double(propOr<int32_t>(*map, "oskOpacity", 88)));
            if (m_swOskNumberRow) m_swOskNumberRow->setChecked(propOr(*map, "oskNumberRow", true));
            if (m_swOskPreview) m_swOskPreview->setChecked(propOr(*map, "oskKeyPreview", true));
            if (m_swOskToolbar) m_swOskToolbar->setChecked(propOr(*map, "oskToolbar", true));
            if (m_cmbOskOneHand) {
                const std::string hand = propOr<std::string>(*map, "oskOneHand", "off");
                m_cmbOskOneHand->setCurrentIndex(hand == "left" ? 1 : hand == "right" ? 2 : 0);
            }
            m_swAutoBright->setChecked(propOr(*map, "autoBrightness", true));
            m_swDt2w->setChecked(propOr(*map, "doubleTapWake", false));

            const std::string cabc = propOr<std::string>(*map, "cabcMode", "off");
            m_cmbCabc->setCurrentIndex(cabc == "ui" ? 1 : cabc == "still" ? 2 : cabc == "moving" ? 3 : 0);

            m_swDolby->setChecked(propOr(*map, "dolbyEnabled", true));
            const std::string dprof = propOr<std::string>(*map, "dolbyProfile", "dynamic");
            m_cmbDolbyProf->setCurrentIndex(dprof == "movie" ? 1
                                            : dprof == "music" ? 2
                                            : dprof == "voice" ? 3
                                            : dprof == "game"  ? 4
                                                               : 0);
            m_swFlash->setChecked(propOr(*map, "flashlight", false));
            m_slFlash.setValue(double(propOr<int32_t>(*map, "flashlightLevel", 45)));

            const int cend = propOr<int32_t>(*map, "chargeEndThreshold", 100);
            m_cmbCharge->setCurrentIndex(cend <= 82 ? 0 : cend <= 88 ? 1 : cend <= 97 ? 2 : 3);
        }

        // Systemd user service statuses (async)
        m_statusJob = base::runInThread(
                []() -> std::array<std::string, 4> {
                    const auto check = [](const char* unit) -> std::string {
                        std::string st = runProcessCapture({"systemctl", "--user", "is-active", unit});
                        return st == "active" ? "Active (running)" : ("State: " + (st.empty() ? "inactive" : st));
                    };
                    return {check("xdg-desktop-portal.service"),
                            check("xdg-desktop-portal-cutefish.service"),
                            check("lapis-dolby.service"),
                            check("lapis-folio.service")};
                },
                [this](std::array<std::string, 4> st) {
                    m_svcPortal->setSubtitle(st[0]);
                    m_svcCutefishPortal->setSubtitle(st[1]);
                    m_svcDolby->setSubtitle(st[2]);
                    m_svcFolio->setSubtitle(st[3]);
                });

        reloadMonitor();
        m_loading = false;
    }

    static std::string monitorConfigPath()
    {
        return base::paths::configHome() + "/lapis-monitor.conf";
    }

    void saveMonitor(const char* key, bool value)
    {
        base::Settings settings(monitorConfigPath());
        settings.setValue(key, value);
        settings.sync();
    }

    void saveMonitor(const char* key, const char* value)
    {
        base::Settings settings(monitorConfigPath());
        settings.setValue(key, std::string_view(value));
        settings.sync();
    }

    void saveMonitor(const char* key, int value)
    {
        base::Settings settings(monitorConfigPath());
        settings.setValue(key, int64_t(value));
        settings.sync();
    }

    static bool monitorProcessRunning()
    {
        return !runProcessCapture({"pgrep", "-x", "lapis-monitor"}).empty();
    }

    static std::string monitorBinary()
    {
        std::error_code ec;
        if (fs::exists("/usr/bin/lapis-monitor", ec))
            return "/usr/bin/lapis-monitor";
        return base::paths::home() + "/.local/bin/lapis-monitor";
    }

    void setMonitorRunning(bool running)
    {
        saveMonitor("enabled", running);
        if (running) {
            runProcessCapture({"systemctl", "--user", "start", "lapis-monitor.service"});
            if (!monitorProcessRunning())
                spawnDetached({monitorBinary()});
        } else {
            runProcessCapture({"systemctl", "--user", "stop", "lapis-monitor.service"});
            runProcessCapture({"pkill", "-TERM", "-x", "lapis-monitor"});
        }
        showToast(running ? "System monitor shown" : "System monitor hidden");
    }

    void reloadMonitor()
    {
        base::Settings settings(monitorConfigPath());
        if (m_swMonCompact) m_swMonCompact->setChecked(settings.boolValue("compact", false));
        if (m_swMonCpu) m_swMonCpu->setChecked(settings.boolValue("showCpu", true));
        if (m_swMonRam) m_swMonRam->setChecked(settings.boolValue("showRam", true));
        if (m_swMonTemp) m_swMonTemp->setChecked(settings.boolValue("showTemp", true));
        if (m_swMonGpu) m_swMonGpu->setChecked(settings.boolValue("showGpu", false));
        if (m_swMonBatt) m_swMonBatt->setChecked(settings.boolValue("showBattery", false));
        if (m_swMonNet) m_swMonNet->setChecked(settings.boolValue("showNet", false));
        const int interval = int(settings.intValue("interval", 2));
        if (m_cmbMonInterval)
            m_cmbMonInterval->setCurrentIndex(interval == 1 ? 0 : interval == 5 ? 2 : 1);
        const std::string style = settings.stringValue("style", "text");
        if (m_cmbMonStyle)
            m_cmbMonStyle->setCurrentIndex(style == "icon" ? 0 : style == "both" ? 1 : 2);
        const bool enabled = settings.boolValue("enabled", true);
        if (m_swMonitor) m_swMonitor->setChecked(enabled && monitorProcessRunning());

        auto readInt = [](const char* path) {
            std::ifstream in(path);
            int value = -1;
            in >> value;
            return value;
        };
        m_monCpu->setSubtitle("See the menu bar");
        std::ifstream mem("/proc/meminfo");
        std::string key;
        long total = 0, available = 0, n = 0;
        while (mem >> key >> n) {
            std::string unit;
            mem >> unit;
            if (key == "MemTotal:") total = n;
            if (key == "MemAvailable:") available = n;
        }
        if (m_monRam && total > 0)
            m_monRam->setSubtitle(std::to_string(int(std::lround(100.0 * (total - available) / total))) + "%");
        int hottest = -1;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator("/sys/class/thermal", ec)) {
            std::ifstream type(entry.path() / "type");
            std::string name;
            if (!(type >> name) || !name.starts_with("cpu") || name.size() < 4 || name[3] < '0' || name[3] > '9')
                continue;
            hottest = std::max(hottest, readInt((entry.path() / "temp").c_str()) / 1000);
        }
        if (m_monTemp) m_monTemp->setSubtitle(hottest > 0 ? std::to_string(hottest) + " °C" : "—");
        const int gpu = readInt("/sys/class/devfreq/3d00000.gpu/cur_freq");
        if (m_monGpu) m_monGpu->setSubtitle(gpu > 0 ? std::to_string(gpu / 1000000) + " MHz" : "—");
        const int battery = readInt("/sys/class/power_supply/qcom-battmgr-bat/capacity");
        if (m_monBatt) m_monBatt->setSubtitle(battery >= 0 ? std::to_string(battery) + "%" : "—");
        if (m_monDisk) {
            const auto sp = fs::space("/", ec);
            if (!ec && sp.capacity > 0) {
                const double usedPct = 100.0 * double(sp.capacity - sp.available) / double(sp.capacity);
                const double freeGiB = double(sp.available) / (1024.0 * 1024.0 * 1024.0);
                char b[64];
                std::snprintf(b, sizeof(b), "%d%% used, %.1f GiB free", int(std::lround(usedPct)), freeGiB);
                m_monDisk->setSubtitle(b);
            } else {
                m_monDisk->setSubtitle("—");
            }
        }
    }

    Window* m_window = nullptr;
    Toast m_toast;
    base::dbus::Proxy m_appearance;
    base::dbus::Proxy m_nightLight;
    base::dbus::Proxy m_power;
    base::dbus::Proxy m_dock;
    base::dbus::Proxy m_menuBar;
    base::dbus::Proxy m_tablet;
    base::dbus::Proxy m_shortcuts;
    base::dbus::Proxy m_screenshot;
    base::dbus::Proxy m_powerProfiles;

    View* m_sidebarPanel = nullptr;
    Label* m_sidebarTitle = nullptr;
    std::vector<SidebarItem*> m_sidebarItems;
    std::vector<std::string> m_pageTitles;
    std::vector<PageColumn*> m_pages;
    int m_activePage = 0;

    ScrollView* m_scroll = nullptr;
    PagesStackView* m_pagesHolder = nullptr;
    HeaderBackdrop* m_backdrop = nullptr;
    WindowHeader* m_header = nullptr;
    View* m_headerBar = nullptr;
    Label* m_headerTitle = nullptr;
    SidebarDivider* m_divider = nullptr;
    double m_sidebarWidth = kSidebarDefault;

    bool m_loading = true;
    base::Subscription m_themeSub;
    base::Job m_bgJob;
    base::Job m_statusJob;

    // Appearance controls
    Switch* m_swDark = nullptr;
    RowComboBox* m_cmbDarkSched = nullptr;
    AccentStrip* m_accentStrip = nullptr;
    Switch* m_swColoredCtl = nullptr;
    RowComboBox* m_cmbButtonPos = nullptr;
    Switch* m_swFullscreenBtn = nullptr;
    Switch* m_swSquircle = nullptr;
    Switch* m_swReduceTrans = nullptr;
    RowComboBox* m_cmbLook = nullptr;
    TweakCard::SliderHandle m_slGlassBlur;
    TweakCard::SliderHandle m_slGlassRefr;
    RowComboBox* m_cmbCcModules = nullptr;
    RowComboBox* m_cmbCcKnob = nullptr;
    RowComboBox* m_cmbOsdPos = nullptr;
    std::vector<std::string> m_fonts;
    RowComboBox* m_cmbFont = nullptr;
    TweakCard::SliderHandle m_slFontSize;
    std::vector<std::string> m_iconThemes;
    RowComboBox* m_cmbIcons = nullptr;
    std::vector<std::string> m_cursorThemes;
    RowComboBox* m_cmbCursors = nullptr;
    RowComboBox* m_cmbCursorSize = nullptr;

    // Dock controls
    RowComboBox* m_cmbDockDir = nullptr;
    RowComboBox* m_cmbDockStyle = nullptr;
    RowComboBox* m_cmbDockVis = nullptr;
    RowComboBox* m_cmbDockMin = nullptr;
    Switch* m_swDockMinArea = nullptr;
    TweakCard::SliderHandle m_slDockIcon;
    TweakCard::SliderHandle m_slDockMag;
    TweakCard::SliderHandle m_slDockTint;

    // MenuBar & Display controls
    Switch* m_swBarBatt = nullptr;
    Switch* m_swBarBg = nullptr;
    Switch* m_swNightLight = nullptr;
    TweakCard::SliderHandle m_slNlTemp;
    Switch* m_swAutoBright = nullptr;
    Switch* m_swDt2w = nullptr;
    RowComboBox* m_cmbCabc = nullptr;

    Switch* m_swMonitor = nullptr;
    Switch* m_swMonCompact = nullptr;
    Switch* m_swMonCpu = nullptr;
    Switch* m_swMonRam = nullptr;
    Switch* m_swMonTemp = nullptr;
    Switch* m_swMonGpu = nullptr;
    Switch* m_swMonBatt = nullptr;
    Switch* m_swMonNet = nullptr;
    RowComboBox* m_cmbMonInterval = nullptr;
    RowComboBox* m_cmbMonStyle = nullptr;
    TweakRow* m_monCpu = nullptr;
    TweakRow* m_monRam = nullptr;
    TweakRow* m_monTemp = nullptr;
    TweakRow* m_monGpu = nullptr;
    TweakRow* m_monBatt = nullptr;
    TweakRow* m_monDisk = nullptr;

    // Tablet & Keyboard controls
    TweakRow* m_rowOri = nullptr;
    TweakRow* m_rowPhysKb = nullptr;
    Switch* m_swAutoRotate = nullptr;
    Switch* m_swGameMode = nullptr;
    Switch* m_swReadingMode = nullptr;
    Switch* m_swTapMinimize = nullptr;
    Switch* m_swOskFloating = nullptr;
    Switch* m_swOskHaptic = nullptr;
    Switch* m_swTextActions = nullptr;
    Switch* m_swDoubleTapSleep = nullptr;
    Switch* m_swGestures = nullptr;
    Switch* m_swOskAuto = nullptr;
    Switch* m_swOskHideKb = nullptr;
    Switch* m_swOskSplit = nullptr;
    Switch* m_swOskSound = nullptr;
    TweakCard::SliderHandle m_slOskVol;
    Switch* m_swOskGlass = nullptr;
    TweakCard::SliderHandle m_slOskOpacity;
    Switch* m_swOskNumberRow = nullptr;
    Switch* m_swOskPreview = nullptr;
    Switch* m_swOskToolbar = nullptr;
    RowComboBox* m_cmbOskOneHand = nullptr;

    // Hardware & Power controls
    RowComboBox* m_cmbPowerProf = nullptr;
    RowComboBox* m_cmbCharge = nullptr;
    RowComboBox* m_cmbBattOff = nullptr;
    RowComboBox* m_cmbAcOff = nullptr;
    Switch* m_swAcNoSleep = nullptr;
    Switch* m_swDolby = nullptr;
    RowComboBox* m_cmbDolbyProf = nullptr;
    Switch* m_swFlash = nullptr;
    TweakCard::SliderHandle m_slFlash;

    // System service status rows
    TweakRow* m_svcPortal = nullptr;
    TweakRow* m_svcCutefishPortal = nullptr;
    TweakRow* m_svcDolby = nullptr;
    TweakRow* m_svcFolio = nullptr;
};

} // namespace

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setApplicationId("cutefish-tweaks");

    base::dbus::Connection* sessionBus = app.sessionBus();
    base::dbus::Connection* systemBus = base::dbus::Connection::system(base::EventLoop::current());

    Window window;
    window.setTitle("Cutefish Tweaks");
    window.setMinimumSize({740, 520});
    window.resize({980, 700});
    window.setContentView(std::make_unique<TweaksRoot>(&window, sessionBus, systemBus));
    window.show();

    return app.run();
}
