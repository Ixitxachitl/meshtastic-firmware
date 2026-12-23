#ifdef __linux__

#include "LinuxBattery.h"
#include <filesystem>
#include <fstream>

static bool readText(const std::string &path, std::string &value)
{
    std::ifstream file(path);
    return static_cast<bool>(std::getline(file, value));
}

static bool readNumber(const std::string &path, long &value)
{
    std::ifstream file(path);
    return static_cast<bool>(file >> value);
}

std::string findLinuxBattery(const std::string &root)
{
    std::string fallback;
    std::error_code error;
    for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        const std::string dir = it->path().string();
        std::string type;
        long capacity;
        if (!readText(dir + "/type", type) || type != "Battery" || !readNumber(dir + "/capacity", capacity))
            continue;
        if (it->path().filename().string().find("bq27") != std::string::npos)
            return dir;
        if (fallback.empty())
            fallback = dir;
    }
    return fallback;
}

bool readLinuxBattery(const std::string &dir, LinuxBatteryStatus &status)
{
    long present = 1, capacity, microvolts, microamps = 0;
    std::string state;
    readNumber(dir + "/present", present); // optional
    if (!present || !readNumber(dir + "/capacity", capacity) || !readNumber(dir + "/voltage_now", microvolts) ||
        !readText(dir + "/status", state) || capacity < 0 || capacity > 100 || microvolts <= 0)
        return false;
    readNumber(dir + "/current_now", microamps); // optional, negative while discharging on a bq27xxx

    status.percent = capacity;
    status.millivolts = microvolts / 1000;
    status.charging = state == "Charging";
    // The gauge can go on saying Full just after unplugging, so a real drain overrules it
    status.externalPower = status.charging || state == "Not charging" || (state == "Full" && microamps > -20000);
    return true;
}

#endif
