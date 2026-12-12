/**
 * @file http_server.h
 * @brief Web UI, REST API and MJPEG stream, built on ESP-IDF `esp_http_server`.
 *
 * | Port | Method | Path                   | Description                                 |
 * |------|--------|------------------------|---------------------------------------------|
 * | 80   | GET    | `/`                    | Web UI (gzipped single page)                |
 * | 80   | GET    | `/capture`             | Latest frame as a JPEG                      |
 * | 80   | GET    | `/api/status`          | Detections and distance reading (JSON)      |
 * | 80   | GET    | `/api/info`            | Firmware and system information (JSON)      |
 * | 80   | GET    | `/api/settings`        | Current settings (JSON)                     |
 * | 80   | POST   | `/api/settings`        | Update settings (form body `key=value&...`) |
 * | 80   | POST   | `/api/settings/reset`  | Restore factory settings                    |
 * | 80   | POST   | `/api/calibrate`       | Calibrate focal length (`distance=<m>`)     |
 * | 80   | POST   | `/api/background/reset`| Rebuild the background model                |
 * | 81   | GET    | `/stream`              | MJPEG stream                                |
 *
 * The Wi-Fi setup routes (`/wifi`, `/api/wifi/...`) are registered by WifiPortal.
 */
#pragma once

#include <esp_http_server.h>

#include "vision_pipeline.h"

/**
 * @brief Runs the two HTTP servers (API and stream).
 *
 * The stream has its own server because an MJPEG response never ends and
 * would otherwise block the single worker task of the API server.
 */
class HttpServer {
public:
    /** @param pipeline Pipeline whose results are served. Must outlive the server. */
    explicit HttpServer(VisionPipeline& pipeline) : pipeline_(pipeline) {}

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    /**
     * @brief Starts both servers and registers all routes.
     * @return `true` if both servers started.
     */
    bool begin();

private:
    static esp_err_t handleIndex(httpd_req_t* req);
    static esp_err_t handleCapture(httpd_req_t* req);
    static esp_err_t handleStatus(httpd_req_t* req);
    static esp_err_t handleInfo(httpd_req_t* req);
    static esp_err_t handleGetSettings(httpd_req_t* req);
    static esp_err_t handlePostSettings(httpd_req_t* req);
    static esp_err_t handleResetSettings(httpd_req_t* req);
    static esp_err_t handleCalibrate(httpd_req_t* req);
    static esp_err_t handleResetBackground(httpd_req_t* req);
    static esp_err_t handleStream(httpd_req_t* req);

    static HttpServer& self(httpd_req_t* req) { return *static_cast<HttpServer*>(req->user_ctx); }
    esp_err_t sendSettings(httpd_req_t* req);

    VisionPipeline& pipeline_;
    httpd_handle_t api_ = nullptr;
    httpd_handle_t stream_ = nullptr;
};
