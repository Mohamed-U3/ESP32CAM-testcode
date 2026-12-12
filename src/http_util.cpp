/**
 * @file http_util.cpp
 * @brief Implementation of the http:: helpers.
 */
#include "http_util.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace http {

namespace {

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/** Decodes `application/x-www-form-urlencoded` text in place. */
void urlDecodeInPlace(char* text) {
    char* out = text;
    for (const char* in = text; *in != '\0'; ++in) {
        if (*in == '+') {
            *out++ = ' ';
        } else if (*in == '%' && hexValue(in[1]) >= 0 && hexValue(in[2]) >= 0) {
            *out++ = static_cast<char>(hexValue(in[1]) * 16 + hexValue(in[2]));
            in += 2;
        } else {
            *out++ = *in;
        }
    }
    *out = '\0';
}

}  // namespace

JsonBuffer::JsonBuffer(char* buf, size_t size) : buf_(buf), size_(size) {
    buf_[0] = '\0';
}

void JsonBuffer::append(const char* fmt, ...) {
    if (len_ + 1 >= size_) {
        overflow_ = true;
        return;
    }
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

void JsonBuffer::appendChar(char c) {
    if (len_ + 1 >= size_) {
        overflow_ = true;
        return;
    }
    buf_[len_++] = c;
    buf_[len_] = '\0';
}

void JsonBuffer::appendString(const char* text) {
    appendChar('"');
    for (const char* p = (text != nullptr) ? text : ""; *p != '\0'; ++p) {
        const auto c = static_cast<unsigned char>(*p);
        if (c == '"' || c == '\\') {
            appendChar('\\');
            appendChar(static_cast<char>(c));
        } else if (c < 0x20) {
            append("\\u%04x", c);
        } else {
            appendChar(static_cast<char>(c));
        }
    }
    appendChar('"');
}

esp_err_t sendJson(httpd_req_t* req, const JsonBuffer& json) {
    if (!json.ok()) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "response too large");
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, json.c_str(), static_cast<ssize_t>(json.length()));
}

esp_err_t sendRedirect(httpd_req_t* req, const char* location) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", location);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, nullptr, 0);
}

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

bool formFloat(const char* form, const char* key, float& out) {
    char value[24];
    if (httpd_query_key_value(form, key, value, sizeof(value)) != ESP_OK) return false;
    char* end = nullptr;
    const float v = std::strtof(value, &end);
    if (end == value) return false;
    out = v;
    return true;
}

bool formLong(const char* form, const char* key, long& out) {
    char value[16];
    if (httpd_query_key_value(form, key, value, sizeof(value)) != ESP_OK) return false;
    char* end = nullptr;
    const long v = std::strtol(value, &end, 10);
    if (end == value) return false;
    out = v;
    return true;
}

bool formString(const char* form, const char* key, char* out, size_t size) {
    // Encoded text is at most three times longer than the decoded value.
    char encoded[256];
    if (httpd_query_key_value(form, key, encoded, sizeof(encoded)) != ESP_OK) return false;
    urlDecodeInPlace(encoded);
    if (std::strlen(encoded) >= size) return false;
    std::strcpy(out, encoded);
    return true;
}

httpd_uri_t makeRoute(const char* uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t*),
                      void* ctx) {
    httpd_uri_t route = {};
    route.uri = uri;
    route.method = method;
    route.handler = handler;
    route.user_ctx = ctx;
    return route;
}

}  // namespace http
