#pragma once

#include <string>

struct ImuVector {
    float x = 0, y = 0, z = 0;
};

/// The kernel's IIO directory under root for the chip whose name starts with
/// namePrefix; empty when there is none
std::string findLinuxImu(const std::string &namePrefix, const std::string &root = "/sys/bus/iio/devices");

/// Read a channel ("accel" in m/s^2, "magn" in gauss) on the chip's own axes;
/// false if any part is unreadable
bool readLinuxImu(const std::string &dir, const std::string &channel, ImuVector &value);

/// CardputerZero mounting. Screen axes: x right, y to the top edge, z out of
/// the screen
ImuVector bmi270ToScreen(const ImuVector &v);
ImuVector bmm150ToScreen(const ImuVector &v);

/// Degrees clockwise from magnetic north, from screen-axis vectors, at any
/// pitch from flat to upright. False when a side edge points nearly straight
/// up, or there is no usable field.
bool tiltCompensatedHeading(const ImuVector &accel, const ImuVector &mag, float &degrees);
