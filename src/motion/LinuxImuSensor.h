#pragma once

#include "MotionSensor.h"

#ifdef PORTDUINO_LINUX_IMU

#include "platform/portduino/LinuxImu.h"

// CardputerZero's BMI270 and BMM150, which the kernel's drivers own: read
// through sysfs, not over I2C
class LinuxImuSensor : public MotionSensor
{
  private:
    std::string accelDir, magDir;
    ImuVector baseline;
    bool hasBaseline = false;
    bool showingScreen = false;
    bool seedPending = false; // seed the calibration extrema from the first sample of the window
    static constexpr const char *compassCalibrationFileName = "/prefs/compass_linux.dat";
    float highestX = 0, lowestX = 0, highestY = 0, lowestY = 0, highestZ = 0, lowestZ = 0;

    void updateHeading(const ImuVector &accel);

  public:
    LinuxImuSensor() : MotionSensor(ScanI2C::DEVICE_NONE) {}
    virtual bool init() override;
    virtual int32_t runOnce() override;
    virtual void calibrate(uint16_t forSeconds) override;
    virtual bool providesHeading() const override { return !magDir.empty(); }
};

#endif
