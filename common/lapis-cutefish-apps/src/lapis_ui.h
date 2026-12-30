// SPDX-License-Identifier: GPL-3.0-or-later
// Shared native CutefishToolkit (C++20 / Skia) UI components & helpers for Lapis apps.
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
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
#include <poll.h>
#include <spawn.h>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "base/dbus.h"
#include "base/paths.h"
#include "base/process.h"
#include "base/signal.h"
#include "base/thread_pool.h"
#include "base/timer.h"
#include "ui/application.h"
#include "ui/button.h"
#include "ui/color_id.h"
#include "ui/event.h"
#include "ui/header_backdrop.h"
#include "ui/label.h"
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

namespace lapis::ui {

namespace fs = std::filesystem;
using namespace cutefish;
using namespace cutefish::ui;

constexpr double kHeaderHeight = 52.0;
constexpr double kSidebarDefault = 228.0;
constexpr double kSidebarMin = 190.0;
constexpr double kSidebarMax = 290.0;
constexpr double kRowHeight = 52.0;
constexpr double kCardPadding = 16.0;

struct CmdResult {
    int exitCode = -1;
    std::string out;
    std::string err;
    bool ok() const { return exitCode == 0; }
};

inline CmdResult runProcess(const std::vector<std::string>& argv)
{
    CmdResult res;
    if (argv.empty())
        return res;
    int outPipe[2], errPipe[2];
    if (pipe2(outPipe, O_CLOEXEC) != 0)
        return res;
    if (pipe2(errPipe, O_CLOEXEC) != 0) {
        close(outPipe[0]);
        close(outPipe[1]);
        return res;
    }

    posix_spawn_file_actions_t actions;
    const bool initialized = posix_spawn_file_actions_init(&actions) == 0;
    const bool configured = initialized
        && posix_spawn_file_actions_adddup2(&actions, outPipe[1], STDOUT_FILENO) == 0
        && posix_spawn_file_actions_adddup2(&actions, errPipe[1], STDERR_FILENO) == 0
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
    close(outPipe[1]);
    close(errPipe[1]);
    if (rc != 0) {
        close(outPipe[0]);
        close(errPipe[0]);
        return res;
    }

    // Drain stdout and stderr concurrently so large stderr output cannot deadlock.
    struct pollfd pfds[2] = {
            {outPipe[0], POLLIN, 0},
            {errPipe[0], POLLIN, 0},
    };
    int openCount = 2;
    char buf[1024];
    while (openCount > 0) {
        const int ready = poll(pfds, 2, -1);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        for (int i = 0; i < 2; ++i) {
            if (pfds[i].fd < 0 || !(pfds[i].revents & (POLLIN | POLLHUP | POLLERR)))
                continue;
            const ssize_t n = read(pfds[i].fd, buf, sizeof(buf));
            if (n > 0) {
                (i == 0 ? res.out : res.err).append(buf, size_t(n));
            } else if (n < 0 && errno == EINTR) {
                continue;
            } else {
                close(pfds[i].fd);
                pfds[i].fd = -1;
                --openCount;
            }
        }
    }
    if (pfds[0].fd >= 0)
        close(pfds[0].fd);
    if (pfds[1].fd >= 0)
        close(pfds[1].fd);

    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited == pid && WIFEXITED(status))
        res.exitCode = WEXITSTATUS(status);
    while (!res.err.empty() && (res.err.back() == '\n' || res.err.back() == '\r'))
        res.err.pop_back();
    return res;
}

inline void spawnDetached(const std::vector<std::string>& argv)
{
    if (argv.empty())
        return;
    std::vector<std::string> args(argv.begin() + 1, argv.end());
    cutefish::base::Process::startDetached(argv[0], args);
}

inline std::string readSmallFile(const fs::path& path)
{
    std::ifstream f(path);
    if (!f)
        return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' '))
        s.pop_back();
    return s;
}

inline std::optional<int64_t> readIntFile(const fs::path& path)
{
    std::string s = readSmallFile(path);
    if (s.empty())
        return std::nullopt;
    try {
        return std::stoll(s);
    } catch (...) {
        return std::nullopt;
    }
}

inline std::string trim(std::string s)
{
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
        ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    return s.substr(a, b - a);
}

inline std::string jsonEscape(const std::string& in)
{
    std::string out;
    out.reserve(in.size() + 4);
    for (unsigned char c : in) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", unsigned(c));
            out += buf;
        } else {
            out += char(c);
        }
    }
    return out;
}

inline std::optional<std::string> jsonGetRaw(const std::string& json, const std::string& key)
{
    const std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos)
        return std::nullopt;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos)
        return std::nullopt;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r'))
        ++pos;
    if (pos >= json.size())
        return std::nullopt;
    if (json[pos] == '"') {
        std::string val;
        ++pos;
        while (pos < json.size() && json[pos] != '"') {
            if (json[pos] == '\\' && pos + 1 < json.size()) {
                ++pos;
                val += json[pos];
            } else {
                val += json[pos];
            }
            ++pos;
        }
        return val;
    }
    size_t end = pos;
    while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != '\n' && json[end] != '\r')
        ++end;
    return trim(json.substr(pos, end - pos));
}

inline std::string jsonString(const std::string& json, const std::string& key, const std::string& fallback = {})
{
    auto v = jsonGetRaw(json, key);
    if (!v || *v == "null")
        return fallback;
    return *v;
}

inline int jsonInt(const std::string& json, const std::string& key, int fallback = 0)
{
    auto v = jsonGetRaw(json, key);
    if (!v || *v == "null")
        return fallback;
    try {
        return std::stoi(*v);
    } catch (...) {
        return fallback;
    }
}

inline double jsonDouble(const std::string& json, const std::string& key, double fallback = 0.0)
{
    auto v = jsonGetRaw(json, key);
    if (!v || *v == "null")
        return fallback;
    try {
        return std::stod(*v);
    } catch (...) {
        return fallback;
    }
}

inline bool jsonBool(const std::string& json, const std::string& key, bool fallback = false)
{
    auto v = jsonGetRaw(json, key);
    if (!v)
        return fallback;
    if (*v == "true" || *v == "1")
        return true;
    if (*v == "false" || *v == "0")
        return false;
    return fallback;
}

struct DesktopAppInfo {
    std::string id;
    std::string name;
};

inline std::vector<DesktopAppInfo> discoverDesktopApps(const std::string& excludeId = {})
{
    std::vector<DesktopAppInfo> out;
    std::vector<fs::path> dirs = {"/usr/share/applications", "/usr/local/share/applications"};
    if (const char* home = std::getenv("HOME"))
        dirs.push_back(fs::path(home) / ".local/share/applications");

    std::vector<std::string> seen;
    std::error_code ec;
    for (const auto& dir : dirs) {
        if (!fs::is_directory(dir, ec))
            continue;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.path().extension() != ".desktop")
                continue;
            const std::string id = entry.path().filename().string();
            if (id == excludeId || std::find(seen.begin(), seen.end(), id) != seen.end())
                continue;
            std::ifstream f(entry.path());
            if (!f)
                continue;
            std::string line, name;
            bool inMain = false, hidden = false, noDisplay = false, isApp = false;
            while (std::getline(f, line)) {
                if (!line.empty() && line[0] == '[') {
                    inMain = (line == "[Desktop Entry]");
                    continue;
                }
                if (!inMain)
                    continue;
                if (line == "Type=Application") isApp = true;
                else if (line == "NoDisplay=true") noDisplay = true;
                else if (line == "Hidden=true") hidden = true;
                else if (line.starts_with("Name=") && name.empty()) name = line.substr(5);
            }
            if (isApp && !hidden && !noDisplay && !name.empty()) {
                seen.push_back(id);
                out.push_back({id, name});
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const DesktopAppInfo& a, const DesktopAppInfo& b) {
        std::string al = a.name, bl = b.name;
        auto toLower = [](unsigned char c) { return char(std::tolower(c)); };
        std::transform(al.begin(), al.end(), al.begin(), toLower);
        std::transform(bl.begin(), bl.end(), bl.begin(), toLower);
        return al < bl;
    });
    return out;
}

// ============================================================================
// Native CutefishToolkit Views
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

    SizeF sizeHint() const override { return {200, heightForWidth(420)}; }

    double heightForWidth(double width) const override
    {
        double h = m_title->sizeHint().height + 12.0;
        if (m_subtitle)
            h += m_subtitle->heightForWidth(std::max(100.0, width - 12.0)) + 3.0;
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

class MetricTilesRow : public View
{
public:
    explicit MetricTilesRow(std::vector<std::string> titles)
    {
        for (auto& t : titles) {
            auto* tile = addChild<Tile>(std::move(t));
            m_tiles.push_back(tile);
        }
    }

    void setValue(size_t index, std::string value)
    {
        if (index < m_tiles.size())
            m_tiles[index]->setValue(std::move(value));
    }

    SizeF sizeHint() const override { return {400, 82}; }
    double heightForWidth(double) const override { return 82; }

protected:
    void layout() override
    {
        if (m_tiles.empty())
            return;
        constexpr double kGap = 10.0;
        const double totalGap = kGap * double(m_tiles.size() - 1);
        const double tw = std::max(60.0, (geometry().width - totalGap) / double(m_tiles.size()));
        double x = 0;
        for (auto* tile : m_tiles) {
            tile->setGeometry({std::round(x), 0, std::round(tw), geometry().height});
            x += tw + kGap;
        }
    }

private:
    class Tile : public View
    {
    public:
        explicit Tile(std::string title)
        {
            m_title = addChild<Label>(std::move(title));
            m_value = addChild<Label>("—");
            m_value->setWeight(700);
        }

        void setValue(std::string v)
        {
            m_value->setText(std::move(v));
            requestLayout();
            requestPaint();
        }

    protected:
        void layout() override
        {
            const Theme& t = Theme::current();
            m_title->setFontSize(t.smallFontSize() + 1.0);
            m_title->setColor(t.disabledText);
            m_value->setFontSize(t.fontSize() * 1.45);
            m_value->setColor(t.text);

            const SizeF ts = m_title->sizeHint();
            const SizeF vs = m_value->sizeHint();
            const double w = geometry().width;
            const double h = geometry().height;
            const double total = ts.height + 6.0 + vs.height;
            const double top = (h - total) / 2.0;
            m_title->setGeometry({(w - ts.width) / 2.0, top, ts.width, ts.height});
            m_value->setGeometry({(w - vs.width) / 2.0, top + ts.height + 6.0, vs.width, vs.height});
        }

        void paint(Painter& painter) override
        {
            const Theme& t = Theme::current();
            const Corners c = t.continuousCorners ? Corners::Continuous : Corners::Circular;
            const Color border = (t.darkMode ? Color::rgb(0xffffff) : Color::rgb(0x000000))
                                         .withAlpha(t.darkMode ? 0.08 : 0.07);
            painter.drawRoundedRect(localRect(), {t.bigRadius, 0, c}, t.secondBackground, 1.0, border);
        }

    private:
        Label* m_title = nullptr;
        Label* m_value = nullptr;
    };

    std::vector<Tile*> m_tiles;
};

class ListRow : public View
{
public:
    explicit ListRow(std::string title, std::string subtitle = {})
    {
        m_title = addChild<Label>(std::move(title));
        if (!subtitle.empty()) {
            m_subtitle = addChild<Label>(std::move(subtitle));
            m_subtitle->setWrap(true);
        }
    }

    void setTitle(std::string text)
    {
        m_title->setText(std::move(text));
        requestLayout();
        requestPaint();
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
        if (!isVisible())
            return 0;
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
        m_title->setColor(isEnabled() ? t.text : t.disabledText);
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

    void pointerEnter() override { m_hovered = true; requestPaint(); }
    void pointerLeave() override { m_hovered = false; m_pressed = false; requestPaint(); }
    void pointerPress(const PointerEvent& e) override
    {
        if (m_clickable && e.button == MouseButton::Left) {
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
    Label* m_title = nullptr;
    Label* m_subtitle = nullptr;
    View* m_trailing = nullptr;
    bool m_clickable = false;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_separator = false;
};

class Card : public View
{
public:
    Card() { setClipsChildren(true); }

    ListRow* addRow(std::string title, std::string subtitle = {})
    {
        auto* row = addChild<ListRow>(std::move(title), std::move(subtitle));
        m_rows.push_back(row);
        updateSeparators();
        return row;
    }

    Switch* addSwitchRow(std::string title, std::string subtitle, std::function<void(bool)> onToggle,
                         ListRow** outRow = nullptr)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        if (outRow)
            *outRow = row;
        auto* sw = row->setTrailing<Switch>();
        sw->onToggled = std::move(onToggle);
        return sw;
    }

    RowComboBox* addComboRow(std::string title, std::string subtitle,
                             std::vector<std::string> items, std::function<void(int)> onActivate,
                             ListRow** outRow = nullptr)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        if (outRow)
            *outRow = row;
        auto* box = row->setTrailing<RowComboBox>(std::move(items));
        box->onActivated = std::move(onActivate);
        return box;
    }

    struct SliderHandle {
        ListRow* row = nullptr;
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
            SizeF sizeHint() const override { return {250, 32}; }
            void layout() override
            {
                const Theme& t = Theme::current();
                label->setFontSize(t.smallFontSize() + 1.0);
                label->setColor(t.disabledText);
                const double lw = 48.0;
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
        return {row, box->slider, box->label, std::move(fmt)};
    }

    Button* addButtonRow(std::string title, std::string subtitle, std::string buttonText,
                         std::function<void()> onClick, ListRow** outRow = nullptr)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        if (outRow)
            *outRow = row;
        auto* btn = row->setTrailing<Button>(std::move(buttonText));
        btn->onClicked = std::move(onClick);
        return btn;
    }

    ListRow* addLinkRow(std::string title, std::string subtitle, std::function<void()> onClick)
    {
        auto* row = addRow(std::move(title), std::move(subtitle));
        row->setClickable(true);
        auto* chevron = row->setTrailing<Label>("›");
        chevron->setFontSize(20);
        chevron->setColor(ColorId::DisabledText);
        row->onClicked = std::move(onClick);
        return row;
    }

    void refreshVisibility()
    {
        updateSeparators();
        requestLayout();
        requestPaint();
    }

    SizeF sizeHint() const override { return {400, heightForWidth(500)}; }

    double heightForWidth(double width) const override
    {
        double h = 0;
        for (auto* r : m_rows) {
            if (r->isVisible())
                h += r->heightForWidth(width);
        }
        return h;
    }

protected:
    void layout() override
    {
        updateSeparators();
        double y = 0;
        const double w = geometry().width;
        for (auto* r : m_rows) {
            if (!r->isVisible())
                continue;
            const double rh = r->heightForWidth(w);
            r->setGeometry({0, y, w, rh});
            y += rh;
        }
    }

    void paint(Painter& painter) override
    {
        const Theme& t = Theme::current();
        const Corners c = t.continuousCorners ? Corners::Continuous : Corners::Circular;
        const Color border = (t.darkMode ? Color::rgb(0xffffff) : Color::rgb(0x000000))
                                     .withAlpha(t.darkMode ? 0.08 : 0.07);
        painter.drawRoundedRect(localRect(), {t.bigRadius, 0, c}, t.secondBackground, 1.0, border);
    }

private:
    void updateSeparators()
    {
        ListRow* lastVisible = nullptr;
        for (auto* r : m_rows) {
            if (r->isVisible())
                lastVisible = r;
        }
        for (auto* r : m_rows)
            r->setDrawSeparator(r->isVisible() && r != lastVisible);
    }

    std::vector<ListRow*> m_rows;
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

    MetricTilesRow* addMetricTiles(std::vector<std::string> titles)
    {
        auto* m = addChild<MetricTilesRow>(std::move(titles));
        m_items.push_back({m, false});
        return m;
    }

    Card* addCard()
    {
        auto* c = addChild<Card>();
        m_items.push_back({c, false});
        return c;
    }

    SizeF sizeHint() const override { return {560, heightForWidth(560)}; }

    double heightForWidth(double width) const override
    {
        const double innerW = std::clamp(width - 48.0, 260.0, 740.0);
        double y = kHeaderHeight + 12.0;
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (!m_items[i].view->isVisible())
                continue;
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
            if (!m_items[i].view->isVisible())
                continue;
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

    SizeF sizeHint() const override { return {200, 42}; }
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

class ShellRoot : public View
{
public:
    ShellRoot(Window* win, std::string appTitle, bool useSidebar = true)
        : m_window(win)
        , m_toast(win)
        , m_useSidebar(useSidebar)
    {
        if (m_useSidebar) {
            m_sidebarPanel = addChild<View>();
            m_sidebarTitle = m_sidebarPanel->addChild<Label>(appTitle);
            m_sidebarTitle->setWeight(700);
        }

        m_scroll = addChild<ScrollView>();
        m_scroll->setScrollDirections(false, true);
        m_backdrop = addChild<HeaderBackdrop>(m_scroll, HeaderBackdrop::Edge::Top);

        m_header = addChild<WindowHeader>(kHeaderHeight);
        m_header->setContentUnderButtons(true);
        // WindowHeader lays out its content view itself; keep the title in a
        // plain container so our manual title placement is not overwritten.
        m_headerBar = m_header->setContent<View>();
        m_headerTitle = m_headerBar->addChild<Label>(std::move(appTitle));
        m_headerTitle->setWeight(600);

        if (m_useSidebar) {
            m_divider = addChild<SidebarDivider>(kSidebarMin, kSidebarMax, kSidebarDefault);
            m_divider->onResized = [this](double w) {
                m_sidebarWidth = w;
                requestLayout();
                requestPaint();
            };
        }

        m_pagesHolder = m_scroll->setContent<PagesStackView>();

        m_themeSub = Theme::changed().connect([this] {
            requestLayout();
            requestPaint();
        });
    }

    PageColumn* addPage(std::string title, Color badge = accent::blue, std::string svgName = "general.svg")
    {
        const int idx = int(m_pages.size());
        if (m_useSidebar) {
            auto* item = m_sidebarPanel->addChild<SidebarItem>(title, badge, std::move(svgName));
            item->onClicked = [this, idx] { selectPage(idx); };
            m_sidebarItems.push_back(item);
        }
        m_pageTitles.push_back(std::move(title));
        auto* page = m_pagesHolder->addPageColumn();
        m_pages.push_back(page);
        if (m_pages.size() == 1)
            selectPage(0);
        return page;
    }

    void selectPage(int idx)
    {
        if (idx < 0 || idx >= int(m_pages.size()))
            return;
        m_activePage = idx;
        m_pagesHolder->setActiveIndex(idx);
        for (int i = 0; i < int(m_pages.size()); ++i) {
            if (i < int(m_sidebarItems.size()))
                m_sidebarItems[i]->setSelected(i == idx);
        }
        if (m_useSidebar)
            m_headerTitle->setText(m_pageTitles[idx]);
        m_scroll->setScrollPosition({0, 0});
        m_scroll->requestLayout();
        requestLayout();
        requestPaint();
    }

    void showToast(std::string msg) { m_toast.show(std::move(msg), Toast::Short); }
    void relayoutPages() { m_pagesHolder->requestLayout(); m_scroll->requestLayout(); requestLayout(); requestPaint(); }

protected:
    void layout() override
    {
        const Theme& t = Theme::current();
        const double w = geometry().width;
        const double h = geometry().height;
        const double sw = m_useSidebar ? std::clamp(m_sidebarWidth, kSidebarMin, std::min(kSidebarMax, w * 0.42)) : 0.0;

        if (m_window) {
            m_window->setBackgroundColor(ColorId::Background);
            if (m_useSidebar)
                m_window->setBackgroundBlur({0, 0, sw, h}, t.windowRadius);
        }

        if (m_useSidebar) {
            m_sidebarPanel->setGeometry({0, 0, sw, h});
            m_sidebarTitle->setFontSize(t.fontSize() * 1.15);
            m_sidebarTitle->setColor(t.text.withAlpha(0.9));
            const double sth = m_sidebarTitle->sizeHint().height;
            m_sidebarTitle->setGeometry({18, kHeaderHeight - 2.0, sw - 32, sth});

            double sy = kHeaderHeight + sth + 12.0;
            for (auto* item : m_sidebarItems) {
                item->setGeometry({10, sy, sw - 20, 42});
                sy += 46.0;
            }
            m_divider->setSidebarWidth(sw);
            m_divider->setGeometry({sw - SidebarDivider::kWidth / 2.0, 0, SidebarDivider::kWidth, h});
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
        const double titleX = m_useSidebar ? (sw + 22.0) : 92.0;
        m_headerTitle->setGeometry({titleX, std::round(btnCenterY - hth / 2.0), std::max(0.0, w - titleX - 24.0), hth});
    }

    void paint(Painter& painter) override
    {
        const Theme& t = Theme::current();
        const double w = geometry().width;
        const double h = geometry().height;
        const double sw = m_useSidebar ? std::clamp(m_sidebarWidth, kSidebarMin, std::min(kSidebarMax, w * 0.42)) : 0.0;

        if (m_useSidebar) {
            const Color sideTint = t.darkMode ? Color::rgb(0x1c1c20).withAlpha(0.72)
                                              : Color::rgb(0xf2f2f7).withAlpha(0.76);
            painter.drawRoundedRect({0, 0, sw, h}, {0, 0, Corners::Circular}, sideTint);
            painter.drawRoundedRect({sw, 0, std::max(0.0, w - sw), h}, {0, 0, Corners::Circular}, t.background);
            const Color sep = (t.darkMode ? Color::rgb(0xffffff) : Color::rgb(0x000000))
                                      .withAlpha(t.darkMode ? 0.09 : 0.08);
            painter.drawRoundedRect({sw, 0, 1.0, h}, {0, 0, Corners::Circular}, sep);
        } else {
            painter.drawRoundedRect({0, 0, w, h}, {0, 0, Corners::Circular}, t.background);
        }
    }

private:
    Window* m_window = nullptr;
    Toast m_toast;
    bool m_useSidebar = true;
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
    base::Subscription m_themeSub;
};

} // namespace lapis::ui
