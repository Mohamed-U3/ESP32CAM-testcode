/**
 * @file secrets.example.h
 * @brief Template for Wi-Fi credentials.
 *
 * Copy this file to `include/secrets.h` and fill in your network.
 * `secrets.h` is listed in `.gitignore`, so it is never committed.
 *
 * Without `secrets.h` the firmware still builds and starts its own access
 * point (see config::kApSsid).
 */
#pragma once

#define WIFI_SSID "your-wifi-ssid"          ///< Network name (2.4 GHz only).
#define WIFI_PASSWORD "your-wifi-password"  ///< Network password.
