#ifdef __linux__

#include "LinuxImu.h"
#include <cmath>
#include <filesystem>
#include <fstream>

static bool readFloat(const std::string &path, float &value)
{
    std::ifstream file(path);
    return static_cast<bool>(file >> value);
}

std::string findLinuxImu(const std::string &namePrefix, const std::string &root)
{
    std::error_code error;
    for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        std::ifstream file(it->path() / "name");
        std::string name;
        if (std::getline(file, name) && name.rfind(namePrefix, 0) == 0)
            return it->path().string();
    }
    return "";
}

bool readLinuxImu(const std::string &dir, const std::string &channel, ImuVector &value)
{
    const std::string base = dir + "/in_" + channel;
    float scale;
    ImuVector raw;
    if (!readFloat(base + "_scale", scale) || !readFloat(base + "_x_raw", raw.x) || !readFloat(base + "_y_raw", raw.y) ||
        !readFloat(base + "_z_raw", raw.z))
        return false;
    value = {raw.x * scale, raw.y * scale, raw.z * scale};
    return true;
}

ImuVector bmi270ToScreen(const ImuVector &v)
{
    return {v.y, -v.x, v.z};
}

ImuVector bmm150ToScreen(const ImuVector &v)
{
    return {v.y, v.x, -v.z};
}

bool tiltCompensatedHeading(const ImuVector &accel, const ImuVector &mag, float &degrees)
{
    const float g = std::sqrt(accel.x * accel.x + accel.y * accel.y + accel.z * accel.z);
    if (!(g > 0))
        return false;
    const ImuVector up = {accel.x / g, accel.y / g, accel.z / g};
    // Level direction away from the viewer: up x the screen's right edge. The top
    // edge itself is no use held upright.
    const float aheadY = up.z, aheadZ = -up.y;
    if (aheadY * aheadY + aheadZ * aheadZ < 0.06f) // within about 14 degrees of vertical
        return false;
    // mag x up points east, up x east points north, both level
    const ImuVector east = {mag.y * up.z - mag.z * up.y, mag.z * up.x - mag.x * up.z, mag.x * up.y - mag.y * up.x};
    const float northY = up.z * east.x - up.x * east.z;
    const float northZ = up.x * east.y - up.y * east.x;
    const float toEast = aheadY * east.y + aheadZ * east.z;
    const float toNorth = aheadY * northY + aheadZ * northZ;
    if (toEast == 0 && toNorth == 0)
        return false;
    degrees = std::atan2(toEast, toNorth) * 180.0f / static_cast<float>(M_PI);
    if (degrees < 0)
        degrees += 360.0f;
    return true;
}

#endif
