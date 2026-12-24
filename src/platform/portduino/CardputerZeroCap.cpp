#include "configuration.h"

#if defined(CARDPUTER_ZERO) && defined(__linux__)

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#include <unistd.h>

// The Cap LoRa-1262 routes its antenna through P0 of this PI4IOE5V6408, which powers up as an input.
static constexpr const char *CAP_I2C_BUS = "/dev/i2c-1";
static constexpr int CAP_EXPANDER_ADDR = 0x43;

static bool enableCapAntenna()
{
    // Output high, then out of high impedance, then an output, so the pin never drives low on the way
    static const uint8_t writes[][2] = {{0x05, 0x01}, {0x07, 0x00}, {0x03, 0x01}};

    const int fd = open(CAP_I2C_BUS, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return false;
    bool ok = ioctl(fd, I2C_SLAVE, CAP_EXPANDER_ADDR) == 0;
    for (const auto &w : writes)
        ok = ok && write(fd, w, sizeof(w)) == (ssize_t)sizeof(w);
    const int error = errno;
    close(fd);
    errno = error;
    return ok;
}

// Here rather than in the launch script: the I2C scan's DFRobot Lark probe writes 0 to register 0x05.
void lateInitVariant()
{
    if (enableCapAntenna())
        LOG_INFO("Cap LoRa-1262 antenna switch on");
    else
        LOG_ERROR("Cap LoRa-1262 antenna switch failed: %s", strerror(errno));
}

#endif
