// SPDX-License-Identifier: GPL-3.0-or-later
// Floating Tab Pen Pro shortcut for Cutefish. GNOME draws this in pen@lapis.
// Ordinary Cutefish clients cannot place themselves, so this window is moved
// through the compositor's window service after it maps.

#include "base/paths.h"
#include "base/timer.h"
#include "ui/application.h"
#include "ui/geometry.h"
#include "ui/icon.h"
#include "ui/painter.h"
#include "ui/view.h"
#include "ui/window.h"

#include <systemd/sd-bus.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace cutefish;
using namespace cutefish::ui;

namespace {

constexpr double kFloatSize = 48.0;
constexpr double kEdgeMargin = 10.0;
constexpr double kMenuWidth = 56.0;
constexpr double kMenuRow = 48.0;
constexpr const char *kAppId = "page.lapis.PenFloat";

struct Action {
    const char *name;
    const char *icon;
    bool symbolic;
};

const Action kActions[] = {
        {"screenshot", "accessories-screenshot", false},
        {"easyjot", "document-edit-symbolic", true},
        {"note", "insert-text-symbolic", true},
        {"magnifier", "edit-find-symbolic", true},
        {"overview", "view-grid-symbolic", true},
        {"settings", "preferences-system", false},
};

std::filesystem::path configDir()
{
    return std::filesystem::path(cutefish::base::paths::configHome()) / "lapis";
}

std::string readFile(const std::filesystem::path &path)
{
    std::ifstream in(path);
    if (!in)
        return {};
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

bool jsonBool(const std::string &json, const char *key, bool fallback)
{
    const std::string needle = std::string("\"") + key + "\"";
    const auto at = json.find(needle);
    if (at == std::string::npos)
        return fallback;
    const auto colon = json.find(':', at + needle.size());
    if (colon == std::string::npos)
        return fallback;
    const auto value = json.find_first_not_of(" \t\n", colon + 1);
    if (value == std::string::npos)
        return fallback;
    if (json.compare(value, 4, "true") == 0)
        return true;
    if (json.compare(value, 5, "false") == 0)
        return false;
    return fallback;
}

std::optional<double> jsonNumber(const std::string &json, const char *key)
{
    const std::string needle = std::string("\"") + key + "\"";
    const auto at = json.find(needle);
    if (at == std::string::npos)
        return std::nullopt;
    const auto colon = json.find(':', at + needle.size());
    if (colon == std::string::npos)
        return std::nullopt;
    try {
        return std::stod(json.substr(colon + 1));
    } catch (...) {
        return std::nullopt;
    }
}

class Bus {
public:
    Bus()
    {
        sd_bus_open_user(&m_bus);
    }

    ~Bus()
    {
        if (m_bus)
            sd_bus_unref(m_bus);
    }

    std::string listWindows() const
    {
        if (!m_bus)
            return {};
        sd_bus_error error = SD_BUS_ERROR_NULL;
        sd_bus_message *reply = nullptr;
        const int rc = sd_bus_call_method(m_bus, "org.cutefish.WindowDebug1",
                                          "/org/cutefish/WindowDebug1", "org.cutefish.WindowDebug1",
                                          "ListWindows", &error, &reply, "");
        std::string text;
        if (rc >= 0 && reply) {
            const char *value = nullptr;
            if (sd_bus_message_read(reply, "s", &value) >= 0 && value)
                text = value;
            sd_bus_message_unref(reply);
        }
        sd_bus_error_free(&error);
        return text;
    }

    bool moveWindow(uint64_t id, int x, int y) const
    {
        if (!m_bus)
            return false;
        sd_bus_error error = SD_BUS_ERROR_NULL;
        sd_bus_message *reply = nullptr;
        const int rc = sd_bus_call_method(m_bus, "org.cutefish.WindowDebug1",
                                          "/org/cutefish/WindowDebug1", "org.cutefish.WindowDebug1",
                                          "MoveWindow", &error, &reply, "tii", id, x, y);
        bool ok = false;
        if (rc >= 0 && reply) {
            int result = 0;
            ok = sd_bus_message_read(reply, "b", &result) >= 0 && result;
            sd_bus_message_unref(reply);
        }
        sd_bus_error_free(&error);
        return ok;
    }

    void runAction(const char *name) const
    {
        if (!m_bus)
            return;
        // Fire-and-forget async call to avoid A-B / B-A D-Bus deadlock with lapis-cutefish-daemons.
        sd_bus_message *msg = nullptr;
        if (sd_bus_message_new_method_call(m_bus, &msg, "org.lapis.Pen", "/org/lapis/Pen",
                                           "org.lapis.Pen", "RunAction") >= 0) {
            sd_bus_message_set_expect_reply(msg, 0);
            sd_bus_message_append(msg, "s", name);
            sd_bus_send(m_bus, msg, nullptr);
            sd_bus_flush(m_bus);
            sd_bus_message_unref(msg);
        }
    }

private:
    sd_bus *m_bus = nullptr;
};

std::optional<uint64_t> windowId(const std::string &json, const char *title)
{
    const std::string mark = std::string("\"title\":\"") + title + "\"";
    const auto titleAt = json.find(mark);
    if (titleAt == std::string::npos)
        return std::nullopt;
    const auto idAt = json.rfind("\"id\":\"", titleAt);
    if (idAt == std::string::npos || titleAt - idAt > 400)
        return std::nullopt;
    try {
        return std::stoull(json.substr(idAt + 6));
    } catch (...) {
        return std::nullopt;
    }
}

bool anyFullscreen(const std::string &json)
{
    return json.find("\"state\":\"fullscreen\"") != std::string::npos;
}

// The left dock covers the screen edge, so a saved GNOME position of x=10
// would sit underneath it. Keep the icon just past the dock.
double dockRight(const std::string &json)
{
    const auto role = json.find("\"role\":\"dock\"");
    if (role == std::string::npos)
        return 0;
    const auto bounds = json.rfind("\"bounds\":[", role);
    if (bounds == std::string::npos || role - bounds > 240)
        return 0;
    int x = 0, y = 0, w = 0, h = 0;
    if (std::sscanf(json.c_str() + bounds + 10, "%d,%d,%d,%d", &x, &y, &w, &h) != 4)
        return 0;
    if (x > 40 || w <= 0 || h <= 0 || w >= h)
        return 0;
    return x + w;
}

class PenIcon : public View {
public:
    PenIcon()
    {
        // Automatic touch turns a finger move into a scroll, so the icon never drags.
        setTouchBehavior(TouchBehavior::Drag);
    }

    std::function<void(PointF)> onPress;
    std::function<void(PointF)> onDrag;
    std::function<void()> onRelease;

    bool acceptsPointer() const override { return true; }

    void paint(Painter &painter) override
    {
        const RectF box = localRect();
        painter.fillEllipse(box, Color::rgb(0x181818));
        painter.strokeRoundedRect(box.adjusted(1, 1, -1, -1), box.width / 2, Color{255, 255, 255, 120}, 2);
        const PointF tip{box.x + box.width * 0.34, box.y + box.height * 0.68};
        const PointF tail{box.x + box.width * 0.68, box.y + box.height * 0.32};
        painter.drawLine(tip, tail, Color::rgb(0xffffff), 3.0);
        painter.drawLine(tip, {tip.x + 7, tip.y + 1}, Color::rgb(0xffffff), 2.0);
    }

protected:
    void pointerPress(const PointerEvent &event) override
    {
        if (onPress)
            onPress(event.position);
    }
    void pointerMove(const PointerEvent &event) override
    {
        if (onDrag)
            onDrag(event.position);
    }
    void pointerRelease(const PointerEvent &) override
    {
        if (onRelease)
            onRelease();
    }
};

class MenuRow : public View {
public:
    MenuRow(std::string icon, bool symbolic)
    {
        m_icon = addChild<ThemeIcon>(std::move(icon), 24);
        if (symbolic)
            m_icon->setColor(ColorRecipe(Color::rgb(0xffffff)));
    }

    std::function<void()> onClicked;

    bool acceptsPointer() const override { return true; }

    SizeF sizeHint() const override { return {kMenuWidth, kMenuRow}; }

    void layout() override
    {
        const double size = 24;
        m_icon->setGeometry({(localRect().width - size) / 2, (localRect().height - size) / 2, size, size});
    }

    void paint(Painter &painter) override
    {
        painter.fillRoundedRect(localRect().adjusted(4, 4, -4, -4), 16,
                                m_pressed ? Color::rgb(0x3a3a3a) : Color::rgb(0x242424));
    }

protected:
    void pointerPress(const PointerEvent &) override
    {
        m_pressed = true;
        requestPaint();
    }
    void pointerRelease(const PointerEvent &) override
    {
        m_pressed = false;
        requestPaint();
        if (onClicked)
            onClicked();
    }

private:
    ThemeIcon *m_icon = nullptr;
    bool m_pressed = false;
};

class MenuRoot : public View {
public:
    std::function<void(const char *)> onAction;

    MenuRoot()
    {
        for (const Action &action : kActions) {
            auto *row = addChild<MenuRow>(action.icon, action.symbolic);
            row->onClicked = [this, name = action.name] {
                if (onAction)
                    onAction(name);
            };
            m_rows.push_back(row);
        }
    }

    void layout() override
    {
        double y = 6;
        for (MenuRow *row : m_rows) {
            row->setGeometry({0, y, localRect().width, kMenuRow});
            y += kMenuRow;
        }
    }

    void paint(Painter &painter) override
    {
        painter.fillRoundedRect(localRect(), 18, Color::rgb(0x1c1c1c));
    }

private:
    std::vector<MenuRow *> m_rows;
};

class PenFloat {
public:
    explicit PenFloat(Application &app)
        : m_app(app)
    {
        m_iconWindow.setTitle("PenFloat");
        m_iconWindow.resize({kFloatSize, kFloatSize});
        m_iconWindow.setMinimumSize({kFloatSize, kFloatSize});
        m_iconWindow.setMaximumSize({kFloatSize, kFloatSize});
        m_iconWindow.setUserResizable(false);
        m_iconWindow.setSkipTaskbar(true);
        m_iconWindow.setAlwaysOnTop(true);
        m_iconWindow.setOpacity(0.72);

        auto icon = std::make_unique<PenIcon>();
        icon->onPress = [this](PointF local) { beginDrag(local); };
        icon->onDrag = [this](PointF local) { drag(local); };
        icon->onRelease = [this] { endDrag(); };
        m_iconWindow.setContentView(std::move(icon));

        m_menuWindow.setTitle("PenFloatMenu");
        m_menuWindow.resize({kMenuWidth, 6 + kMenuRow * 6 + 6});
        m_menuWindow.setUserResizable(false);
        m_menuWindow.setSkipTaskbar(true);
        m_menuWindow.setAlwaysOnTop(true);
        auto menu = std::make_unique<MenuRoot>();
        menu->onAction = [this](const char *name) {
            closeMenu();
            m_bus.runAction(name);
        };
        m_menuWindow.setContentView(std::move(menu));

        loadConfig();
        restorePosition();
    }

    ~PenFloat()
    {
        m_busTimer.stop();
        m_placeTimer.stop();
        if (m_slot) {
            sd_bus_slot_unref(m_slot);
            m_slot = nullptr;
        }
        if (m_serviceBus) {
            sd_bus_unref(m_serviceBus);
            m_serviceBus = nullptr;
        }
    }

    void start()
    {
        applyVisibility();
        m_busTimer.setInterval(std::chrono::milliseconds(50));
        m_busTimer.onTimeout = [this] { drainBus(); };
        m_busTimer.start();
        m_placeTimer.setInterval(std::chrono::milliseconds(500));
        m_placeTimer.onTimeout = [this] { tick(); };
        m_placeTimer.start();
        ownBus();
    }

    void showToolbox()
    {
        if (!m_floatVisible || m_fullscreen)
            return;
        if (m_menuOpen)
            closeMenu();
        else
            openMenu();
    }

    void dismiss() { closeMenu(); }

    void setActive(bool active)
    {
        if (m_penActive == active)
            return;
        m_penActive = active;
        if (m_shown && m_floatVisible && !m_fullscreen && !m_dragging)
            setIconOpacity(active ? 1.0 : 0.72);
    }

private:
    void ownBus()
    {
        if (sd_bus_open_user(&m_serviceBus) < 0)
            return;
        static const sd_bus_vtable vtable[] = {
                SD_BUS_VTABLE_START(0),
                SD_BUS_METHOD("ShowToolbox", "", "",
                              [](sd_bus_message *m, void *userdata, sd_bus_error *) -> int {
                                  static_cast<PenFloat *>(userdata)->showToolbox();
                                  return sd_bus_reply_method_return(m, "");
                              },
                              SD_BUS_VTABLE_UNPRIVILEGED),
                SD_BUS_METHOD("Dismiss", "", "",
                              [](sd_bus_message *m, void *userdata, sd_bus_error *) -> int {
                                  static_cast<PenFloat *>(userdata)->dismiss();
                                  return sd_bus_reply_method_return(m, "");
                              },
                              SD_BUS_VTABLE_UNPRIVILEGED),
                SD_BUS_METHOD("SetActive", "b", "",
                              [](sd_bus_message *m, void *userdata, sd_bus_error *) -> int {
                                  int active = 0;
                                  sd_bus_message_read(m, "b", &active);
                                  static_cast<PenFloat *>(userdata)->setActive(active);
                                  return sd_bus_reply_method_return(m, "");
                              },
                              SD_BUS_VTABLE_UNPRIVILEGED),
                SD_BUS_VTABLE_END};
        sd_bus_add_object_vtable(m_serviceBus, &m_slot, "/org/lapis/PenFloat", "org.lapis.PenFloat",
                                 vtable, this);
        sd_bus_request_name(m_serviceBus, "org.lapis.PenFloat", 0);
    }

    void drainBus()
    {
        if (!m_serviceBus)
            return;
        while (sd_bus_process(m_serviceBus, nullptr) > 0) {
        }
    }

    void setIconOpacity(double opacity)
    {
        if (std::abs(m_iconOpacity - opacity) < 1e-3)
            return;
        m_iconOpacity = opacity;
        m_iconWindow.setOpacity(opacity);
    }

    void loadConfig()
    {
        const std::string json = readFile(configDir() / "pen.json");
        m_floatVisible = jsonBool(json, "float_visible", true);
        m_snapEdge = jsonBool(json, "snap_edge", true);
    }

    void restorePosition()
    {
        const RectF area = screen();
        m_x = area.x + area.width - kFloatSize - kEdgeMargin;
        m_y = area.y + area.height / 2 - kFloatSize / 2;
        const std::string saved = readFile(configDir() / "pen-float.json");
        if (auto x = jsonNumber(saved, "x"))
            m_x = *x;
        if (auto y = jsonNumber(saved, "y"))
            m_y = *y;
        clamp();
        if (m_snapEdge)
            m_x = snapX();
    }

    void savePosition()
    {
        std::error_code ec;
        const auto dir = configDir();
        std::filesystem::create_directories(dir, ec);
        const auto target = dir / "pen-float.json";
        const auto tmp = dir / "pen-float.json.tmp";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            return;
        out << "{\"x\":" << int(std::lround(m_x)) << ",\"y\":" << int(std::lround(m_y)) << "}\n";
        out.flush();
        const bool ok = out.good();
        out.close();
        if (ok)
            std::filesystem::rename(tmp, target, ec);
        else
            std::filesystem::remove(tmp, ec);
    }

    RectF screen() const
    {
        const auto screens = m_app.screens();
        if (screens.empty())
            return {0, 32, 1472, 888};
        const auto &primary = screens.front();
        if (primary.workArea.width > 0 && primary.workArea.height > 0)
            return primary.workArea;
        return primary.geometry;
    }

    void clamp()
    {
        const RectF area = screen();
        const double minX = std::max(area.x + kEdgeMargin, m_dockRight + kEdgeMargin);
        const double maxX = std::max(minX, area.x + area.width - kFloatSize - kEdgeMargin);
        const double minY = area.y + kEdgeMargin;
        const double maxY = std::max(minY, area.y + area.height - kFloatSize - kEdgeMargin);
        m_x = std::clamp(m_x, minX, maxX);
        m_y = std::clamp(m_y, minY, maxY);
    }

    double snapX() const
    {
        const RectF area = screen();
        const double center = m_x + kFloatSize / 2;
        const double left = std::max(area.x + kEdgeMargin, m_dockRight + kEdgeMargin);
        return center < area.x + area.width / 2 ? left
                                                : area.x + area.width - kFloatSize - kEdgeMargin;
    }

    void applyVisibility()
    {
        const bool show = m_floatVisible && !m_fullscreen;
        if (show) {
            if (!m_shown)
                m_iconWindow.show();
            m_shown = true;
            m_iconWindow.setInputTransparent(false);
            setIconOpacity(m_penActive ? 1.0 : 0.72);
            if (auto *v = m_iconWindow.contentView())
                v->requestPaint();
        } else {
            m_dragging = false;
            closeMenu();
            if (m_shown)
                setWindowShown(m_iconWindow, false);
            m_iconOpacity = 0.0;
        }
    }

    void place(const std::string *cachedWindows = nullptr, bool fetchWindows = true)
    {
        std::string fetched;
        const std::string *windows = cachedWindows;
        if (!windows && (fetchWindows || !m_iconId || (m_menuOpen && !m_menuId))) {
            fetched = m_bus.listWindows();
            windows = &fetched;
        }
        if (windows) {
            m_dockRight = dockRight(*windows);
            if (!m_iconId)
                m_iconId = windowId(*windows, "PenFloat");
            if (!m_menuId)
                m_menuId = windowId(*windows, "PenFloatMenu");
        }
        if (m_snapEdge && !m_dragging)
            m_x = snapX();
        clamp();
        const int iconX = int(std::lround(m_x));
        const int iconY = int(std::lround(m_y));
        if (m_iconId && (iconX != m_placedX || iconY != m_placedY)) {
            if (m_bus.moveWindow(*m_iconId, iconX, iconY)) {
                m_placedX = iconX;
                m_placedY = iconY;
            }
        }
        if (m_menuOpen && m_menuId) {
            const RectF area = screen();
            double menuX = m_x + kFloatSize - kMenuWidth;
            if (m_x < area.x + area.width / 2)
                menuX = m_x;
            const double menuMinX = area.x + kEdgeMargin;
            const double menuMaxX = std::max(menuMinX, area.x + area.width - kMenuWidth - kEdgeMargin);
            menuX = std::clamp(menuX, menuMinX, menuMaxX);
            double menuY = m_y - (6 + kMenuRow * 6 + 6) - 8;
            if (menuY < area.y + kEdgeMargin)
                menuY = m_y + kFloatSize + 8;
            const int mx = int(std::lround(menuX));
            const int my = int(std::lround(menuY));
            if (mx != m_menuPlacedX || my != m_menuPlacedY) {
                if (m_bus.moveWindow(*m_menuId, mx, my)) {
                    m_menuPlacedX = mx;
                    m_menuPlacedY = my;
                }
            }
        }
    }

    void tick()
    {
        drainBus();
        std::error_code ec;
        const auto cfgPath = configDir() / "pen.json";
        std::filesystem::file_time_type stamp {};
        if (std::filesystem::exists(cfgPath, ec) && !ec) {
            auto t = std::filesystem::last_write_time(cfgPath, ec);
            if (!ec)
                stamp = t;
        }
        if (stamp != m_configStamp) {
            m_configStamp = stamp;
            loadConfig();
            applyVisibility();
        }
        if (!m_floatVisible && !m_shown)
            return;
        const std::string windows = m_bus.listWindows();
        if (windows.empty() || windows == "[]")
            return;
        const bool fullscreen = anyFullscreen(windows);
        if (fullscreen != m_fullscreen) {
            m_fullscreen = fullscreen;
            applyVisibility();
        }
        // A compositor move owns the window until the finger lifts. Placing it
        // again here pulls the icon back and makes the drag stutter.
        if (m_shown && m_floatVisible && !m_fullscreen && !m_dragging)
            place(&windows);
    }

    PointF windowOrigin() const
    {
        // The placed position matches the local coordinates of the next touch.
        // screenPosition() can lag one move behind and pull the icon back.
        if (m_placedX >= 0)
            return {double(m_placedX), double(m_placedY)};
        if (const auto &pos = m_iconWindow.screenPosition())
            return *pos;
        return {m_x, m_y};
    }

    void beginDrag(PointF local)
    {
        const PointF origin = windowOrigin();
        m_pressScreen = {origin.x + local.x, origin.y + local.y};
        m_pressX = m_x;
        m_pressY = m_y;
        m_moved = false;
        m_dragging = true;
        m_lastDragMove = {};
        setIconOpacity(1.0);
    }

    void drag(PointF local)
    {
        if (!m_dragging)
            return;
        // local is relative to the window's current place. Adding that place
        // gives the finger position on the screen, which stays valid after the
        // window moves under the finger.
        const PointF origin = windowOrigin();
        const double dx = origin.x + local.x - m_pressScreen.x;
        const double dy = origin.y + local.y - m_pressScreen.y;
        if (std::hypot(dx, dy) > 8)
            m_moved = true;
        if (!m_moved)
            return;
        m_x = m_pressX + dx;
        m_y = m_pressY + dy;
        clamp();
        const auto now = std::chrono::steady_clock::now();
        if (now - m_lastDragMove >= std::chrono::milliseconds(16)) {
            m_lastDragMove = now;
            place(nullptr, false);
        }
    }

    void endDrag()
    {
        if (!m_dragging)
            return;
        m_dragging = false;
        setIconOpacity(m_penActive ? 1.0 : 0.72);
        if (m_moved) {
            if (m_snapEdge)
                m_x = snapX();
            clamp();
            place(nullptr, false);
            savePosition();
            return;
        }
        showToolbox();
    }

    void setWindowShown(Window &window, bool shown)
    {
        window.setOpacity(shown ? 1.0 : 0.0);
        window.setInputTransparent(!shown);
        // Trigger a frame commit so wl_surface_set_input_region takes effect immediately.
        if (auto *v = window.contentView())
            v->requestPaint();
    }

    void openMenu()
    {
        m_menuWindow.show();
        setWindowShown(m_menuWindow, true);
        m_menuOpen = true;
        place();
    }

    void closeMenu()
    {
        if (!m_menuOpen)
            return;
        setWindowShown(m_menuWindow, false);
        m_menuOpen = false;
    }

    Application &m_app;
    Bus m_bus;
    Window m_iconWindow;
    Window m_menuWindow;
    cutefish::base::Timer m_busTimer;
    cutefish::base::Timer m_placeTimer;
    std::chrono::steady_clock::time_point m_lastDragMove {};
    double m_iconOpacity = -1.0;
    sd_bus *m_serviceBus = nullptr;
    sd_bus_slot *m_slot = nullptr;
    std::optional<uint64_t> m_iconId;
    std::optional<uint64_t> m_menuId;
    std::filesystem::file_time_type m_configStamp {};
    double m_x = 0;
    double m_y = 0;
    double m_pressX = 0;
    double m_pressY = 0;
    PointF m_pressScreen {};
    int m_placedX = -1;
    int m_placedY = -1;
    int m_menuPlacedX = -1;
    int m_menuPlacedY = -1;
    bool m_floatVisible = true;
    bool m_snapEdge = true;
    bool m_fullscreen = false;
    bool m_shown = false;
    bool m_menuOpen = false;
    bool m_dragging = false;
    bool m_moved = false;
    bool m_penActive = false;
    double m_dockRight = 0;
};

} // namespace

int main(int argc, char **argv)
{
    Application app(argc, argv);
    app.setApplicationId(kAppId);
    PenFloat pen(app);
    pen.start();
    return app.run();
}
