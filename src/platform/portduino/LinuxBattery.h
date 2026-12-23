#pragma once

#include <stdint.h>
#include <string>

struct LinuxBatteryStatus {
    int percent = -1;
    uint16_t millivolts = 0;
    bool externalPower = false;
    bool charging = false;
};

/// The kernel's battery directory under root, a bq27xxx gauge first; empty when there is none
std::string findLinuxBattery(const std::string &root = "/sys/class/power_supply");

/// Read one battery directory; false if it is unreadable or no battery is fitted
bool readLinuxBattery(const std::string &dir, LinuxBatteryStatus &status);
