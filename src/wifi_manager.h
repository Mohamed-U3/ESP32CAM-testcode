/**
 * @file wifi_manager.h
 * @brief Wi-Fi connection management with a captive-portal access-point fallback.
 *
 * Start-up logic:
 *  1. Use the credentials saved from the Wi-Fi setup page (NVS). If there are
 *     none, use `include/secrets.h`.
 *  2. Try to join that network as a station.
 *  3. On failure, or with no credentials, start the access point
 *     config::kApSsid together with a **captive-portal DNS server** that answers
 *     every domain with the device's own IP. Phones and laptops then open the
 *     Wi-Fi setup page (`/wifi`) automatically when they join the access point.
 */
#pragma once

#include <Arduino.h>

/**
 * @brief Brings up and manages the network interface. All members are static.
 */
class WifiManager {
public:
    /**
     * @brief Connects as a station, or falls back to the captive-portal access point.
     *
     * Also starts mDNS, so the device is reachable at `http://esp32cam.local`.
     *
     * @return `true` if connected as a station, `false` if running as an access point.
     */
    static bool begin();

    /**
     * @brief Services the captive-portal DNS server and pending restarts.
     *
     * Call it often (every few tens of milliseconds) from the Arduino loop().
     */
    static void loop();

    /** @return The IP address the web UI is served on. */
    static IPAddress localIp();

    /** @return `true` while running as an access point (captive portal active). */
    static bool isAccessPoint() { return accessPoint_; }

    /** @return SSID of the network joined as a station, or an empty string in AP mode. */
    static String connectedSsid();

    /** @return SSID of the stored credentials (NVS first, then secrets.h), or an empty string. */
    static String configuredSsid();

    /**
     * @brief Stores new station credentials in NVS. They take effect after a restart.
     * @param ssid     Network name (1-32 bytes).
     * @param password Password (empty for open networks, otherwise 8-64 characters).
     * @return `true` if the values were valid and saved.
     */
    static bool saveCredentials(const char* ssid, const char* password);

    /**
     * @brief Erases the credentials saved in NVS (secrets.h, if present, applies again).
     * @return `true` on success.
     */
    static bool clearCredentials();

    /**
     * @brief Restarts the device after @p delayMs, giving the HTTP response time to be sent.
     * @param delayMs Delay before the restart, in milliseconds.
     */
    static void scheduleRestart(uint32_t delayMs);

    /**
     * @brief Returns the state of the asynchronous network scan, starting one if none exists.
     * @param restart Discard previous results and start a fresh scan.
     * @return Number of networks found (>= 0), or -1 while the scan is still running.
     *         Read results with `WiFi.SSID(i)`, `WiFi.RSSI(i)` and `WiFi.encryptionType(i)`.
     */
    static int scanNetworks(bool restart);

private:
    static bool connectStation(const String& ssid, const String& password);
    static void startAccessPoint();

    static bool accessPoint_;
    static bool restartPending_;
    static uint32_t restartAtMs_;
};
