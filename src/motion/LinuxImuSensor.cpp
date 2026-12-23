#include "LinuxImuSensor.h"

#ifdef PORTDUINO_LINUX_IMU

#include <cmath>

extern std::unique_ptr<graphics::Screen> screen;

static constexpr int32_t LINUX_IMU_POLL_INTERVAL_MS = 100;
static constexpr float STANDARD_GRAVITY = 9.80665f;
static constexpr float WAKE_THRESHOLD_G = 0.2f;
static constexpr float MIN_AXIS_RADIUS_G = 0.02f; // gauss; less than this is noise, not a calibration

bool LinuxImuSensor::init()
{
    accelDir = findLinuxImu("bmi27");
    ImuVector sample;
    if (accelDir.empty() || !readLinuxImu(accelDir, "accel", sample)) {
        LOG_INFO("No BMI270 in /sys/bus/iio/devices");
        return false;
    }
    magDir = findLinuxImu("bmm150"); // not fitted on every model
    LOG_INFO("BMI270 at %s, BMM150 at %s", accelDir.c_str(), magDir.empty() ? "(none)" : magDir.c_str());
    if (!magDir.empty())
        loadMagnetometerCalibration(compassCalibrationFileName, highestX, lowestX, highestY, lowestY, highestZ, lowestZ);
    return true;
}

int32_t LinuxImuSensor::runOnce()
{
    ImuVector accel;
    if (!readLinuxImu(accelDir, "accel", accel))
        return MOTION_SENSOR_IRQ_KEEPALIVE_MS;
    accel = bmi270ToScreen(accel);
    accel = {accel.x / STANDARD_GRAVITY, accel.y / STANDARD_GRAVITY, accel.z / STANDARD_GRAVITY};
    publishCompassAccelSample(accel.x, accel.y, accel.z);

    if (!magDir.empty())
        updateHeading(accel);

    if (!hasBaseline) {
        baseline = accel;
        hasBaseline = true;
        return LINUX_IMU_POLL_INTERVAL_MS;
    }
    const bool moved = std::fabs(accel.x - baseline.x) > WAKE_THRESHOLD_G || std::fabs(accel.y - baseline.y) > WAKE_THRESHOLD_G ||
                       std::fabs(accel.z - baseline.z) > WAKE_THRESHOLD_G;
    baseline = {baseline.x * 0.8f + accel.x * 0.2f, baseline.y * 0.8f + accel.y * 0.2f, baseline.z * 0.8f + accel.z * 0.2f};
    if (moved)
        wakeScreen();
    return LINUX_IMU_POLL_INTERVAL_MS;
}

void LinuxImuSensor::updateHeading(const ImuVector &accel)
{
    ImuVector mag;
    const bool ok = readLinuxImu(magDir, "magn", mag);
    if (doCalibration) {
        beginCalibrationDisplay(showingScreen);
        if (ok && seedPending) {
            seedCalibrationExtrema(mag.x, mag.y, mag.z, highestX, lowestX, highestY, lowestY, highestZ, lowestZ);
            seedPending = false;
        }
        if (ok)
            updateCalibrationExtrema(mag.x, mag.y, mag.z, highestX, lowestX, highestY, lowestY, highestZ, lowestZ);
        // Failed reads must not hold calibration open past its deadline
        finishCalibrationIfExpired(showingScreen, compassCalibrationFileName, highestX, lowestX, highestY, lowestY, highestZ,
                                   lowestZ);
    }
    if (!ok)
        return;

    // Hard-iron offset, then diagonal soft-iron scale, from the calibration
    // extrema
    mag.x -= (highestX + lowestX) * 0.5f;
    mag.y -= (highestY + lowestY) * 0.5f;
    mag.z -= (highestZ + lowestZ) * 0.5f;
    const float radiusX = (highestX - lowestX) * 0.5f;
    const float radiusY = (highestY - lowestY) * 0.5f;
    const float radiusZ = (highestZ - lowestZ) * 0.5f;
    if (radiusX > MIN_AXIS_RADIUS_G && radiusY > MIN_AXIS_RADIUS_G && radiusZ > MIN_AXIS_RADIUS_G) {
        const float avgRadius = (radiusX + radiusY + radiusZ) / 3.0f;
        mag = {mag.x * avgRadius / radiusX, mag.y * avgRadius / radiusY, mag.z * avgRadius / radiusZ};
    }
    mag = bmm150ToScreen(mag);
    publishCompassMagSample(mag.x, mag.y, mag.z);

    float heading;
    if (screen && tiltCompensatedHeading(accel, mag, heading))
        screen->setHeading(applyCompassOrientation(heading));
}

void LinuxImuSensor::calibrate(uint16_t forSeconds)
{
    if (magDir.empty())
        return;
    seedPending = true;
    startCalibrationWindow(forSeconds);
}

#endif
