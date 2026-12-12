/**
 * @file wifi_portal.cpp
 * @brief Implementation of WifiPortal.
 */
#include "wifi_portal.h"

#include <WiFi.h>
#include <esp_log.h>

#include <strings.h>
#include <cstdio>
#include <memory>

#include "app_config.h"
#include "generated/web_wifi_html_gz.h"
#include "http_util.h"
#include "wifi_manager.h"

namespace {

constexpr const char* kTag = "portal";
constexpr uint32_t kRestartDelayMs = 1500;
constexpr int kMaxScanResults = 30;

}  // namespace

bool WifiPortal::registerRoutes(httpd_handle_t server) {
    const httpd_uri_t routes[] = {
        http::makeRoute("/wifi", HTTP_GET, &WifiPortal::handlePage, nullptr),
        http::makeRoute("/api/wifi/status", HTTP_GET, &WifiPortal::handleStatus, nullptr),
        http::makeRoute("/api/wifi/scan", HTTP_GET, &WifiPortal::handleScanGet, nullptr),
        http::makeRoute("/api/wifi/scan", HTTP_POST, &WifiPortal::handleScanPost, nullptr),
        http::makeRoute("/api/wifi", HTTP_POST, &WifiPortal::handleSave, nullptr),
        http::makeRoute("/api/wifi/forget", HTTP_POST, &WifiPortal::handleForget, nullptr),
    };
    bool ok = true;
    for (const auto& route : routes) {
        ok &= httpd_register_uri_handler(server, &route) == ESP_OK;
    }
    ok &= httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, &WifiPortal::handleNotFound) ==
          ESP_OK;
    if (!ok) ESP_LOGE(kTag, "failed to register Wi-Fi portal routes");
    return ok;
}

esp_err_t WifiPortal::redirectToPortal(httpd_req_t* req) {
    char url[48];
    snprintf(url, sizeof(url), "http://%s/wifi", WiFi.softAPIP().toString().c_str());
    return http::sendRedirect(req, url);
}

bool WifiPortal::redirectForeignHost(httpd_req_t* req) {
    if (!WifiManager::isAccessPoint()) return false;
    char host[64];
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) return false;
    char* colon = strchr(host, ':');
    if (colon != nullptr) *colon = '\0';  // strip the port

    char mdnsName[40];
    snprintf(mdnsName, sizeof(mdnsName), "%s.local", config::kHostname);
    const String apIp = WiFi.softAPIP().toString();
    if (strcasecmp(host, apIp.c_str()) == 0 || strcasecmp(host, mdnsName) == 0 ||
        strcasecmp(host, config::kHostname) == 0) {
        return false;
    }
    redirectToPortal(req);
    return true;
}

esp_err_t WifiPortal::handleNotFound(httpd_req_t* req, httpd_err_code_t /*error*/) {
    if (WifiManager::isAccessPoint()) {
        // Connectivity checks (/generate_204, /hotspot-detect.html, /connecttest.txt, ...)
        // land here; redirecting them makes the OS show the setup page.
        return redirectToPortal(req);
    }
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
    return ESP_FAIL;
}

esp_err_t WifiPortal::handlePage(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, reinterpret_cast<const char*>(kWebWifiHtmlGz),
                           static_cast<ssize_t>(kWebWifiHtmlGzLength));
}

esp_err_t WifiPortal::handleStatus(httpd_req_t* req) {
    const bool ap = WifiManager::isAccessPoint();
    char buf[384];
    http::JsonBuffer json(buf, sizeof(buf));
    json.append("{\"mode\":\"%s\",\"connected\":%s,\"ssid\":", ap ? "ap" : "sta",
                (!ap && WiFi.isConnected()) ? "true" : "false");
    json.appendString(WifiManager::connectedSsid().c_str());
    json.append(",\"configuredSsid\":");
    json.appendString(WifiManager::configuredSsid().c_str());
    json.append(",\"ip\":\"%s\",\"rssi\":%d,\"apSsid\":", WifiManager::localIp().toString().c_str(),
                (!ap && WiFi.isConnected()) ? WiFi.RSSI() : 0);
    json.appendString(config::kApSsid);
    json.append(",\"hostname\":\"%s.local\"}", config::kHostname);
    return http::sendJson(req, json);
}

esp_err_t WifiPortal::sendScanResults(httpd_req_t* req, bool restart) {
    const int count = WifiManager::scanNetworks(restart);
    if (count < 0) {
        char buf[32];
        http::JsonBuffer json(buf, sizeof(buf));
        json.append("{\"scanning\":true}");
        return http::sendJson(req, json);
    }

    constexpr size_t kSize = 6144;
    std::unique_ptr<char[]> buf(new (std::nothrow) char[kSize]);
    if (!buf) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    http::JsonBuffer json(buf.get(), kSize);
    json.append("{\"scanning\":false,\"networks\":[");
    int written = 0;
    for (int i = 0; i < count && written < kMaxScanResults; ++i) {
        const String ssid = WiFi.SSID(i);
        if (ssid.length() == 0) continue;  // hidden network
        json.append("%s{\"ssid\":", written ? "," : "");
        json.appendString(ssid.c_str());
        json.append(",\"rssi\":%d,\"channel\":%d,\"secure\":%s}", WiFi.RSSI(i), WiFi.channel(i),
                    WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true");
        ++written;
    }
    json.append("]}");
    return http::sendJson(req, json);
}

esp_err_t WifiPortal::handleScanGet(httpd_req_t* req) {
    return sendScanResults(req, false);
}

esp_err_t WifiPortal::handleScanPost(httpd_req_t* req) {
    return sendScanResults(req, true);
}

esp_err_t WifiPortal::handleSave(httpd_req_t* req) {
    char body[512];
    char ssid[33];
    char password[65];
    if (http::readBody(req, body, sizeof(body)) < 0 ||
        !http::formString(body, "ssid", ssid, sizeof(ssid))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "expected ssid (1-32 bytes)");
    }
    if (!http::formString(body, "password", password, sizeof(password))) {
        password[0] = '\0';  // open network
    }
    if (!WifiManager::saveCredentials(ssid, password)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                   "invalid credentials: password must be empty or 8-64 chars");
    }
    ESP_LOGI(kTag, "saved credentials for \"%s\", restarting", ssid);
    WifiManager::scheduleRestart(kRestartDelayMs);

    char buf[128];
    http::JsonBuffer json(buf, sizeof(buf));
    json.append("{\"ok\":true,\"ssid\":");
    json.appendString(ssid);
    json.append(",\"restartMs\":%u}", static_cast<unsigned>(kRestartDelayMs));
    return http::sendJson(req, json);
}

esp_err_t WifiPortal::handleForget(httpd_req_t* req) {
    if (!WifiManager::clearCredentials()) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "could not erase");
    }
    WifiManager::scheduleRestart(kRestartDelayMs);
    char buf[48];
    http::JsonBuffer json(buf, sizeof(buf));
    json.append("{\"ok\":true,\"restartMs\":%u}", static_cast<unsigned>(kRestartDelayMs));
    return http::sendJson(req, json);
}
