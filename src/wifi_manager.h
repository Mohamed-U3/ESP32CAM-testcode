/**
 * @file wifi_manager.h
 * @brief Wi-Fi connection: station mode with automatic access-point fallback.
 */
#pragma once

#include <Arduino.h>

/**
 * @brief Brings up the network interface.
 */
class WifiManager {
public:
    /**
     * @brief Connects to the network in `secrets.h`, or starts an access point.
     *
     * Also starts mDNS, so the device is reachable at `http://esp32cam.local`.
     *
     * @return `true` if connected as a station, `false` if running as an access point.
     */
    static bool begin();

    /** @return The IP address the web UI is served on. */
    static IPAddress localIp();

    /** @return `true` while running as an access point. */
    static bool isAccessPoint() { return accessPoint_; }

private:
    static bool accessPoint_;
};
