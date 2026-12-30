/*

TTGO T-BEAM Tracker for The Things Network

Copyright (C) 2018 by Xose Pérez <xose dot perez at gmail dot com>

This code requires LMIC library by Matthijs Kooijman
https://github.com/matthijskooijman/arduino-lmic

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.

*/

#pragma once

#include <Arduino.h>

#if __has_include("Melopero_RV3028.h")
#include "Melopero_RV3028.h"
#endif
#if __has_include(<PCF8xRTC.h>)
#include <PCF8xRTC.h>
#endif

/* Offer chance for variant-specific defines */
#include "variant.h"

// Both PCF parts answer at the same address and differ only in register layout, so a variant
// picks one by defining PCF8563_RTC or PCF85063_RTC to it.
#if defined(PCF8563_RTC)
#define PCF_RTC_ADDRESS PCF8563_RTC
#define PCF_RTC_CHIP PCF8xRTC::PCF8563
#elif defined(PCF85063_RTC)
#define PCF_RTC_ADDRESS PCF85063_RTC
#define PCF_RTC_CHIP PCF8xRTC::PCF85063
#endif

// -----------------------------------------------------------------------------
// Display feature overrides
// -----------------------------------------------------------------------------

// Allow build environments to opt-in explicitly to the E-Ink UI stack while
// keeping headless targets slim by default. Existing variants that already
// define USE_EINK continue to work without additional flags.
#ifndef MESHTASTIC_USE_EINK_UI
#ifdef USE_EINK
#define MESHTASTIC_USE_EINK_UI 1
#else
#define MESHTASTIC_USE_EINK_UI 0
#endif
#endif

#if MESHTASTIC_USE_EINK_UI
#ifndef USE_EINK
#define USE_EINK
#endif
#else
#undef USE_EINK
#endif

// What BaseUI draws for an e-ink panel, apart from how the panel is driven; meshtasticd sets it to render an e-ink device.
#ifndef BASEUI_EINK_LAYOUT
#ifdef USE_EINK
#define BASEUI_EINK_LAYOUT 1
#else
#define BASEUI_EINK_LAYOUT 0
#endif
#endif

// -----------------------------------------------------------------------------
// Version
// -----------------------------------------------------------------------------

// If app version is not specified we assume we are not being invoked by the build script
#ifndef APP_VERSION
#error APP_VERSION must be set by the build environment
#endif

// FIXME: This is still needed by the Bluetooth Stack and needs to be replaced by something better. Remnant of the old versioning
// system.
#ifndef HW_VERSION
#define HW_VERSION "1.0"
#endif

// -----------------------------------------------------------------------------
// Configuration
// -----------------------------------------------------------------------------

// Pre-hop drop handling (compile-time flag).
#ifndef MESHTASTIC_PREHOP_DROP
#define MESHTASTIC_PREHOP_DROP 1
#endif

// Use polynomial approximations for trigonometric functions to save flash.
// Override with -D MESHTASTIC_TRIG_APPROX=0 for exact trig for special use cases e.g. close to Earth's poles.
#ifndef MESHTASTIC_TRIG_APPROX
#define MESHTASTIC_TRIG_APPROX 1
#endif

// Debug/test only: let a wired client (serial/TCP) inject frames into the RX pipeline as if they had
// arrived over LoRa - a SIMULATOR_APP ToRadio packet is delivered through the real receive path on real
// hardware (see MeshService::injectAsReceived). This forges over-the-air traffic, so it MUST stay 0 in
// any shipping build; enable per-build with -D MESHTASTIC_ENABLE_FRAME_INJECTION=1.
#ifndef MESHTASTIC_ENABLE_FRAME_INJECTION
#define MESHTASTIC_ENABLE_FRAME_INJECTION 0
#endif

// Answer a unicast NodeInfo request aimed at another node from our local cache, replying with the
// sender spoofed as that node. Off by default; enable per-build with
// -D MESHTASTIC_ENABLE_NODEINFO_DIRECT_RESPONSE=1. Unit-test builds opt in so the suite keeps
// covering the path (mirrors TMM_HAS_NODEINFO_CACHE's PIO_UNIT_TESTING opt-in).
#ifndef MESHTASTIC_ENABLE_NODEINFO_DIRECT_RESPONSE
#ifdef PIO_UNIT_TESTING
#define MESHTASTIC_ENABLE_NODEINFO_DIRECT_RESPONSE 1
#else
#define MESHTASTIC_ENABLE_NODEINFO_DIRECT_RESPONSE 0
#endif
#endif

/// Convert a preprocessor name into a quoted string
#define xstr(s) ystr(s)
#define ystr(s) #s

/// Convert a preprocessor name into a quoted string and if that string is empty use "unset"
#define optstr(s) (xstr(s)[0] ? xstr(s) : "unset")

// Nop definition for these attributes that are specific to ESP32
#ifndef EXT_RAM_ATTR
#define EXT_RAM_ATTR
#endif
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
#ifndef RTC_DATA_ATTR
#define RTC_DATA_ATTR
#endif
#ifndef EXT_RAM_BSS_ATTR
#define EXT_RAM_BSS_ATTR EXT_RAM_ATTR
#endif

// -----------------------------------------------------------------------------
// Regulatory overrides
// -----------------------------------------------------------------------------

// Override user saved region, for producing region-locked builds
// #define REGULATORY_LORA_REGIONCODE meshtastic_Config_LoRaConfig_RegionCode_SG_923

// Total system gain in dBm to subtract from Tx power to remain within regulatory and Tx PA limits
// The value consists of PA gain + antenna gain (if variant has a non-removable antenna)
// TX_GAIN_LORA should be set with definitions below for common modules, or in variant.h.

// Gain for common modules with transmit PAs
#ifdef EBYTE_E22_900M30S
// 10dB PA gain and 30dB rated output; based on measurements from
// https://github.com/S5NC/EBYTE_ESP32-S3/blob/main/E22-900M30S%20power%20output%20testing.txt
#define TX_GAIN_LORA 7
#define SX126X_MAX_POWER 22
#endif

#ifdef EBYTE_E22_900M33S
// 25dB PA gain and 33dB rated output; based on TX Power Curve from E22-900M33S_UserManual_EN_v1.0.pdf
#define TX_GAIN_LORA 25
#define SX126X_MAX_POWER 8
#endif

#ifdef NICERF_MINIF27
// Note that datasheet power level of 9 corresponds with SX1262 at 22dBm
// Maximum output power of 29dBm with VCC_PA = 5V
#define TX_GAIN_LORA 7
#define SX126X_MAX_POWER 22
#endif

#ifdef NICERF_F30_HF
// Maximum output power of 29.6dBm with VCC = 5V and SX1262 at 22dBm
#define TX_GAIN_LORA 8
#define SX126X_MAX_POWER 22
#endif

#ifdef NICERF_F30_LF
// Maximum output power of 32.0dBm with VCC = 5V and SX1262 at 22dBm
#define TX_GAIN_LORA 10
#define SX126X_MAX_POWER 22
#endif

#ifdef USE_GC1109_PA
// Power Amps are often non-linear, so we can use an array of values for the power curve
#define NUM_PA_POINTS 22
#define TX_GAIN_LORA 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 10, 10, 9, 9, 8, 7
#endif

#ifdef USE_KCT8103L_PA
// Power Amps are often non-linear, so we can use an array of values for the power curve
#if defined(HELTEC_WIRELESS_TRACKER_V2)
#define NUM_PA_POINTS 22
#define TX_GAIN_LORA 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 13, 13, 13, 12, 12, 11, 10, 9, 8, 7
#elif defined(HELTEC_MESH_NODE_T096)
#define NUM_PA_POINTS 22
#define TX_GAIN_LORA 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 14, 13, 13, 13, 12, 11, 10, 9, 8, 7
#elif defined(HELTEC_V4_R8)
#define NUM_PA_POINTS 22
#define TX_GAIN_LORA 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 13, 12, 12, 11, 11, 10, 9, 8, 7
#else
// If a board enables USE_KCT8103L_PA but does not match a known variant and has
// not already provided a PA curve, fail at compile time to avoid unsafe defaults.
#if !defined(NUM_PA_POINTS) || !defined(TX_GAIN_LORA)
#error "USE_KCT8103L_PA is defined, but no PA gain curve (NUM_PA_POINTS / TX_GAIN_LORA) is configured for this board."
#endif
#endif
#endif

#ifdef USE_KCT8103L_PA_ONLY
#if defined(HELTEC_MESH_TOWER_V2)
#define NUM_PA_POINTS 22
#define TX_GAIN_LORA 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 8, 7
#endif
#endif

#ifdef RAK13302
#define NUM_PA_POINTS 22
#define TX_GAIN_LORA 7, 8, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 8
#endif

#ifdef SEEED_WIO_TRACKER_L1_PRO_1W
// Indexed by SX1262 output power in dBm, matching RadioInterface::limitPower().
// Bench: 2/5/9/12 dBm drive gave 20.1/23.1/26.1/28.1 dBm out, matching Seeed's Fig. 7.
#define NUM_PA_POINTS 22
#define TX_GAIN_LORA 18, 18, 18, 18, 18, 18, 17, 17, 17, 17, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16
#endif

// Default system gain to 0 if not defined
#ifndef NUM_PA_POINTS
#define NUM_PA_POINTS 1
#endif

#ifndef TX_GAIN_LORA
#define TX_GAIN_LORA 0
#endif

#ifndef HAS_LORA_FEM
#define HAS_LORA_FEM 0
#endif

// -----------------------------------------------------------------------------
// Feature toggles
// -----------------------------------------------------------------------------

// Disable use of the NTP library and related features
// #define DISABLE_NTP

// Disable the welcome screen and allow
// #define DISABLE_WELCOME_UNSET

// -----------------------------------------------------------------------------
// OLED & Input
// -----------------------------------------------------------------------------
#define SSD1306_ADDRESS_L 0x3C // Addr = 0
#define SSD1306_ADDRESS_H 0x3D // Addr = 1

#if (defined(SEEED_WIO_TRACKER_L1) || defined(SEEED_WIO_TRACKER_L1_PRO_1W)) && !defined(SEEED_WIO_TRACKER_L1_EINK)
#define SSD1306_ADDRESS SSD1306_ADDRESS_H
#define USE_SH1106
#endif
#define ST7567_ADDRESS 0x3F

// The SH1106 controller is almost, but not quite, the same as SSD1306
// Define this if you know you have that controller or your "SSD1306" misbehaves.
// #define USE_SH1106

// Define if screen should be mirrored left to right
// #define SCREEN_MIRROR

// I2C Keyboards (M5Stack, RAK14004, T-Deck, T-Deck Pro, T-Lora Pager, CardKB, BBQ10, MPR121, TCA8418)
#define CARDKB_ADDR 0x5F
#define TDECK_KB_ADDR 0x55
#define BBQ10_KB_ADDR 0x1F
#define MPR121_KB_ADDR 0x5A
#define TCA8418_KB_ADDR 0x34
#define TSTC8_KB_V1_ADDR 0x6C // STC8H companion-MCU keypad on the ThinkNode-M9 V1
#define TSTC8_KB_V2_ADDR 0x6D // STC8H companion-MCU keypad on the ThinkNode-M9 V2

// -----------------------------------------------------------------------------
// SENSOR
// -----------------------------------------------------------------------------
#define BME_ADDR 0x76
#define BME_ADDR_ALTERNATE 0x77
#define MCP9808_ADDR 0x18
#define INA_ADDR 0x40 // same as SHT2X
#define INA_ADDR_ALTERNATE 0x41
#define INA_ADDR_WAVESHARE_UPS 0x43
#define INA3221_ADDR 0x42
#define MAX1704X_ADDR 0x36
#define QMC6310U_ADDR 0x1C
#define QMI8658_ADDR 0x6B
#define QMC5883L_ADDR 0x0D
#define HMC5883L_ADDR 0x1E // same as Modulino Buzzer (pinstrap 0x3C / 2) and DS248X_ADDR_ALT6
#define MMC5983MA_ADDR 0x30
#define QMC6309_ADDR 0x7C
#define SHTC3_ADDR 0x70
#define LPS22HB_ADDR 0x5C
#define LPS22HB_ADDR_ALT 0x5D
#define SFA30_ADDR 0x5D
#define SHTXX_ADDR 0x44
#define SHTXX_ADDR_ALT 0x45
#define PMSA003I_ADDR 0x12
#define QMA6100P_ADDR 0x12
#define AHT10_ADDR 0x38
#define RCWL9620_ADDR 0x57
#define VEML7700_ADDR 0x10
#define TSL25911_ADDR 0x29
#define OPT3001_ADDR 0x45
#define OPT3001_ADDR_ALT 0x44
#define MLX90632_ADDR 0x3A
#define DFROBOT_LARK_ADDR 0x42
#define DFROBOT_RAIN_ADDR 0x1d
#define NAU7802_ADDR 0x2A
#define MAX30102_ADDR 0x57
#define SCD4X_ADDR 0x62
#define CW2015_ADDR 0x62
#define CW2217_ADDR 0x64
#define MLX90614_ADDR_DEF 0x5A
#define CGRADSENS_ADDR 0x66
#define LTR390UV_ADDR 0x53
#define XPOWERS_AXP192_AXP2101_ADDRESS 0x34 // same adress as TCA8418_KB and SparkFun Qwiic Buzzer
#define PCT2075_ADDR 0x37
#define BQ27220_ADDR 0x55 // same address as TDECK_KB
#define BQ25896_ADDR 0x6B
#define LTR553ALS_ADDR 0x23
#define SGP40_ADDR 0x59 // also the SGP41; the driver tells them apart
#define SEN5X_ADDR 0x69
#define SEN6X_ADDR 0x6B // same as QMI8658_ADDR and BQ25896_ADDR
#define SCD30_ADDR 0x61
#define ADS1X15_ADDR 0x48
#define ADS1X15_ADDR_ALT1 0x49
#define ADS1X15_ADDR_ALT2 0x4A
#define ADS1X15_ADDR_ALT3 0x4B
#define DS248X_ADDR 0x18      // same as MCP9808_ADDR, STK8BXX_ADDR and LIS3DH_ADDR
#define DS248X_ADDR_ALT1 0x19 // same as LIS3DH_ADDR_ALT and BMA423_ADDR
#define DS248X_ADDR_ALT2 0x1A // same as CST328_ADDR
#define DS248X_ADDR_ALT3 0x1B
#define DS248X_ADDR_ALT4 0x1C // same as QMC6310U_ADDR
#define DS248X_ADDR_ALT5 0x1D // same as DFROBOT_RAIN_ADDR
#define DS248X_ADDR_ALT6 0x1E // same as HMC5883L_ADDR
#define DS248X_ADDR_ALT7 0x1F // same as BBQ10_KB_ADDR
#define HM330X_ADDR 0x40
#define AS3935_ADDR 0x03 // both address pins tied high, the common breakout-board default
#define AS3935_ADDR_ALT 0x01
#define AS3935_ADDR_ALT2 0x02

// -----------------------------------------------------------------------------
// ACCELEROMETER
// -----------------------------------------------------------------------------
#define MPU6050_ADDR 0x68
#define STK8BXX_ADDR 0x18
#define LIS3DH_ADDR 0x18
#define LIS3DH_ADDR_ALT 0x19
#define BMA423_ADDR 0x19
#define LSM6DS3_ADDR 0x6A
#define BMX160_ADDR 0x69
#define ICM20948_ADDR 0x69
#define ICM20948_ADDR_ALT 0x68
#define BHI260AP_ADDR 0x28
#define BMM150_ADDR 0x13
// BMM350: 0x14 on Grove units (M5Stack Unit DoF9), shared with the ES7243E codec; 0x15 where ADSEL is
// strapped high (MeshPager X2).
#define BMM350_ADDR 0x14 // same as ES7243E_ADDR
#define BMM350_ADDR_ALT 0x15
#define DA217_ADDR 0x26
#define BMI270_ADDR 0x68
#define BMI270_ADDR_ALT 0x69
#define ICM42607P_ADDR 0x68
#define ICM42607P_ADDR_ALT 0x69

// -----------------------------------------------------------------------------
// LED
// -----------------------------------------------------------------------------
#define NCP5623_ADDR 0x38
#define LP5562_ADDR 0x30
#define LP5814_ADDR 0x2C

// -----------------------------------------------------------------------------
// Audio Codec
// -----------------------------------------------------------------------------
#if not __has_include("Codecs/es8311/ES8311.h")
#define ES8311_ADDR 0x18 // same address as MCP9808_ADDR / STK8BXX_ADDR / LIS3DH_ADDR
#endif
#define ES7243E_ADDR 0x14

// -----------------------------------------------------------------------------
// Security
// -----------------------------------------------------------------------------

// -----------------------------------------------------------------------------
// IO Expander
// -----------------------------------------------------------------------------
#define TCA9535_ADDR 0x20
#define TCA9555_ADDR 0x26

// -----------------------------------------------------------------------------
// Touchscreen
// -----------------------------------------------------------------------------
#define FT6336U_ADDR 0x48 // same address as ADS1115
#define CST328_ADDR 0x1A  // same address as CST226SE
#define CHSC6X_ADDR 0x2E
#define CST226SE_ADDR_ALT 0x5A
#define GT911_ADDR 0x5D // same address as SFA30_ADDR / LPS22HB_ADDR_ALT

// -----------------------------------------------------------------------------
// RAK12035VB Soil Monitor (using RAK12023 up to 3 RAK12035 monitors can be connected)
// - the default i2c address for this sensor is 0x20, and users are instructed to
// set 0x21 and 0x22 for the second and third sensor if present.
// -----------------------------------------------------------------------------
#define RAK120351_ADDR 0x20
#define RAK120352_ADDR 0x21
#define RAK120353_ADDR 0x22

// -----------------------------------------------------------------------------
// BIAS-T Generator
// -----------------------------------------------------------------------------
#define TPS65233_ADDR 0x60

// convert 24-bit color to 16-bit (56K)
#define COLOR565(r, g, b) (((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xF8) >> 3))

#if defined(VEXT_ENABLE) && !defined(VEXT_ON_VALUE)
// Older variant.h files might not be defining this value, so stay with the old default
#define VEXT_ON_VALUE LOW
#endif

// -----------------------------------------------------------------------------
// Rotary encoder
// -----------------------------------------------------------------------------
#ifndef ROTARY_DELAY
#define ROTARY_DELAY 5
#endif

// -----------------------------------------------------------------------------
// GPS
// -----------------------------------------------------------------------------

#ifndef GPS_BAUDRATE
#define GPS_BAUDRATE 9600
#define GPS_BAUDRATE_FIXED 0
#elif !defined(GPS_BAUDRATE_FIXED)
#define GPS_BAUDRATE_FIXED 1
#endif

#ifndef GPS_THREAD_INTERVAL
#define GPS_THREAD_INTERVAL 200
#endif

/* Step #2: follow with defines common to the architecture;
   also enable HAS_ option not specifically disabled by variant.h */
#include "architecture.h"

#ifndef DEFAULT_REBOOT_SECONDS
#define DEFAULT_REBOOT_SECONDS 7
#endif

#ifndef DEFAULT_SHUTDOWN_SECONDS
#define DEFAULT_SHUTDOWN_SECONDS 2
#endif

#ifndef MINIMUM_SAFE_FREE_HEAP
#define MINIMUM_SAFE_FREE_HEAP 1500
#endif

#ifndef WIRE_INTERFACES_COUNT
// Officially an NRF52 macro
// Repurposed cross-platform to identify devices using Wire1
// The SenseCAP Indicator has a second bus bridged to the RP2040 (I2CProxy)
#if defined(I2C_SDA1) || defined(PIN_WIRE1_SDA) || defined(SENSECAP_INDICATOR)
#define WIRE_INTERFACES_COUNT 2
#elif HAS_WIRE
#define WIRE_INTERFACES_COUNT 1
#endif
#endif

/* Step #3: mop up with disabled values for HAS_ options not handled by the above two */

#ifndef HAS_WIFI
#define HAS_WIFI 0
#endif
#ifndef HAS_ETHERNET
#define HAS_ETHERNET 0
#endif
#if (defined(USE_WS5500) || defined(USE_CH390D)) && !HAS_ETHERNET
#error "USE_WS5500 and USE_CH390D require HAS_ETHERNET"
#endif
#ifndef HAS_SCREEN
#define HAS_SCREEN 0
#endif
#ifndef HAS_TFT
#define HAS_TFT 0
#endif
// A TFT whose picture follows the device as it's turned, from the accelerometer (TFTDisplay::setQuarterTurns)
#ifndef HAS_SCREEN_AUTO_ROTATE
#define HAS_SCREEN_AUTO_ROTATE 0
#endif
// Opt-in: build the BaseUI games frame (Snake). Off by default; enable per build/variant with
// -DBASEUI_HAS_GAMES=1 (requires HAS_SCREEN and a non-color BaseUI display).
#ifndef BASEUI_HAS_GAMES
#define BASEUI_HAS_GAMES 0
#endif
// Breakout's paddle on keypads that report presses but no hold: a direction starts the paddle moving, the same
// direction again stops it, the other reverses it. Opt-in per variant.
#ifndef BREAKOUT_TOGGLE_PADDLE
#define BREAKOUT_TOGGLE_PADDLE 0
#endif
// Draw BaseUI straight into an RGB565 frame buffer instead of a 1-bit one, so any pixel can take any
// colour. Opt-in per variant; needs the OLED library built with OLEDDISPLAY_OVERRIDABLE_DRAW.
#ifndef BASEUI_NATIVE_RGB565
#define BASEUI_NATIVE_RGB565 0
#endif
// Native RGB565 without its second frame (the copy of what the panel was last sent): dirty bands go out full width
// instead of trimmed to what changed. Halves the frame buffer RAM, for boards that cannot spare a second frame.
#ifndef BASEUI_NATIVE_SINGLE_BUFFER
#define BASEUI_NATIVE_SINGLE_BUFFER 0
#endif
// Opt-in: build the BaseUI map frame (basemap tiles + node markers, with pan/zoom/follow-me).
// Off by default because it costs real flash and needs a provisioned MAP.BIN to be useful; enable
// per build/variant with -DBASEUI_HAS_MAP=1. Independent of InkHUD's own map applet, which shares
// the tile decoder in graphics/niche/Map/ and is always built.
#ifndef BASEUI_HAS_MAP
#define BASEUI_HAS_MAP 0
#endif
// Map frame on devices whose up/down keys are free there: they zoom directly, and the Map menu drops its
// Zoom entry. Opt-in per variant; needs BASEUI_HAS_MAP.
#ifndef BASEUI_MAP_UPDOWN_ZOOMS
#define BASEUI_MAP_UPDOWN_ZOOMS 0
#endif
#if BASEUI_HAS_MAP
// Two hard requirements on top of the opt-in. Both silently force the flag back off rather than
// failing the build, so a blanket -DBASEUI_HAS_MAP=1 across a build matrix stays usable - the map
// simply doesn't appear on targets that can't carry it.
//
// 1. A display with the pixels to make a map worth drawing: color TFT or E-Ink. Monochrome OLED is
//    excluded. The TFT half mirrors GRAPHICS_TFT_COLORING_ENABLED in graphics/TFTColorRegions.h,
//    spelled out from the same underlying macros because that header includes this one - keep the
//    two in sync.
// 2. Somewhere to keep a basemap, i.e. a target one of the two tile sources actually covers: a real
//    SD card (MapTileSourceSD), or a filesystem with room to spare - ESP32's LittleFS and
//    portduino's host filesystem (MapTileSourceFile). This is what rules out nRF52 boards with no
//    SD slot: FSCom there is InternalFS, a ~28KB partition nowhere near a usable bake, so the frame
//    could only ever show the empty marker-only fallback.
#if !(HAS_TFT || defined(HAS_SPI_TFT) || defined(HAS_HUB75_NATIVE) || defined(USE_EINK))
#undef BASEUI_HAS_MAP
#define BASEUI_HAS_MAP 0
#elif !defined(HAS_SDCARD) && !defined(ARCH_PORTDUINO) && !defined(ARCH_ESP32)
#undef BASEUI_HAS_MAP
#define BASEUI_HAS_MAP 0
#endif
#endif
// Colour map tiles in device-ui's layout (/maps/<style>/z/x/y.png on the SD card), MAP.BIN when there are none.
// Opt-in per variant; needs BASEUI_HAS_MAP, BASEUI_NATIVE_RGB565 and a card: HAS_SDCARD, the Indicator's RP2040 one,
// or portduino's data folder standing in for it.
#ifndef BASEUI_MAP_PNG_TILES
#define BASEUI_MAP_PNG_TILES 0
#endif
#if BASEUI_MAP_PNG_TILES &&                                                                                                      \
    !(BASEUI_HAS_MAP && BASEUI_NATIVE_RGB565 && (defined(HAS_SDCARD) || defined(SENSECAP_INDICATOR) || defined(ARCH_PORTDUINO)))
#undef BASEUI_MAP_PNG_TILES
#define BASEUI_MAP_PNG_TILES 0
#endif
// Also decode JPEG map tiles (stored under the same .png names), for imagery sources that serve only JPEG.
// Opt-in per variant, with JPEGDEC in its lib_deps; needs BASEUI_MAP_PNG_TILES.
#ifndef BASEUI_MAP_JPEG_TILES
#define BASEUI_MAP_JPEG_TILES 0
#endif
#if BASEUI_MAP_JPEG_TILES && !BASEUI_MAP_PNG_TILES
#undef BASEUI_MAP_JPEG_TILES
#define BASEUI_MAP_JPEG_TILES 0
#endif
// Fetch a missing map tile over WiFi, from the URL template in /maps/<style>/.url, and cache it to the card beside
// the tiles already there. On demand only - never a bulk download, and never brings WiFi up by itself.
// Opt-in per variant; needs BASEUI_MAP_PNG_TILES and ESP32, or portduino on Linux with libcurl linked in.
#ifndef BASEUI_MAP_ONLINE_TILES
#define BASEUI_MAP_ONLINE_TILES 0
#endif
#if BASEUI_MAP_ONLINE_TILES && !(BASEUI_MAP_PNG_TILES && (defined(ARCH_ESP32) || (defined(ARCH_PORTDUINO) && defined(__linux__))))
#undef BASEUI_MAP_ONLINE_TILES
#define BASEUI_MAP_ONLINE_TILES 0
#endif
// Map zoom, pan and Follow Me as buttons on the Map frame instead of Map menu entries, for touch panels; a long
// press there then opens only the tile style picker, where there is one. Opt-in per variant; needs BASEUI_HAS_MAP.
#ifndef BASEUI_MAP_ONSCREEN_CONTROLS
#define BASEUI_MAP_ONSCREEN_CONTROLS 0
#endif
#if BASEUI_MAP_ONSCREEN_CONTROLS && !BASEUI_HAS_MAP
#undef BASEUI_MAP_ONSCREEN_CONTROLS
#define BASEUI_MAP_ONSCREEN_CONTROLS 0
#endif
// Put the on-screen map controls in the bottom corner rather than centred down the edge. For landscape
// panels, where a centred column cuts the map in half. Opt-in per variant; needs BASEUI_MAP_ONSCREEN_CONTROLS.
#ifndef BASEUI_MAP_CONTROLS_BOTTOM
#define BASEUI_MAP_CONTROLS_BOTTOM 0
#endif
#if BASEUI_MAP_CONTROLS_BOTTOM && !BASEUI_MAP_ONSCREEN_CONTROLS
#undef BASEUI_MAP_CONTROLS_BOTTOM
#define BASEUI_MAP_CONTROLS_BOTTOM 0
#endif
// Map > Navigate: pick a node, waypoint or typed position and the map draws a line and distance to it. Opt-in per
// variant; needs BASEUI_HAS_MAP, and a Map menu to reach it from - the on-screen-controls builds keep theirs only with
// BASEUI_MAP_PNG_TILES.
#ifndef BASEUI_MAP_NAVIGATION
#define BASEUI_MAP_NAVIGATION 0
#endif
#if BASEUI_MAP_NAVIGATION && !(BASEUI_HAS_MAP && (!BASEUI_MAP_ONSCREEN_CONTROLS || BASEUI_MAP_PNG_TILES))
#undef BASEUI_MAP_NAVIGATION
#define BASEUI_MAP_NAVIGATION 0
#endif
// Waypoints > New Waypoint Here: a name, note, emote pin and expiry for a waypoint at our position, sent on the
// primary channel. Opt-in per variant - the text needs a keyboard, or a touch keyboard.
#ifndef BASEUI_WAYPOINT_EDITOR
#define BASEUI_WAYPOINT_EDITOR 0
#endif
#if BASEUI_WAYPOINT_EDITOR && MESHTASTIC_EXCLUDE_WAYPOINT
#undef BASEUI_WAYPOINT_EDITOR
#define BASEUI_WAYPOINT_EDITOR 0
#endif
// Navigate > Address, searched over WiFi on the online tile fetcher's task. On wherever both of those are.
#define BASEUI_MAP_ADDRESS_SEARCH (BASEUI_MAP_NAVIGATION && BASEUI_MAP_ONLINE_TILES)
// WiFi screen menu: scan for networks, join one with a typed password, and keep a list of known networks to rejoin -
// switching to the strongest known one when the current one stays out of reach. Opt-in per variant; ESP32 WiFi only.
#ifndef BASEUI_WIFI_MANAGER
#define BASEUI_WIFI_MANAGER 0
#endif
#if BASEUI_WIFI_MANAGER && !(HAS_WIFI && defined(ARCH_ESP32) && !defined(MESHTASTIC_EXCLUDE_WIFI))
#undef BASEUI_WIFI_MANAGER
#define BASEUI_WIFI_MANAGER 0
#endif
// Street routes for Map > Navigate, fetched the same way; without them the map draws a straight line.
#define BASEUI_MAP_ROUTING (BASEUI_MAP_NAVIGATION && BASEUI_MAP_ONLINE_TILES)
// Whether a touchscreen tap with nothing under it pages to the next frame, and beeps for it. Off: frames are swiped
// between, and a stray touch shouldn't change them. Physical buttons reporting the same event page either way.
#ifndef BASEUI_TAP_ADVANCES_FRAME
#define BASEUI_TAP_ADVANCES_FRAME 0
#endif
// Display > Panel VCOM: steps an ST7789's VCOM live, to find the value that stops image retention before baking it
// in as ST7789_VCOMS. A tuning aid, opt-in per variant.
#ifndef BASEUI_PANEL_VCOM_TUNING
#define BASEUI_PANEL_VCOM_TUNING 0
#endif
// Default Dark's navy canvas drawn as the full-screen RGB565 image in graphics/img/background.h, where its size
// matches the panel. Opt-in per variant; needs BASEUI_NATIVE_RGB565.
#ifndef BASEUI_BACKGROUND_IMAGE
#define BASEUI_BACKGROUND_IMAGE 0
#endif
#if BASEUI_BACKGROUND_IMAGE && !BASEUI_NATIVE_RGB565
#undef BASEUI_BACKGROUND_IMAGE
#define BASEUI_BACKGROUND_IMAGE 0
#endif
// Colour icons from graphics/images_high.h in place of the 1-bit set. On by default with BASEUI_NATIVE_RGB565; a variant
// sets 0 to keep native colour (splash, themes) with the 1-bit icons, which also saves ~43KB of flash.
#ifndef BASEUI_COLOR_ICONS
#define BASEUI_COLOR_ICONS 1
#endif
#if BASEUI_COLOR_ICONS && !BASEUI_NATIVE_RGB565
#undef BASEUI_COLOR_ICONS
#define BASEUI_COLOR_ICONS 0
#endif
// Full-colour emote bitmaps (graphics/emotes_color.cpp) in place of the 1-bit set in emotes.cpp. Emotes with
// no colour version stay 1-bit. Opt-in per variant; needs BASEUI_NATIVE_RGB565.
#ifndef BASEUI_COLOR_EMOTES
#define BASEUI_COLOR_EMOTES 0
#endif
#if BASEUI_COLOR_EMOTES && !BASEUI_NATIVE_RGB565
#undef BASEUI_COLOR_EMOTES
#define BASEUI_COLOR_EMOTES 0
#endif
// Lockscreen: the panel wakes onto the clock frame over a solid black canvas, fading in, and eats
// input until select is tapped and then held. Left locked it fades back out and the screen sleeps. Opt-in per variant.
#ifndef BASEUI_LOCKSCREEN
#define BASEUI_LOCKSCREEN 0
#endif
// Holding select (on the T-Deck, the trackball button) puts the panel to sleep, as a Cancel key would.
// Only where nothing else is holding the D-pad, so a game or the on-screen keyboard keeps its own long
// press. Opt-in per variant, and only worth it on a board whose select can actually report a hold.
#ifndef BASEUI_SELECT_LONG_SLEEPS
#define BASEUI_SELECT_LONG_SLEEPS 0
#endif
// Display > Brightness. On by default wherever the backlight can be stepped, except the T-Deck: its
// AW9364 backlight driver was found unreliable upstream, so that board opts back in per variant.
#ifndef BASEUI_HAS_BRIGHTNESS_CONTROL
#if defined(T_DECK)
#define BASEUI_HAS_BRIGHTNESS_CONTROL 0
#elif defined(PIN_PWM_BACKLIGHT) || defined(ST7789_CS) || defined(USE_OLED) || defined(USE_SSD1306) || defined(USE_SH1106) ||    \
    defined(USE_SH1107)
#define BASEUI_HAS_BRIGHTNESS_CONTROL 1
#else
#define BASEUI_HAS_BRIGHTNESS_CONTROL 0
#endif
#endif
// Keep the frame under an open menu, so each menu step restores only the bands the menu covered instead of redrawing
// the whole frame. One more frame buffer in PSRAM. Opt-in per variant; needs BASEUI_NATIVE_RGB565.
#ifndef BASEUI_MENU_BACKDROP
#define BASEUI_MENU_BACKDROP 0
#endif
#if BASEUI_MENU_BACKDROP && !BASEUI_NATIVE_RGB565
#undef BASEUI_MENU_BACKDROP
#define BASEUI_MENU_BACKDROP 0
#endif
// Extra height and side padding, in pixels, for the message screen's conversation tabs: a bigger target for a finger.
#ifndef BASEUI_MESSAGE_TAB_EXTRA_HEIGHT
#define BASEUI_MESSAGE_TAB_EXTRA_HEIGHT 0
#endif
#ifndef BASEUI_MESSAGE_TAB_PAD_X
#define BASEUI_MESSAGE_TAB_PAD_X 3
#endif
// How long the lockscreen stays up before it fades out and the screen sleeps again.
#ifndef BASEUI_LOCKSCREEN_TIMEOUT_MS
#define BASEUI_LOCKSCREEN_TIMEOUT_MS 5000
#endif
// Length of the backlight ramp at each end. Panels without brightness control jump instead.
#ifndef BASEUI_LOCKSCREEN_FADE_MS
#define BASEUI_LOCKSCREEN_FADE_MS 400
#endif
#ifndef HAS_WIRE
#define HAS_WIRE 0
#endif
#ifndef HAS_GPS
#define HAS_GPS 0
#endif
#ifndef HAS_BUTTON
#define HAS_BUTTON 0
#endif
#ifndef HAS_TRACKBALL
#define HAS_TRACKBALL 0
#endif
#ifndef HAS_TOUCHSCREEN
#define HAS_TOUCHSCREEN 0
#endif
// True if the device has hardware that can generate real directional (UP/DOWN/LEFT/RIGHT) input -
// a keyboard, a built-in rotary encoder, a touchscreen, or a trackball - as opposed to only
// BUTTON_PIN/ALT_BUTTON_PIN single/two-button navigation (e.g. T-Beam 1W). UIs that normally rely
// on holding a direction (e.g. the Map's pan/zoom) should offer a two-button-friendly alternative
// (a list of discrete options, navigable the same way every other menu already is) when this is 0.
#ifndef HAS_DIRECTIONAL_INPUT
#if defined(INPUTBROKER_MATRIX_TYPE) || defined(INPUTBROKER_SERIAL_TYPE) || defined(T_LORA_PAGER) ||                             \
    defined(INPUTDRIVER_ENCODER_TYPE) || HAS_TRACKBALL || HAS_TOUCHSCREEN
#define HAS_DIRECTIONAL_INPUT 1
#else
#define HAS_DIRECTIONAL_INPUT 0
#endif
#endif
#ifndef HAS_TELEMETRY
#define HAS_TELEMETRY 0
#endif
#ifndef HAS_SENSOR
#define HAS_SENSOR 0
#endif
#ifndef HAS_RADIO
#define HAS_RADIO 0
#endif
#ifndef HAS_CPU_SHUTDOWN
#define HAS_CPU_SHUTDOWN 0
#endif
#ifndef HAS_BLUETOOTH
#define HAS_BLUETOOTH 0
#endif
#ifndef USE_TFTDISPLAY
#define USE_TFTDISPLAY 0
#endif

// True when the touch panel is driven by LovyanGFX through TFTDisplay's LGFX class, which is what
// makes runtime touch calibration possible: LGFX can sample the raw controller readings at the four
// panel corners and rebuild its own mapping from them. The parameters live in
// uiconfig.calibration_data, the same field device-ui writes from its calibration screen, so a
// calibration performed in either UI carries over to the other.
//
// Ruled out here: boards whose panel is TFT_eSPI (RAK14014, the Heltec Mesh Nodes) or Arduino_GFX
// (Hackaday Communicator), M5Stack (no touch at all), and variants that bypass TFTDisplay's touch
// path with their own driver (VARIANT_TOUCHSCREEN, e.g. T-Watch Ultra and T-Beam). Portduino is
// included because its LGFX carries a real touch instance (or Touch_sdl for the desktop window).
#ifndef BASEUI_HAS_TOUCH_CALIBRATION
#if USE_TFTDISPLAY && (HAS_TOUCHSCREEN || defined(ARCH_PORTDUINO)) && !VARIANT_TOUCHSCREEN && !defined(USE_EINK) &&              \
    !defined(RAK14014) && !defined(HELTEC_MESH_NODE_T096) && !defined(HELTEC_MESH_NODE_T1) && !defined(HACKADAY_COMMUNICATOR) && \
    !defined(M5STACK)
#define BASEUI_HAS_TOUCH_CALIBRATION 1
#else
#define BASEUI_HAS_TOUCH_CALIBRATION 0
#endif
#endif

#ifndef HW_VENDOR
#error HW_VENDOR must be defined
#endif

#ifndef TB_DOWN
#define TB_DOWN 255
#endif
#ifndef TB_UP
#define TB_UP 255
#endif
#ifndef TB_LEFT
#define TB_LEFT 255
#endif
#ifndef TB_RIGHT
#define TB_RIGHT 255
#endif
#ifndef TB_PRESS
#define TB_PRESS 255
#endif

// Support multiple RGB LED configuration
#if defined(HAS_NCP5623) || defined(HAS_LP5562) || defined(RGBLED_RED) || defined(HAS_NEOPIXEL) || defined(UNPHONE)
#define HAS_RGB_LED
#endif

#ifndef LED_STATE_ON
#define LED_STATE_ON 1
#endif
#ifndef LED_STATE_OFF
#define LED_STATE_OFF (LED_STATE_ON ^ 1)
#endif

#ifndef ledOff
#define ledOff(pin) pinMode(pin, INPUT)
#endif

// default mapping of pins
#if defined(PIN_BUTTON2) && !defined(CANCEL_BUTTON_PIN)
#define ALT_BUTTON_PIN PIN_BUTTON2
#endif
#if defined ALT_BUTTON_PIN

#ifndef ALT_BUTTON_ACTIVE_LOW
#define ALT_BUTTON_ACTIVE_LOW true
#endif
#ifndef ALT_BUTTON_ACTIVE_PULLUP
#define ALT_BUTTON_ACTIVE_PULLUP true
#endif
#endif

// -----------------------------------------------------------------------------
// Global switches to turn off features for a minimized build
// -----------------------------------------------------------------------------

// #define MESHTASTIC_MINIMIZE_BUILD 1
#ifdef MESHTASTIC_MINIMIZE_BUILD
#define MESHTASTIC_EXCLUDE_MODULES 1
#define MESHTASTIC_EXCLUDE_WIFI 1
#define MESHTASTIC_EXCLUDE_BLUETOOTH 1
#define MESHTASTIC_EXCLUDE_GPS 1
#define MESHTASTIC_EXCLUDE_SCREEN 1
#define MESHTASTIC_EXCLUDE_MQTT 1
#define MESHTASTIC_EXCLUDE_POWERMON 1
#define MESHTASTIC_EXCLUDE_I2C 1
#define MESHTASTIC_EXCLUDE_PKI 1
#define MESHTASTIC_EXCLUDE_POWER_FSM 1
#define MESHTASTIC_EXCLUDE_TZ 1
#define MESHTASTIC_EXCLUDE_PKT_HISTORY_HASH 1
#endif

// Turn off all optional modules
#ifdef MESHTASTIC_EXCLUDE_MODULES
#define MESHTASTIC_EXCLUDE_AUDIO 1
#define MESHTASTIC_EXCLUDE_DETECTIONSENSOR 1
#define MESHTASTIC_EXCLUDE_ENVIRONMENTAL_SENSOR 1
#define MESHTASTIC_EXCLUDE_AIR_QUALITY_SENSOR 1
#define MESHTASTIC_EXCLUDE_HEALTH_TELEMETRY 1
#define MESHTASTIC_EXCLUDE_EXTERNALNOTIFICATION 1
#define MESHTASTIC_EXCLUDE_PAXCOUNTER 1
#define MESHTASTIC_EXCLUDE_POWER_TELEMETRY 1
#define MESHTASTIC_EXCLUDE_RANGETEST 1
#define MESHTASTIC_EXCLUDE_REMOTEHARDWARE 1
#define MESHTASTIC_EXCLUDE_STOREFORWARD 1
#define MESHTASTIC_EXCLUDE_TEXTMESSAGE 1
#define MESHTASTIC_EXCLUDE_TRAFFIC_MANAGEMENT 1
#define MESHTASTIC_EXCLUDE_ATAK 1
#define MESHTASTIC_EXCLUDE_CANNEDMESSAGES 1
#define MESHTASTIC_EXCLUDE_NEIGHBORINFO 1
#define MESHTASTIC_EXCLUDE_TRACEROUTE 1
#define MESHTASTIC_EXCLUDE_WAYPOINT 1
#define MESHTASTIC_EXCLUDE_INPUTBROKER 1
#define MESHTASTIC_EXCLUDE_SERIAL 1
#define MESHTASTIC_EXCLUDE_POWERSTRESS 1
#define MESHTASTIC_EXCLUDE_ADMIN 1
#endif

// Store & Forward is implemented only for ESP32 and Portduino
#if !defined(ARCH_ESP32) && !defined(ARCH_PORTDUINO) && !defined(MESHTASTIC_EXCLUDE_STOREFORWARD)
#define MESHTASTIC_EXCLUDE_STOREFORWARD 1
#endif

// Turn off wifi even if HW supports wifi (webserver relies on wifi and is also disabled)
#ifdef MESHTASTIC_EXCLUDE_WIFI
#define MESHTASTIC_EXCLUDE_WEBSERVER 1
#undef HAS_WIFI
#define HAS_WIFI 0
#endif

// Allow code that needs internet to just check HAS_NETWORKING rather than HAS_WIFI || HAS_ETHERNET
#define HAS_NETWORKING (HAS_WIFI || HAS_ETHERNET)

// // Turn off Bluetooth
#ifdef MESHTASTIC_EXCLUDE_BLUETOOTH
#undef HAS_BLUETOOTH
#define HAS_BLUETOOTH 0
#endif

// // Turn off GPS
#ifdef MESHTASTIC_EXCLUDE_GPS
#undef HAS_GPS
#define HAS_GPS 0
#undef MESHTASTIC_EXCLUDE_RANGETEST
#define MESHTASTIC_EXCLUDE_RANGETEST 1
#endif

// Turn off Screen
#ifdef MESHTASTIC_EXCLUDE_SCREEN
#undef HAS_SCREEN
#define HAS_SCREEN 0
#endif

// Motion sensors are I2C-only (no SPI drivers) and unsupported on STM32WL
#if MESHTASTIC_EXCLUDE_I2C || defined(ARCH_STM32WL)
#undef MESHTASTIC_EXCLUDE_ACCELEROMETER
#define MESHTASTIC_EXCLUDE_ACCELEROMETER 1
#undef MESHTASTIC_EXCLUDE_MAGNETOMETER
#define MESHTASTIC_EXCLUDE_MAGNETOMETER 1
#endif

// -----------------------------------------------------------------------------
// Motion sensor wake
// -----------------------------------------------------------------------------

/* The motion driver that owns this pin attaches the ISR. sleep.cpp reuses it as a
   light-sleep wake source and PowerFSM attributes the resulting GPIO wake to motion.
   Must stay below the exclusion cascade: MESHTASTIC_MINIMIZE_BUILD derives
   MESHTASTIC_EXCLUDE_I2C above, and no motion driver is built when it is set. */
#if !MESHTASTIC_EXCLUDE_I2C
#if defined(BMA4XX_INT) && defined(HAS_BMA423)
#define MOTION_WAKE_INT_PIN BMA4XX_INT
#define MOTION_WAKE_INT_ACTIVE_HIGH 1
#elif defined(BHI260AP_INT) && defined(HAS_BHI260AP)
#define MOTION_WAKE_INT_PIN BHI260AP_INT
#define MOTION_WAKE_INT_ACTIVE_HIGH 1
#elif defined(STK8XXX_INT) && defined(HAS_STK8XXX)
#define MOTION_WAKE_INT_PIN STK8XXX_INT
#define MOTION_WAKE_INT_ACTIVE_HIGH 1
#elif defined(ICM_20948_INT_PIN) && defined(HAS_ICM20948)
#define MOTION_WAKE_INT_PIN ICM_20948_INT_PIN
#define MOTION_WAKE_INT_ACTIVE_HIGH 0
#elif defined(QMA_6100P_INT_PIN) && defined(HAS_QMA6100P)
#define MOTION_WAKE_INT_PIN QMA_6100P_INT_PIN
#define MOTION_WAKE_INT_ACTIVE_HIGH 0
#endif
#endif

// Display mirroring to local clients (FromRadio.display_frame).
#if HAS_SCREEN && !(MESHTASTIC_EXCLUDE_SCREEN_MIRROR)
#define HAS_SCREEN_MIRROR 1
#else
#define HAS_SCREEN_MIRROR 0
#endif

// MUI streams RGB565 dirty rects and needs a device-ui carrying DisplayMirror, so it is opt-in.
#if HAS_SCREEN_MIRROR && HAS_TFT && defined(MESHTASTIC_MUI_MIRROR)
#define HAS_MUI_MIRROR 1
#else
#define HAS_MUI_MIRROR 0
#endif

// BaseUI's native RGB565 frame streamed as RGB565 rects. Opt-in per variant: the rect pool wants PSRAM.
#if HAS_SCREEN_MIRROR && BASEUI_NATIVE_RGB565 && BASEUI_NATIVE_MIRROR && !HAS_MUI_MIRROR
#define HAS_NATIVE_MIRROR 1
#else
#define HAS_NATIVE_MIRROR 0
#endif
#define HAS_RECT_MIRROR (HAS_MUI_MIRROR || HAS_NATIVE_MIRROR)

// BaseUI's font tier, derived from the panel type; meshtasticd sets it directly to render another device's UI.
#ifndef BASEUI_LARGE_FONTS
#if (BASEUI_EINK_LAYOUT || defined(HAS_SPI_TFT)) && !defined(DISPLAY_FORCE_SMALL_FONTS)
#define BASEUI_LARGE_FONTS 1
#else
#define BASEUI_LARGE_FONTS 0
#endif
#endif

// nRF52 draws its large font at 16pt to save flash; overridable for the same reason.
#ifndef BASEUI_LARGE_FONT_16PT
#if defined(ARCH_NRF52) && (!defined(MESHTASTIC_LARGE_FONT_24PT) || MESHTASTIC_LARGE_FONT_24PT == 0)
#define BASEUI_LARGE_FONT_16PT 1
#else
#define BASEUI_LARGE_FONT_16PT 0
#endif
#endif

#ifndef USE_ETHERNET_DEFAULT
#define USE_ETHERNET_DEFAULT 0
#endif

// -----------------------------------------------------------------------------
// MESHTASTIC_LOCKDOWN - runtime, client-toggleable hardening (nRF52 only)
//
// Lockdown/protect support is opt-in at build time. Builds that need it pass
// -DMESHTASTIC_ENABLE_LOCKDOWN=1. When enabled on nRF52 (CC310 hardware
// crypto), whether it is ACTIVE is decided entirely at runtime by
// EncryptedStorage::isLockdownActive()
// (== a passphrase has been provisioned, i.e. /prefs/.dek exists). A device
// that has never been provisioned - or that the operator disabled from the
// client app - behaves exactly like stock firmware: plaintext storage, no
// redaction, normal logging, normal display.
//
// The operator toggles lockdown from the client app:
//   off -> on : provision a passphrase (AdminMessage.lockdown_auth). The
//               firmware generates a DEK, encrypts the stored config, and
//               authorizes the connection.
//   on -> off : AdminMessage.lockdown_auth { disable=true } with the
//               passphrase - decrypts storage back to plaintext and removes
//               the DEK / token / monotonic-counter / backoff files, then
//               reboots into normal mode. APPROTECT is the one thing that
//               does NOT revert (see below).
//
// MESHTASTIC_LOCKDOWN here is an INTERNAL capability marker. It gates the UI
// bits (lock screen, pairing-PIN handling). Flash-constrained nRF52 variants
// that genuinely cannot afford the ~tens-of-KB of crypto + access-control code
// may also opt out with -DMESHTASTIC_EXCLUDE_LOCKDOWN=1.
//
//   MESHTASTIC_PHONEAPI_ACCESS_CONTROL - per-connection auth + redaction,
//                                        gated at runtime on isLockdownActive()
//   MESHTASTIC_ENCRYPTED_STORAGE       - AES-128-CTR + HMAC-SHA256 at-rest
//   MESHTASTIC_ENABLE_APPROTECT        - UICR APPROTECT capability. The actual
//                                        one-way burn happens at runtime, only
//                                        once provisioned, only on non-vulnerable
//                                        silicon, and is STICKY: disabling
//                                        lockdown does NOT (cannot) reverse it.
//
// DEBUG_MUTE is intentionally NOT coupled to lockdown - a capable-but-off
// device must log normally. Define DEBUG_MUTE separately for a silent build.
//
// -DMESHTASTIC_LOCKDOWN_DEBUG=1 keeps the irreversible APPROTECT burn disabled
// even when provisioned - for development so dev boards never lose SWD.
// -----------------------------------------------------------------------------
#if defined(ARCH_NRF52)
#ifndef MESHTASTIC_ENABLE_LOCKDOWN
#define MESHTASTIC_ENABLE_LOCKDOWN 0
#endif

#if !MESHTASTIC_ENABLE_LOCKDOWN
#undef MESHTASTIC_LOCKDOWN
#undef MESHTASTIC_PHONEAPI_ACCESS_CONTROL
#undef MESHTASTIC_ENCRYPTED_STORAGE
#undef MESHTASTIC_ENABLE_APPROTECT
#ifndef MESHTASTIC_EXCLUDE_LOCKDOWN
#define MESHTASTIC_EXCLUDE_LOCKDOWN 1
#endif
#endif

#if MESHTASTIC_ENABLE_LOCKDOWN && !defined(MESHTASTIC_EXCLUDE_LOCKDOWN)
#define MESHTASTIC_LOCKDOWN 1
#define MESHTASTIC_PHONEAPI_ACCESS_CONTROL 1
#define MESHTASTIC_ENCRYPTED_STORAGE 1
#ifndef MESHTASTIC_LOCKDOWN_DEBUG
#define MESHTASTIC_ENABLE_APPROTECT 1
#endif
#endif
#endif

#ifdef MESHTASTIC_LOCKDOWN

// Per-boot uptime cap on unlocked sessions. 0 = unlimited (token-only
// enforcement, the existing behavior). When non-zero, every passphrase
// unlock (and every token-auto-unlock that inherits the value) arms a
// timer; on expiry the device lockNow()s and reboots into locked state.
// Bounds the total exposure window to bootsRemaining * this value if an
// attacker has physical possession but not the passphrase.
//
// Override at build time. Suggested:
//   carry device:        3600  (1h sessions, periodic re-auth from phone)
//   tower / infra node:  0     (default - relies on token TTLs only)
//
// A future LockdownAuth.max_session_seconds proto field will let the
// client set this per-token; until that lands the build-time value is
// the only source.
#ifndef MESHTASTIC_LOCKDOWN_SESSION_DEFAULT_SECONDS
#define MESHTASTIC_LOCKDOWN_SESSION_DEFAULT_SECONDS 0
#endif

#endif // MESHTASTIC_LOCKDOWN

#include "DebugConfiguration.h"
#include "RF95Configuration.h"
