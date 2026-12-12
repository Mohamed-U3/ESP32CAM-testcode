/**
 * @file wifi_manager.cpp
 * @brief Implementation of WifiManager.
 */
#include "wifi_manager.h"

#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>

#include <cstring>

#include "app_config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef WIFI_SSID
/// Empty when secrets.h is missing: credentials come from the setup page.
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
/// Empty when secrets.h is missing.
#define WIFI_PASSWORD ""
#endif

namespace {

constexpr const char* kPrefsNamespace = "wifi";
constexpr uint16_t kDnsPort = 53;

DNSServer gDns;

/** Reads the credentials saved from the setup page. */
bool loadSavedCredentials(String& ssid, String& password) {
    Preferences prefs;
    if (!prefs.begin(kPrefsNamespace, /*readOnly=*/true)) return false;
    ssid = prefs.getString("ssid", "");
    password = prefs.getString("pass", "");
    prefs.end();
    return ssid.length() > 0;
}

}  // namespace

bool WifiManager::accessPoint_ = false;
bool WifiManager::restartPending_ = false;
uint32_t WifiManager::restartAtMs_ = 0;

bool WifiManager::begin() {
    WiFi.persistent(false);  // credentials are kept in our own NVS namespace
    WiFi.setHostname(config::kHostname);

    String ssid;
    String password;
    bool connected = false;
    if (loadSavedCredentials(ssid, password)) {
        Serial.println("[wifi] using credentials saved from the setup page");
        connected = connectStation(ssid, password);
    } else if (std::strlen(WIFI_SSID) > 0) {
        Serial.println("[wifi] using credentials from include/secrets.h");
        connected = connectStation(WIFI_SSID, WIFI_PASSWORD);
    } else {
        Serial.println("[wifi] no credentials configured");
    }

    if (connected) {
        accessPoint_ = false;
        Serial.printf("[wifi] connected to \"%s\", IP %s, RSSI %d dBm\n", WiFi.SSID().c_str(),
                      WiFi.localIP().toString().c_str(), WiFi.RSSI());
    } else {
        startAccessPoint();
    }

    if (MDNS.begin(config::kHostname)) {
        MDNS.addService("http", "tcp", config::kHttpPort);
        Serial.printf("[wifi] mDNS: http://%s.local\n", config::kHostname);
    }
    return connected;
}

bool WifiManager::connectStation(const String& ssid, const String& password) {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);  // lower latency for streaming
    WiFi.begin(ssid.c_str(), password.c_str());
    Serial.printf("[wifi] connecting to \"%s\"", ssid.c_str());
    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < config::kWifiConnectTimeoutMs) {
        delay(250);
        Serial.print('.');
    }
    Serial.println();
    return WiFi.status() == WL_CONNECTED;
}

void WifiManager::startAccessPoint() {
    accessPoint_ = true;
    WiFi.disconnect(true);
    // AP + STA: the station interface is needed to scan for networks from the portal.
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(config::kApSsid, config::kApPassword);
    delay(100);  // let the AP interface get its IP before starting DNS

    // Captive portal: answer every DNS query with our own IP, so the OS's
    // connectivity check hits this device and the setup page pops up.
    gDns.setErrorReplyCode(DNSReplyCode::NoError);
    gDns.start(kDnsPort, "*", WiFi.softAPIP());

    Serial.printf("[wifi] access point \"%s\" (password \"%s\")\n", config::kApSsid,
                  config::kApPassword);
    Serial.printf("[wifi] captive portal: http://%s/wifi\n", WiFi.softAPIP().toString().c_str());
}

void WifiManager::loop() {
    if (accessPoint_) gDns.processNextRequest();
    if (restartPending_ && static_cast<int32_t>(millis() - restartAtMs_) >= 0) {
        Serial.println("[wifi] restarting to apply network settings");
        Serial.flush();
        ESP.restart();
    }
}

IPAddress WifiManager::localIp() {
    return accessPoint_ ? WiFi.softAPIP() : WiFi.localIP();
}

String WifiManager::connectedSsid() {
    return (!accessPoint_ && WiFi.isConnected()) ? WiFi.SSID() : String();
}

String WifiManager::configuredSsid() {
    String ssid;
    String password;
    if (loadSavedCredentials(ssid, password)) return ssid;
    return String(WIFI_SSID);
}

bool WifiManager::saveCredentials(const char* ssid, const char* password) {
    const size_t ssidLen = std::strlen(ssid);
    const size_t passLen = std::strlen(password);
    if (ssidLen == 0 || ssidLen > 32) return false;
    if (passLen != 0 && (passLen < 8 || passLen > 64)) return false;

    Preferences prefs;
    if (!prefs.begin(kPrefsNamespace, /*readOnly=*/false)) return false;
    const bool ok =
        prefs.putString("ssid", ssid) == ssidLen && prefs.putString("pass", password) == passLen;
    prefs.end();
    return ok;
}

bool WifiManager::clearCredentials() {
    Preferences prefs;
    if (!prefs.begin(kPrefsNamespace, /*readOnly=*/false)) return false;
    const bool ok = prefs.clear();
    prefs.end();
    return ok;
}

void WifiManager::scheduleRestart(uint32_t delayMs) {
    restartAtMs_ = millis() + delayMs;
    restartPending_ = true;
}

int WifiManager::scanNetworks(bool restart) {
    int state = WiFi.scanComplete();  // -2: no scan, -1: running, >= 0: results
    if (restart && state >= 0) {
        WiFi.scanDelete();
        state = WIFI_SCAN_FAILED;
    }
    if (state == WIFI_SCAN_FAILED) {
        WiFi.scanNetworks(/*async=*/true, /*show_hidden=*/false);
        return WIFI_SCAN_RUNNING;
    }
    return state;
}
