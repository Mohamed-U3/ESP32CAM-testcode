/**
 * @file wifi_portal.h
 * @brief Wi-Fi setup page, its REST API, and captive-portal redirects.
 *
 * | Method | Path               | Description                                      |
 * |--------|--------------------|--------------------------------------------------|
 * | GET    | `/wifi`            | Wi-Fi setup page                                 |
 * | GET    | `/api/wifi/status` | Mode, connected or configured SSID, IP (JSON)    |
 * | GET    | `/api/wifi/scan`   | Scan results, or `{"scanning":true}` (JSON)      |
 * | POST   | `/api/wifi/scan`   | Start a fresh scan                               |
 * | POST   | `/api/wifi`        | Save `ssid` and `password`, then restart         |
 * | POST   | `/api/wifi/forget` | Erase saved credentials, then restart            |
 *
 * In access-point mode every unknown URL, and every request for a foreign host
 * name, is redirected to `/wifi`. This includes the connectivity checks of
 * Android, iOS/macOS, Windows and Firefox, which makes the OS open the setup
 * page as soon as a device joins the access point.
 */
#pragma once

#include <esp_http_server.h>

/**
 * @brief Registers the Wi-Fi setup routes on an existing HTTP server. All members are static.
 */
class WifiPortal {
public:
    /**
     * @brief Registers the routes and the captive-portal 404 handler.
     * @param server Running `esp_http_server` instance (port 80).
     * @return `true` if every route was registered.
     */
    static bool registerRoutes(httpd_handle_t server);

    /**
     * @brief In AP mode, redirects requests addressed to a foreign host to the setup page.
     *
     * Call this at the start of handlers that a captive-portal check could reach
     * (such as `/`). Requests for the device's own IP or mDNS name pass through.
     *
     * @param req Incoming request.
     * @return `true` if a redirect was sent and the handler should return.
     */
    static bool redirectForeignHost(httpd_req_t* req);

private:
    static esp_err_t handlePage(httpd_req_t* req);
    static esp_err_t handleStatus(httpd_req_t* req);
    static esp_err_t handleScanGet(httpd_req_t* req);
    static esp_err_t handleScanPost(httpd_req_t* req);
    static esp_err_t handleSave(httpd_req_t* req);
    static esp_err_t handleForget(httpd_req_t* req);
    static esp_err_t handleNotFound(httpd_req_t* req, httpd_err_code_t error);
    static esp_err_t sendScanResults(httpd_req_t* req, bool restart);
    static esp_err_t redirectToPortal(httpd_req_t* req);
};
