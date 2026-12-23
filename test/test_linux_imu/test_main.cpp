// Unit tests for src/platform/portduino/LinuxImu.cpp: findLinuxImu(),
// readLinuxImu(), bmi270ToScreen(), bmm150ToScreen() and
// tiltCompensatedHeading().
//
// The CardputerZero's kernel owns its BMI270 and BMM150 and numbers their IIO
// directories in probe order, next to unrelated IIO devices, so a chip has to
// be found by name and read through raw * scale. The two chips are mounted
// differently: their axes must be brought to the screen's before gravity can
// level the magnetic field, and the heading must stay put while the device is
// tilted between flat and upright, which is how it is held.
//
// Regressions guarded: reading whichever device comes first, dropping the
// scale, a swapped or mirrored mounting (a compass that turns backwards or is
// off by 90 or 180 degrees), and a heading that swings with tilt.
#include "TestUtil.h"
#include <unity.h>

#ifdef __linux__
#include "platform/portduino/LinuxImu.h"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

static std::filesystem::path root;

static void put(const std::string &file, const std::string &text)
{
    std::filesystem::create_directories((root / file).parent_path());
    std::ofstream(root / file) << text << "\n";
}

static void putChannel(const std::string &dir, const std::string &channel, const char *scale, int x, int y, int z)
{
    put(dir + "/in_" + channel + "_scale", scale);
    put(dir + "/in_" + channel + "_x_raw", std::to_string(x));
    put(dir + "/in_" + channel + "_y_raw", std::to_string(y));
    put(dir + "/in_" + channel + "_z_raw", std::to_string(z));
}

void setUp(void)
{
    char name[] = "/tmp/linux_imu_XXXXXX";
    root = mkdtemp(name);
}

void tearDown(void)
{
    std::filesystem::remove_all(root);
}

void test_find_matches_by_name_not_by_number()
{
    put("iio:device0/name", "m5ioe1");
    put("iio:device1/name", "bmm150");
    put("iio:device2/name", "bmi270");
    TEST_ASSERT_EQUAL_STRING((root / "iio:device2").c_str(), findLinuxImu("bmi27", root.string()).c_str());
    TEST_ASSERT_EQUAL_STRING((root / "iio:device1").c_str(), findLinuxImu("bmm150", root.string()).c_str());
}

void test_find_without_the_chip_is_empty()
{
    put("iio:device0/name", "m5ioe1");
    TEST_ASSERT_EQUAL_STRING("", findLinuxImu("bmm150", root.string()).c_str());
    TEST_ASSERT_EQUAL_STRING("", findLinuxImu("bmm150", (root / "absent").string()).c_str());
}

void test_read_applies_the_scale_per_axis()
{
    putChannel("d", "accel", "0.5", -4, 6, 20);
    ImuVector v;
    TEST_ASSERT_TRUE(readLinuxImu((root / "d").string(), "accel", v));
    TEST_ASSERT_FLOAT_WITHIN(1e-4, -2, v.x);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 3, v.y);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 10, v.z);
}

void test_read_fails_when_any_axis_is_missing()
{
    putChannel("d", "magn", "0.5", 1, 2, 3);
    std::filesystem::remove(root / "d/in_magn_z_raw");
    ImuVector v;
    TEST_ASSERT_FALSE(readLinuxImu((root / "d").string(), "magn", v));
}

// The two chips as they sit on the board: the magnetometer reads (-x, +y, -z)
// of the accelerometer.
void test_mounting_brings_both_chips_to_the_same_axes()
{
    const ImuVector accel = bmi270ToScreen({1, 2, 3});
    const ImuVector mag = bmm150ToScreen({-1, 2, -3});
    TEST_ASSERT_EQUAL_FLOAT(2, accel.x);
    TEST_ASSERT_EQUAL_FLOAT(-1, accel.y);
    TEST_ASSERT_EQUAL_FLOAT(3, accel.z);
    TEST_ASSERT_EQUAL_FLOAT(accel.x, mag.x);
    TEST_ASSERT_EQUAL_FLOAT(accel.y, mag.y);
    TEST_ASSERT_EQUAL_FLOAT(accel.z, mag.z);
}

// Screen-axis vectors for a device facing `heading`, its top edge raised by
// `pitch`, in a field that dips down.
static float headingAt(float heading, float pitch)
{
    const float h = heading * M_PI / 180, p = pitch * M_PI / 180;
    const float ahead = 0.3f * cosf(h), right = -0.3f * sinf(h), up = -0.4f;
    const ImuVector accel = {0, sinf(p), cosf(p)};
    const ImuVector mag = {right, ahead * cosf(p) + up * sinf(p), -ahead * sinf(p) + up * cosf(p)};
    float degrees = -1;
    TEST_ASSERT_TRUE(tiltCompensatedHeading(accel, mag, degrees));
    return degrees;
}

static void assertHeading(float expected, float actual)
{
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, remainderf(actual - expected, 360.0f));
}

void test_heading_flat_covers_the_four_directions()
{
    assertHeading(0, headingAt(0, 0));
    assertHeading(90, headingAt(90, 0)); // facing east: clockwise from north
    assertHeading(180, headingAt(180, 0));
    assertHeading(270, headingAt(270, 0));
}

void test_heading_holds_from_flat_to_upright()
{
    for (int pitch = 0; pitch <= 90; pitch += 15)
        for (int heading = 0; heading < 360; heading += 45)
            assertHeading(heading, headingAt(heading, pitch));
}

void test_heading_rejects_a_device_on_its_side_and_no_gravity()
{
    float degrees;
    TEST_ASSERT_FALSE(tiltCompensatedHeading({1, 0, 0}, {0.1f, 0.3f, -0.4f}, degrees));
    // 10 degrees off vertical is still too close, 20 is enough
    TEST_ASSERT_FALSE(tiltCompensatedHeading({cosf(0.175f), 0, sinf(0.175f)}, {0.1f, 0.3f, -0.4f}, degrees));
    TEST_ASSERT_TRUE(tiltCompensatedHeading({cosf(0.349f), 0, sinf(0.349f)}, {0.1f, 0.3f, -0.4f}, degrees));
    TEST_ASSERT_FALSE(tiltCompensatedHeading({0, 0, 0}, {0.1f, 0.3f, -0.4f}, degrees));
}

void setup()
{
    initializeTestEnvironment();
    UNITY_BEGIN();
    RUN_TEST(test_find_matches_by_name_not_by_number);
    RUN_TEST(test_find_without_the_chip_is_empty);
    RUN_TEST(test_read_applies_the_scale_per_axis);
    RUN_TEST(test_read_fails_when_any_axis_is_missing);
    RUN_TEST(test_mounting_brings_both_chips_to_the_same_axes);
    RUN_TEST(test_heading_flat_covers_the_four_directions);
    RUN_TEST(test_heading_holds_from_flat_to_upright);
    RUN_TEST(test_heading_rejects_a_device_on_its_side_and_no_gravity);
    exit(UNITY_END());
}
#else
void setUp(void) {}
void tearDown(void) {}

void setup()
{
    initializeTestEnvironment();
    UNITY_BEGIN();
    exit(UNITY_END());
}
#endif

void loop() {}
