/**
 * @file vision_pipeline.cpp
 * @brief Implementation of VisionPipeline.
 */
#include "vision_pipeline.h"

#include <Arduino.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <esp_jpg_decode.h>
#include <esp_log.h>

#include <cstring>

#include "camera_driver.h"

namespace {

constexpr const char* kTag = "vision";

/** State passed through the esp_jpg_decode() callbacks. */
struct DecodeContext {
    const uint8_t* source;
    size_t length;
    uint8_t* gray;
    uint16_t width;
    uint16_t height;
};

// The signature is fixed by esp_jpg_decode().
// cppcheck-suppress constParameterCallback
size_t jpegReader(void* arg, size_t index, uint8_t* buf, size_t len) {
    const auto* ctx = static_cast<const DecodeContext*>(arg);
    if (index >= ctx->length) return 0;
    if (index + len > ctx->length) len = ctx->length - index;
    if (buf != nullptr) std::memcpy(buf, ctx->source + index, len);
    return len;
}

/** Receives decoded RGB888 blocks and writes their luminance into the grid. */
bool jpegWriter(void* arg, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t* data) {
    if (data == nullptr) return true;  // start/end-of-image notification
    auto* ctx = static_cast<DecodeContext*>(arg);
    for (uint16_t j = 0; j < h; ++j) {
        const uint16_t py = y + j;
        if (py >= ctx->height) break;
        const uint8_t* rgb = data + static_cast<size_t>(j) * w * 3;
        uint8_t* row = ctx->gray + static_cast<size_t>(py) * ctx->width;
        for (uint16_t i = 0; i < w; ++i, rgb += 3) {
            const uint16_t px = x + i;
            if (px >= ctx->width) continue;
            // ITU-R BT.601 luma in 8.8 fixed point: 0.299 R + 0.587 G + 0.114 B.
            row[px] = static_cast<uint8_t>((77U * rgb[0] + 150U * rgb[1] + 29U * rgb[2]) >> 8);
        }
    }
    return true;
}

/** Maps a decode factor of 1, 2, 4 or 8 to the jpg_scale_t enum. */
jpg_scale_t toJpegScale(uint8_t factor) {
    switch (factor) {
        case 8:
            return JPG_SCALE_8X;
        case 4:
            return JPG_SCALE_4X;
        case 2:
            return JPG_SCALE_2X;
        default:
            return JPG_SCALE_NONE;
    }
}

class LockGuard {
public:
    explicit LockGuard(SemaphoreHandle_t m) : m_(m) { xSemaphoreTake(m_, portMAX_DELAY); }
    ~LockGuard() { xSemaphoreGive(m_); }
    LockGuard(const LockGuard&) = delete;
    LockGuard& operator=(const LockGuard&) = delete;

private:
    SemaphoreHandle_t m_;
};

}  // namespace

VisionPipeline::VisionPipeline() = default;

VisionPipeline::~VisionPipeline() {
    if (task_ != nullptr) vTaskDelete(task_);
    if (jpegBuffer_ != nullptr) heap_caps_free(jpegBuffer_);
    if (mutex_ != nullptr) vSemaphoreDelete(mutex_);
}

bool VisionPipeline::begin(const AppSettings& settings) {
    // Created here rather than in the constructor: the pipeline is a global, and
    // FreeRTOS objects should not be created during static initialisation.
    if (mutex_ == nullptr) mutex_ = xSemaphoreCreateMutex();
    if (mutex_ == nullptr || task_ != nullptr) return false;

    const uint16_t frameW = CameraDriver::frameWidth();
    const uint16_t frameH = CameraDriver::frameHeight();
    uint8_t factor = 1;
    while (factor < 8 && frameW / (factor * 2) >= config::kDetectionGridTargetWidth) {
        factor = static_cast<uint8_t>(factor * 2);
    }
    gridScale_ = factor;
    jpegScale_ = static_cast<uint8_t>(toJpegScale(factor));
    gridWidth_ = static_cast<uint16_t>(frameW / factor);
    gridHeight_ = static_cast<uint16_t>(frameH / factor);
    gray_.assign(static_cast<size_t>(gridWidth_) * gridHeight_, 0);

    if (!detector_.begin(gridWidth_, gridHeight_)) {
        ESP_LOGE(kTag, "detector init failed for %ux%u", gridWidth_, gridHeight_);
        return false;
    }
    {
        LockGuard lock(mutex_);
        settings_ = settings;
        settingsDirty_ = true;
        snapshot_.frameWidth = frameW;
        snapshot_.frameHeight = frameH;
        snapshot_.gridWidth = gridWidth_;
        snapshot_.gridHeight = gridHeight_;
    }
    ESP_LOGI(kTag, "frame %ux%u, detection grid %ux%u (1/%u)", frameW, frameH, gridWidth_,
             gridHeight_, gridScale_);

    const BaseType_t ok =
        xTaskCreatePinnedToCore(&VisionPipeline::taskEntry, "vision", config::kVisionTaskStack,
                                this, config::kVisionTaskPriority, &task_, config::kVisionTaskCore);
    return ok == pdPASS;
}

void VisionPipeline::applySettings(const AppSettings& settings) {
    LockGuard lock(mutex_);
    settings_ = settings;
    settingsDirty_ = true;
}

AppSettings VisionPipeline::settings() const {
    LockGuard lock(mutex_);
    return settings_;
}

PipelineSnapshot VisionPipeline::snapshot() const {
    LockGuard lock(mutex_);
    return snapshot_;
}

bool VisionPipeline::copyLatestJpeg(std::vector<uint8_t>& out, uint32_t& frameId) const {
    LockGuard lock(mutex_);
    if (jpegLength_ == 0 || snapshot_.frameId == frameId) return false;
    out.resize(jpegLength_);
    std::memcpy(out.data(), jpegBuffer_, jpegLength_);
    frameId = snapshot_.frameId;
    return true;
}

void VisionPipeline::requestBackgroundReset() {
    LockGuard lock(mutex_);
    resetRequested_ = true;
}

bool VisionPipeline::calibrate(float knownDistanceM, float& focalPx) {
    LockGuard lock(mutex_);
    if (snapshot_.objectCount == 0) return false;
    const float focal = vision::DistanceEstimator::focalFromCalibration(
        snapshot_.objects[0].width, knownDistanceM, settings_.distance.objectWidthM);
    if (focal <= 0.0f) return false;
    settings_.distance.focalLengthPx = focal;
    settings_.sanitize();
    settingsDirty_ = true;
    focalPx = settings_.distance.focalLengthPx;
    return true;
}

void VisionPipeline::taskEntry(void* arg) {
    static_cast<VisionPipeline*>(arg)->run();
}

bool VisionPipeline::decodeToGray(const uint8_t* jpeg, size_t length) {
    DecodeContext ctx{jpeg, length, gray_.data(), gridWidth_, gridHeight_};
    return esp_jpg_decode(length, static_cast<jpg_scale_t>(jpegScale_), &jpegReader, &jpegWriter,
                          &ctx) == ESP_OK;
}

void VisionPipeline::publish(const PipelineSnapshot& snap, const uint8_t* jpeg, size_t length) {
    LockGuard lock(mutex_);
    if (length > jpegCapacity_) {
        if (jpegBuffer_ != nullptr) heap_caps_free(jpegBuffer_);
        const size_t capacity = length + 8 * 1024;  // headroom avoids frequent reallocation
        jpegBuffer_ =
            static_cast<uint8_t*>(heap_caps_malloc(capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (jpegBuffer_ == nullptr) {
            jpegBuffer_ = static_cast<uint8_t*>(heap_caps_malloc(capacity, MALLOC_CAP_8BIT));
        }
        jpegCapacity_ = (jpegBuffer_ != nullptr) ? capacity : 0;
    }
    if (jpegBuffer_ != nullptr) {
        std::memcpy(jpegBuffer_, jpeg, length);
        jpegLength_ = length;
    } else {
        jpegLength_ = 0;
    }
    const uint32_t nextId = snapshot_.frameId + 1;
    snapshot_ = snap;
    snapshot_.frameId = nextId;
}

void VisionPipeline::run() {
    AppSettings active;
    uint32_t lastFrameMs = 0;
    float fps = 0.0f;

    for (;;) {
        const uint32_t loopStart = millis();

        {
            LockGuard lock(mutex_);
            if (settingsDirty_) {
                active = settings_;
                detector_.setConfig(active.detector);
                estimator_.setConfig(active.distance);
                settingsDirty_ = false;
            }
            if (resetRequested_) {
                detector_.reset();
                estimator_.reset();
                resetRequested_ = false;
            }
        }

        camera_fb_t* fb = esp_camera_fb_get();
        if (fb == nullptr) {
            ESP_LOGW(kTag, "frame capture failed");
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        const uint32_t timestamp = millis();
        const uint32_t t0 = micros();

        PipelineSnapshot snap;
        snap.timestampMs = timestamp;
        snap.frameWidth = static_cast<uint16_t>(fb->width);
        snap.frameHeight = static_cast<uint16_t>(fb->height);
        snap.gridWidth = gridWidth_;
        snap.gridHeight = gridHeight_;

        if (fb->format == PIXFORMAT_JPEG && decodeToGray(fb->buf, fb->len)) {
            vision::BoundingBox boxes[config::kMaxObjects];
            const size_t count = detector_.process(gray_.data(), boxes, config::kMaxObjects);
            snap.objectCount = static_cast<uint8_t>(count);
            for (size_t i = 0; i < count; ++i) snap.objects[i] = boxes[i].scaled(gridScale_);
            snap.foregroundRatio = detector_.lastForegroundRatio();
            snap.primary = (count > 0) ? estimator_.update(snap.objects[0].width, timestamp)
                                       : estimator_.markMissing();
        } else {
            ESP_LOGW(kTag, "JPEG decode failed (%u bytes)", static_cast<unsigned>(fb->len));
            snap.primary = estimator_.markMissing();
        }
        snap.processingUs = micros() - t0;

        if (lastFrameMs != 0 && timestamp > lastFrameMs) {
            const float instant = 1000.0f / static_cast<float>(timestamp - lastFrameMs);
            fps = (fps == 0.0f) ? instant : fps * 0.9f + instant * 0.1f;
        }
        lastFrameMs = timestamp;
        snap.fps = fps;

        publish(snap, fb->buf, fb->len);
        esp_camera_fb_return(fb);

        const uint32_t elapsed = millis() - loopStart;
        const uint32_t wait =
            (elapsed < config::kMinFramePeriodMs) ? (config::kMinFramePeriodMs - elapsed) : 1;
        vTaskDelay(pdMS_TO_TICKS(wait));
    }
}
