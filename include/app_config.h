/**
 * @file app_config.h
 * @brief Compile-time configuration: pins, network, camera and defaults.
 *
 * Settings marked *runtime* here are only factory defaults. They can be
 * changed from the web UI and are kept in NVS (see SettingsStore).
 */
#pragma once

#include <cstdint>

// ---------------------------------------------------------------------------
// Firmware identity
// ---------------------------------------------------------------------------

/** Semantic version of the firmware. */
#ifndef APP_VERSION
#define APP_VERSION "1.1.0"
#endif

/** Short git revision, injected at build time by `scripts/build_info.py`. */
#ifndef APP_GIT_REV
#define APP_GIT_REV "unknown"
#endif

/**
 * @namespace config
 * @brief Compile-time constants of the application.
 */
namespace config {

// ---------------------------------------------------------------------------
// AI-Thinker ESP32-CAM pin map (OV2640)
// ---------------------------------------------------------------------------

/** @name Camera pins (AI-Thinker ESP32-CAM) */
///@{
constexpr int kPinPwdn = 32;   ///< Power-down (active HIGH).
constexpr int kPinReset = -1;  ///< Hardware reset (not connected).
constexpr int kPinXclk = 0;    ///< Master clock output to the sensor.
constexpr int kPinSiod = 26;   ///< SCCB (I2C) data.
constexpr int kPinSioc = 27;   ///< SCCB (I2C) clock.
constexpr int kPinD7 = 35;     ///< Pixel data bit 7.
constexpr int kPinD6 = 34;     ///< Pixel data bit 6.
constexpr int kPinD5 = 39;     ///< Pixel data bit 5.
constexpr int kPinD4 = 36;     ///< Pixel data bit 4.
constexpr int kPinD3 = 21;     ///< Pixel data bit 3.
constexpr int kPinD2 = 19;     ///< Pixel data bit 2.
constexpr int kPinD1 = 18;     ///< Pixel data bit 1.
constexpr int kPinD0 = 5;      ///< Pixel data bit 0.
constexpr int kPinVsync = 25;  ///< Vertical sync.
constexpr int kPinHref = 23;   ///< Horizontal reference.
constexpr int kPinPclk = 22;   ///< Pixel clock.
///@}

/** On-board red status LED (active LOW). */
constexpr int kPinStatusLed = 33;

/** On-board white flash LED (active HIGH, very bright). */
constexpr int kPinFlashLed = 4;

// ---------------------------------------------------------------------------
// Camera / pipeline
// ---------------------------------------------------------------------------

/** Camera master clock. 20 MHz is the stable value for the OV2640. */
constexpr uint32_t kXclkFreqHz = 20000000;

/** JPEG quality reported by the sensor (0-63, lower = better). */
constexpr int kJpegQuality = 12;

/** Target width of the detection grid; the JPEG is decoded at 1/2, 1/4 or 1/8 scale to reach it. */
constexpr uint16_t kDetectionGridTargetWidth = 80;

/** Maximum number of objects reported per frame. */
constexpr uint8_t kMaxObjects = 8;

/** Lower bound on the time per vision frame (caps the frame rate and frees CPU for Wi-Fi). */
constexpr uint32_t kMinFramePeriodMs = 50;

/** Stack size of the vision task (bytes). */
constexpr uint32_t kVisionTaskStack = 8192;

/** Priority of the vision task. */
constexpr uint32_t kVisionTaskPriority = 2;

/** Core the vision task is pinned to (Wi-Fi runs on core 0). */
constexpr int kVisionTaskCore = 1;

// ---------------------------------------------------------------------------
// Network
// ---------------------------------------------------------------------------

/** mDNS host name: the device answers at `http://<name>.local`. */
constexpr const char* kHostname = "esp32cam";

/** SSID of the fallback access point, used when station mode fails. */
constexpr const char* kApSsid = "ESP32-CAM-Detect";

/** Password of the fallback access point (8 or more characters). */
constexpr const char* kApPassword = "esp32cam";

/** Time allowed for the station connection before falling back to AP mode. */
constexpr uint32_t kWifiConnectTimeoutMs = 15000;

/** HTTP port of the UI and REST API. */
constexpr uint16_t kHttpPort = 80;

/** HTTP port of the MJPEG stream (separate server so streaming never blocks the API). */
constexpr uint16_t kStreamPort = 81;

}  // namespace config
