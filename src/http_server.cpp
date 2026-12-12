/**
 * @file http_server.cpp
 * @brief Implementation of HttpServer.
 */
#include "http_server.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_log.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "app_config.h"
#include "camera_driver.h"
#include "generated/web_index_html_gz.h"
#include "settings_store.h"

namespace {

constexpr const char* kTag = "http";
constexpr const char* kStreamBoundary = "frame";

/**
 * @brief Minimal append-only JSON builder on a fixed buffer.
 *
 * Avoids heap allocation and an extra library for a handful of small documents.
 * Output that does not fit is truncated, and ok() then returns false.
 */
class JsonBuffer {
public:
    JsonBuffer(char* buf, size_t size) : buf_(buf), size_(size) { buf_[0] = '\0'; }

    /** printf-style append. */
    void append(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        if (len_ >= size_) return;
        va_list args;
        va_start(args, fmt);
        const int n = vsnprintf(buf_ + len_, size_ - len_, fmt, args);
        va_end(args);
        if (n < 0) {
            overflow_ = true;
            return;
        }
        len_ += static_cast<size_t>(n);
        if (len_ >= size_) {
            len_ = size_ - 1;
            overflow_ = true;
        }
    }

    const char* c_str() const { return buf_; }
    size_t length() const { return len_; }
    bool ok() const { return !overflow_; }

private:
    char* buf_;
    size_t size_;
    size_t len_ = 0;
    bool overflow_ = false;
};

esp_err_t sendJson(httpd_req_t* req, const JsonBuffer& json) {
    if (!json.ok()) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "response too large");
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, json.c_str(), static_cast<ssize_t>(json.length()));
}

esp_err_t sendError(httpd_req_t* req, httpd_err_code_t code, const char* message) {
    return httpd_resp_send_err(req, code, message);
}

/**
 * @brief Reads a small request body into @p buf (NUL-terminated).
 * @return Number of bytes read, or -1 on error or if the body is too large.
 */
int readBody(httpd_req_t* req, char* buf, size_t size) {
    if (req->content_len >= size) return -1;
    size_t received = 0;
    while (received < req->content_len) {
        const int r = httpd_req_recv(req, buf + received, req->content_len - received);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) return -1;
        received += static_cast<size_t>(r);
    }
    buf[received] = '\0';
    return static_cast<int>(received);
}

/** Looks up @p key in a `k=v&k2=v2` string and parses it as a float. */
bool formFloat(const char* form, const char* key, float& out) {
    char value[24];
    if (httpd_query_key_value(form, key, value, sizeof(value)) != ESP_OK) return false;
    char* end = nullptr;
    const float v = std::strtof(value, &end);
    if (end == value) return false;
    out = v;
    return true;
}

/** Looks up @p key in a form string and parses it as an integer. */
bool formLong(const char* form, const char* key, long& out) {
    char value[16];
    if (httpd_query_key_value(form, key, value, sizeof(value)) != ESP_OK) return false;
    char* end = nullptr;
    const long v = std::strtol(value, &end, 10);
    if (end == value) return false;
    out = v;
    return true;
}

/** Applies every recognised field of a form body to @p s. */
bool applyForm(const char* form, AppSettings& s) {
    bool changed = false;
    long l = 0;
    float f = 0.0f;
    if (formLong(form, "diff", l)) {
        s.detector.diffThreshold = static_cast<uint8_t>(constrain(l, 0L, 255L));
        changed = true;
    }
    if (formLong(form, "bgShift", l)) {
        s.detector.backgroundLearnShift = static_cast<uint8_t>(constrain(l, 0L, 15L));
        changed = true;
    }
    if (formLong(form, "minPix", l)) {
        s.detector.minBlobPixels = static_cast<uint16_t>(constrain(l, 0L, 65535L));
        changed = true;
    }
    if (formFloat(form, "focal", f)) {
        s.distance.focalLengthPx = f;
        changed = true;
    }
    if (formFloat(form, "objW", f)) {
        s.distance.objectWidthM = f;
        changed = true;
    }
    if (formFloat(form, "near", f)) {
        s.distance.nearThresholdM = f;
        changed = true;
    }
    if (formFloat(form, "far", f)) {
        s.distance.farThresholdM = f;
        changed = true;
    }
    if (formFloat(form, "hyst", f)) {
        s.distance.hysteresisM = f;
        changed = true;
    }
    if (formFloat(form, "alpha", f)) {
        s.distance.smoothingAlpha = f;
        changed = true;
    }
    if (formLong(form, "alertLed", l)) {
        s.alertLed = l != 0;
        changed = true;
    }
    return changed;
}

/** Builds a fully zero-initialised route (avoids missing-field warnings across IDF versions). */
httpd_uri_t makeRoute(const char* uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t*),
                      void* ctx) {
    httpd_uri_t route = {};
    route.uri = uri;
    route.method = method;
    route.handler = handler;
    route.user_ctx = ctx;
    return route;
}

}  // namespace

bool HttpServer::begin() {
    httpd_config_t apiCfg = HTTPD_DEFAULT_CONFIG();
    apiCfg.server_port = config::kHttpPort;
    apiCfg.ctrl_port = 32768;
    apiCfg.max_uri_handlers = 12;
    apiCfg.stack_size = 8192;
    apiCfg.lru_purge_enable = true;

    if (httpd_start(&api_, &apiCfg) != ESP_OK) {
        ESP_LOGE(kTag, "failed to start API server");
        return false;
    }

    const httpd_uri_t routes[] = {
        makeRoute("/", HTTP_GET, &HttpServer::handleIndex, this),
        makeRoute("/capture", HTTP_GET, &HttpServer::handleCapture, this),
        makeRoute("/api/status", HTTP_GET, &HttpServer::handleStatus, this),
        makeRoute("/api/info", HTTP_GET, &HttpServer::handleInfo, this),
        makeRoute("/api/settings", HTTP_GET, &HttpServer::handleGetSettings, this),
        makeRoute("/api/settings", HTTP_POST, &HttpServer::handlePostSettings, this),
        makeRoute("/api/settings/reset", HTTP_POST, &HttpServer::handleResetSettings, this),
        makeRoute("/api/calibrate", HTTP_POST, &HttpServer::handleCalibrate, this),
        makeRoute("/api/background/reset", HTTP_POST, &HttpServer::handleResetBackground, this),
    };
    for (const auto& route : routes) {
        httpd_register_uri_handler(api_, &route);
    }

    httpd_config_t streamCfg = HTTPD_DEFAULT_CONFIG();
    streamCfg.server_port = config::kStreamPort;
    streamCfg.ctrl_port = 32769;
    streamCfg.max_open_sockets = 3;
    streamCfg.lru_purge_enable = true;
    if (httpd_start(&stream_, &streamCfg) != ESP_OK) {
        ESP_LOGE(kTag, "failed to start stream server");
        return false;
    }
    const httpd_uri_t streamRoute = makeRoute("/stream", HTTP_GET, &HttpServer::handleStream, this);
    httpd_register_uri_handler(stream_, &streamRoute);
    return true;
}

esp_err_t HttpServer::handleIndex(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, reinterpret_cast<const char*>(kWebIndexHtmlGz),
                           static_cast<ssize_t>(kWebIndexHtmlGzLength));
}

esp_err_t HttpServer::handleCapture(httpd_req_t* req) {
    std::vector<uint8_t> jpeg;
    uint32_t frameId = 0;
    if (!self(req).pipeline_.copyLatestJpeg(jpeg, frameId)) {
        return sendError(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no frame available yet");
    }
    char idText[12];
    snprintf(idText, sizeof(idText), "%u", static_cast<unsigned>(frameId));
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame-Id", idText);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Expose-Headers", "X-Frame-Id");
    return httpd_resp_send(req, reinterpret_cast<const char*>(jpeg.data()),
                           static_cast<ssize_t>(jpeg.size()));
}

esp_err_t HttpServer::handleStatus(httpd_req_t* req) {
    const PipelineSnapshot s = self(req).pipeline_.snapshot();
    char buf[1536];
    JsonBuffer json(buf, sizeof(buf));
    json.append(
        "{\"frame\":%u,\"timestamp\":%u,\"fps\":%.2f,\"processingUs\":%u,"
        "\"frameWidth\":%u,\"frameHeight\":%u,\"gridWidth\":%u,\"gridHeight\":%u,"
        "\"foreground\":%.4f,\"objects\":[",
        static_cast<unsigned>(s.frameId), static_cast<unsigned>(s.timestampMs), s.fps,
        static_cast<unsigned>(s.processingUs), s.frameWidth, s.frameHeight, s.gridWidth,
        s.gridHeight, s.foregroundRatio);
    for (uint8_t i = 0; i < s.objectCount; ++i) {
        const vision::BoundingBox& b = s.objects[i];
        json.append("%s{\"x\":%u,\"y\":%u,\"w\":%u,\"h\":%u,\"pixels\":%u}", i ? "," : "", b.x, b.y,
                    b.width, b.height, static_cast<unsigned>(b.pixelCount));
    }
    const vision::DistanceReading& p = s.primary;
    json.append(
        "],\"primary\":{\"valid\":%s,\"distance\":%.3f,\"raw\":%.3f,\"velocity\":%.3f,"
        "\"proximity\":\"%s\",\"trend\":\"%s\"}}",
        p.valid ? "true" : "false", p.distanceM, p.rawDistanceM, p.velocityMps,
        vision::toString(p.proximity), vision::toString(p.trend));
    return sendJson(req, json);
}

esp_err_t HttpServer::handleInfo(httpd_req_t* req) {
    char buf[512];
    JsonBuffer json(buf, sizeof(buf));
    json.append(
        "{\"version\":\"%s\",\"gitRev\":\"%s\",\"uptimeMs\":%lu,\"freeHeap\":%u,"
        "\"freePsram\":%u,\"rssi\":%d,\"ip\":\"%s\",\"frameWidth\":%u,\"frameHeight\":%u,"
        "\"streamPort\":%u}",
        APP_VERSION, APP_GIT_REV, static_cast<unsigned long>(millis()),
        static_cast<unsigned>(ESP.getFreeHeap()), static_cast<unsigned>(ESP.getFreePsram()),
        WiFi.isConnected() ? WiFi.RSSI() : 0,
        (WiFi.getMode() == WIFI_AP ? WiFi.softAPIP() : WiFi.localIP()).toString().c_str(),
        CameraDriver::frameWidth(), CameraDriver::frameHeight(), config::kStreamPort);
    return sendJson(req, json);
}

esp_err_t HttpServer::sendSettings(httpd_req_t* req) {
    const AppSettings s = pipeline_.settings();
    char buf[512];
    JsonBuffer json(buf, sizeof(buf));
    json.append(
        "{\"diff\":%u,\"bgShift\":%u,\"minPix\":%u,\"focal\":%.2f,\"objW\":%.3f,"
        "\"near\":%.3f,\"far\":%.3f,\"hyst\":%.3f,\"alpha\":%.3f,\"alertLed\":%s}",
        s.detector.diffThreshold, s.detector.backgroundLearnShift, s.detector.minBlobPixels,
        s.distance.focalLengthPx, s.distance.objectWidthM, s.distance.nearThresholdM,
        s.distance.farThresholdM, s.distance.hysteresisM, s.distance.smoothingAlpha,
        s.alertLed ? "true" : "false");
    return sendJson(req, json);
}

esp_err_t HttpServer::handleGetSettings(httpd_req_t* req) {
    return self(req).sendSettings(req);
}

esp_err_t HttpServer::handlePostSettings(httpd_req_t* req) {
    char body[512];
    if (readBody(req, body, sizeof(body)) < 0) {
        return sendError(req, HTTPD_400_BAD_REQUEST, "invalid body");
    }
    HttpServer& server = self(req);
    AppSettings s = server.pipeline_.settings();
    if (!applyForm(body, s)) {
        return sendError(req, HTTPD_400_BAD_REQUEST, "no recognised settings");
    }
    s.sanitize();
    server.pipeline_.applySettings(s);
    if (!SettingsStore::save(s)) {
        ESP_LOGW(kTag, "settings applied but could not be saved");
    }
    return server.sendSettings(req);
}

esp_err_t HttpServer::handleResetSettings(httpd_req_t* req) {
    HttpServer& server = self(req);
    SettingsStore::clear();
    AppSettings defaults;
    defaults.sanitize();
    server.pipeline_.applySettings(defaults);
    server.pipeline_.requestBackgroundReset();
    return server.sendSettings(req);
}

esp_err_t HttpServer::handleCalibrate(httpd_req_t* req) {
    char body[64];
    float distance = 0.0f;
    if (readBody(req, body, sizeof(body)) < 0 || !formFloat(body, "distance", distance)) {
        return sendError(req, HTTPD_400_BAD_REQUEST, "expected distance=<metres>");
    }
    HttpServer& server = self(req);
    float focal = 0.0f;
    if (!server.pipeline_.calibrate(distance, focal)) {
        return sendError(req, HTTPD_400_BAD_REQUEST,
                         "no object detected; move the reference object into view and retry");
    }
    SettingsStore::save(server.pipeline_.settings());
    char buf[64];
    JsonBuffer json(buf, sizeof(buf));
    json.append("{\"focal\":%.2f}", focal);
    return sendJson(req, json);
}

esp_err_t HttpServer::handleResetBackground(httpd_req_t* req) {
    self(req).pipeline_.requestBackgroundReset();
    char buf[16];
    JsonBuffer json(buf, sizeof(buf));
    json.append("{\"ok\":true}");
    return sendJson(req, json);
}

esp_err_t HttpServer::handleStream(httpd_req_t* req) {
    char contentType[64];
    snprintf(contentType, sizeof(contentType), "multipart/x-mixed-replace;boundary=%s",
             kStreamBoundary);
    httpd_resp_set_type(req, contentType);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    VisionPipeline& pipeline = self(req).pipeline_;
    std::vector<uint8_t> jpeg;
    uint32_t frameId = 0;
    char header[128];

    for (;;) {
        if (!pipeline.copyLatestJpeg(jpeg, frameId)) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        const int headerLen = snprintf(header, sizeof(header),
                                       "\r\n--%s\r\nContent-Type: image/jpeg\r\n"
                                       "Content-Length: %u\r\n\r\n",
                                       kStreamBoundary, static_cast<unsigned>(jpeg.size()));
        if (httpd_resp_send_chunk(req, header, headerLen) != ESP_OK ||
            httpd_resp_send_chunk(req, reinterpret_cast<const char*>(jpeg.data()),
                                  static_cast<ssize_t>(jpeg.size())) != ESP_OK) {
            break;  // client disconnected
        }
    }
    return ESP_OK;
}
