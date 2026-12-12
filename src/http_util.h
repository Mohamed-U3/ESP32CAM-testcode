/**
 * @file http_util.h
 * @brief Small helpers shared by the HTTP route modules (JSON, forms, redirects).
 */
#pragma once

#include <esp_http_server.h>

#include <cstddef>

/**
 * @namespace http
 * @brief Helpers for `esp_http_server` handlers.
 */
namespace http {

/**
 * @brief Minimal append-only JSON builder on a caller-provided buffer.
 *
 * Avoids heap allocation and an extra library for a handful of small documents.
 * Output that does not fit is truncated, and ok() then returns false.
 */
class JsonBuffer {
public:
    /**
     * @param buf  Destination buffer.
     * @param size Capacity of @p buf in bytes (must be > 0).
     */
    JsonBuffer(char* buf, size_t size);

    /**
     * @brief printf-style append.
     * @param fmt Format string, followed by its arguments.
     */
    void append(const char* fmt, ...) __attribute__((format(printf, 2, 3)));

    /**
     * @brief Appends @p text as a quoted JSON string, escaping `"`, `\` and control characters.
     * @param text NUL-terminated UTF-8 text (`nullptr` is written as an empty string).
     */
    void appendString(const char* text);

    /** @return The NUL-terminated document. */
    const char* c_str() const { return buf_; }

    /** @return Length of the document in bytes. */
    size_t length() const { return len_; }

    /** @return `false` if the output was truncated. */
    bool ok() const { return !overflow_; }

private:
    void appendChar(char c);

    char* buf_;
    size_t size_;
    size_t len_ = 0;
    bool overflow_ = false;
};

/**
 * @brief Sends @p json as `application/json` (500 if it was truncated).
 * @param req  Request to answer.
 * @param json Document to send.
 * @return Result of the send.
 */
esp_err_t sendJson(httpd_req_t* req, const JsonBuffer& json);

/**
 * @brief Sends a `302 Found` redirect.
 * @param req      Request to answer.
 * @param location Absolute or relative target URL.
 * @return Result of the send.
 */
esp_err_t sendRedirect(httpd_req_t* req, const char* location);

/**
 * @brief Reads a small request body into @p buf (NUL-terminated).
 * @param req  Request to read from.
 * @param buf  Destination buffer.
 * @param size Capacity of @p buf.
 * @return Number of bytes read, or -1 on error or if the body does not fit.
 */
int readBody(httpd_req_t* req, char* buf, size_t size);

/**
 * @brief Looks up @p key in a `k=v&k2=v2` string and parses it as a float.
 * @param form Form-encoded string.
 * @param key  Field name.
 * @param[out] out Parsed value.
 * @return `true` if the field exists and is a number.
 */
bool formFloat(const char* form, const char* key, float& out);

/**
 * @brief Looks up @p key in a form string and parses it as an integer.
 * @param form Form-encoded string.
 * @param key  Field name.
 * @param[out] out Parsed value.
 * @return `true` if the field exists and is a number.
 */
bool formLong(const char* form, const char* key, long& out);

/**
 * @brief Looks up @p key in a form string and URL-decodes its value (`%XX`, `+`).
 * @param form Form-encoded string.
 * @param key  Field name.
 * @param[out] out  Destination buffer for the decoded, NUL-terminated value.
 * @param size Capacity of @p out.
 * @return `true` if the field exists and its decoded value fits.
 */
bool formString(const char* form, const char* key, char* out, size_t size);

/**
 * @brief Builds a fully zero-initialised route (avoids missing-field warnings across IDF versions).
 * @param uri     Path to match.
 * @param method  HTTP method.
 * @param handler Handler function.
 * @param ctx     Value exposed as `req->user_ctx`.
 * @return The route descriptor.
 */
httpd_uri_t makeRoute(const char* uri, httpd_method_t method, esp_err_t (*handler)(httpd_req_t*),
                      void* ctx);

}  // namespace http
