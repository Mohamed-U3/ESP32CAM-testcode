/**
 * @file wifi_manager.cpp
 * @brief Implementation of WifiManager.
 */
#include "wifi_manager.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include <cstring>

#include "app_config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef WIFI_SSID
/// Empty when secrets.h is missing: the device starts in access-point mode.
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
/// Empty when secrets.h is missing.
#define WIFI_PASSWORD ""
#endif

bool WifiManager::accessPoint_ = false;

bool WifiManager::begin() {
    WiFi.persistent(false);
    WiFi.setHostname(config::kHostname);

    bool connected = false;
    if (std::strlen(WIFI_SSID) > 0) {
        WiFi.mode(WIFI_STA);
        WiFi.setSleep(false);  // lower latency for streaming
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
        Serial.printf("[wifi] connecting to \"%s\"", WIFI_SSID);
        const uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < config::kWifiConnectTimeoutMs) {
            delay(250);
            Serial.print('.');
        }
        Serial.println();
        connected = WiFi.status() == WL_CONNECTED;
    } else {
        Serial.println("[wifi] no credentials in include/secrets.h");
    }

    // Always false when secrets.h is absent (empty SSID), which is valid.
    // cppcheck-suppress knownConditionTrueFalse
    if (connected) {
        accessPoint_ = false;
        Serial.printf("[wifi] connected, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(),
                      WiFi.RSSI());
    } else {
        accessPoint_ = true;
        WiFi.disconnect(true);
        WiFi.mode(WIFI_AP);
        WiFi.softAP(config::kApSsid, config::kApPassword);
        Serial.printf("[wifi] access point \"%s\" (password \"%s\"), IP %s\n", config::kApSsid,
                      config::kApPassword, WiFi.softAPIP().toString().c_str());
    }

    if (MDNS.begin(config::kHostname)) {
        MDNS.addService("http", "tcp", config::kHttpPort);
        Serial.printf("[wifi] mDNS: http://%s.local\n", config::kHostname);
    }
    return connected;
}

IPAddress WifiManager::localIp() {
    return accessPoint_ ? WiFi.softAPIP() : WiFi.localIP();
}
