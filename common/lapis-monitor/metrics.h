// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <stdlib.h>
#include <string>
#include <sys/statvfs.h>
#include <vector>

namespace monitor {
using Count = uint64_t;
using Clock = std::chrono::steady_clock;
struct Cpu { Count busy = 0, total = 0; };

inline Cpu readCpu(std::istream& input)
{
    std::string name;
    Count user, nice, system, idle, wait, irq, softirq, steal;
    if (!(input >> name >> user >> nice >> system >> idle >> wait >> irq >> softirq >> steal)
        || name != "cpu")
        return {};
    // Guest time is already counted in user and nice.
    Count busy = user + nice + system + irq + softirq + steal;
    return {busy, busy + idle + wait};
}

inline int load(Cpu old, Cpu now)
{
    if (!old.total || now.total <= old.total || now.busy < old.busy)
        return -1;
    return std::min(100L, std::lround(100.0 * (now.busy - old.busy) / (now.total - old.total)));
}

struct Memory {
    Count total = 0, used = 0, swap = 0, swapUsed = 0;
    int percent() const { return total ? std::lround(100.0 * used / total) : -1; }
};

inline Memory memory(std::istream& in)
{
    std::string line, key;
    Count n, total = 0, available = UINT64_MAX, swap = 0, free = UINT64_MAX;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        if (!(row >> key >> n)) continue;
        if (key == "MemTotal:") total = n;
        if (key == "MemAvailable:") available = n;
        if (key == "SwapTotal:") swap = n;
        if (key == "SwapFree:") free = n;
    }
    Memory m;
    if (available <= total) { m.total = total; m.used = total - available; }
    if (free <= swap) { m.swap = swap; m.swapUsed = swap - free; }
    return m;
}

struct Traffic { Count rx = 0, tx = 0; };
using Links = std::map<std::string, Traffic>;
inline Links network(std::istream& in)
{
    Links out;
    std::string line;
    while (std::getline(in, line)) {
        auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        line[colon] = ' ';
        std::istringstream row(line);
        std::string name;
        Traffic data;
        Count skip;
        // Count physical links only, excluding Waydroid's bridge and VPN duplicates.
        if (!(row >> name >> data.rx) || !(name.starts_with("wl") || name.starts_with("en")
            || name.starts_with("eth") || name.starts_with("usb") || name.starts_with("ww"))) continue;
        for (int i = 0; i < 7; ++i) row >> skip;
        if (row >> data.tx) out[name] = data;
    }
    return out;
}

inline Traffic delta(const Links& old, const Links& now)
{
    Traffic change;
    for (auto& [name, link] : now) {
        auto prev = old.find(name);
        if (prev == old.end()) continue;
        if (link.rx >= prev->second.rx) change.rx += link.rx - prev->second.rx;
        if (link.tx >= prev->second.tx) change.tx += link.tx - prev->second.tx;
    }
    return change;
}

struct Monitor {
    Cpu previous;
    Links links;
    Clock::time_point last{};
    std::deque<int> history;
    std::deque<int> ramHistory;
    Memory ram;
    int cpu = -1, hottest = -1, gpuTemp = -1, gpuMHz = -1;
    int battery = -1, diskPercent = -1;
    double down = -1, up = -1, load1 = -1, batteryWatts = -1;
    double diskUsedGiB = -1, diskTotalGiB = -1;
    std::string batteryStatus;
    std::vector<std::filesystem::path> sensors;
    std::vector<std::filesystem::path> gpuSensors;

    Monitor()
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        for (fs::directory_iterator it("/sys/class/thermal", ec), end; !ec && it != end; it.increment(ec)) {
            std::string type;
            if (!(std::ifstream(it->path() / "type") >> type))
                continue;
            if (type.starts_with("cpu") && type.size() > 3 && type[3] >= '0' && type[3] <= '9')
                sensors.push_back(it->path() / "temp");
            else if (type.starts_with("gpuss"))
                gpuSensors.push_back(it->path() / "temp");
        }
    }

    static int hottestOf(const std::vector<std::filesystem::path>& paths)
    {
        int hottest = -1;
        for (const auto& sensor : paths) {
            int value = 0;
            if (std::ifstream(sensor) >> value && value > 0 && value < 150000)
                hottest = std::max(hottest, int(std::lround(value / 1000.0)));
        }
        return hottest;
    }

    void sample(bool details)
    {
        auto now = Clock::now();
        double seconds = std::chrono::duration<double>(now - last).count();
        std::ifstream stat("/proc/stat"), mem("/proc/meminfo"), net("/proc/net/dev");
        auto current = readCpu(stat);
        auto next = network(net);
        if (seconds > 10) { history.clear(); previous = {}; }
        cpu = load(previous, current);
        previous = current;
        ram = memory(mem);
        history.push_back(cpu);
        if (history.size() > 30) history.pop_front();
        ramHistory.push_back(ram.percent());
        if (ramHistory.size() > 30) ramHistory.pop_front();
        auto bytes = delta(links, next);
        bool valid = seconds > 0 && seconds <= 10 && !links.empty() && !next.empty();
        down = valid ? bytes.rx / seconds : -1;
        up = valid ? bytes.tx / seconds : -1;
        links = std::move(next);
        last = now;
        hottest = gpuTemp = gpuMHz = battery = diskPercent = -1;
        load1 = batteryWatts = diskUsedGiB = diskTotalGiB = -1;
        batteryStatus.clear();
        if (!details) return;
        hottest = hottestOf(sensors);
        gpuTemp = hottestOf(gpuSensors);
        long long hz = 0;
        if (std::ifstream("/sys/class/devfreq/3d00000.gpu/cur_freq") >> hz && hz >= 0)
            gpuMHz = int(hz / 1000000);
        int capacity = -1;
        if (std::ifstream("/sys/class/power_supply/qcom-battmgr-bat/capacity") >> capacity
            && capacity >= 0 && capacity <= 100)
            battery = capacity;
        std::ifstream("/sys/class/power_supply/qcom-battmgr-bat/status") >> batteryStatus;
        long long microwatts = 0;
        if (std::ifstream("/sys/class/power_supply/qcom-battmgr-bat/power_now") >> microwatts)
            batteryWatts = std::abs(microwatts) / 1000000.0;
        double loads[1] = {};
        if (getloadavg(loads, 1) == 1)
            load1 = loads[0];
        struct statvfs disk {};
        if (statvfs("/", &disk) == 0 && disk.f_blocks > 0) {
            const double total = double(disk.f_blocks) * disk.f_frsize;
            const double used = double(disk.f_blocks - disk.f_bfree) * disk.f_frsize;
            diskTotalGiB = total / 1073741824.0;
            diskUsedGiB = used / 1073741824.0;
            diskPercent = int(std::lround(100.0 * used / total));
        }
    }
};
} // namespace monitor
