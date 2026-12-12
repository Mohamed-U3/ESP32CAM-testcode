/**
 * @file vision_pipeline.h
 * @brief Capture -> decode -> detect -> estimate distance, running in its own FreeRTOS task.
 */
#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "app_config.h"
#include "distance_estimator.h"
#include "motion_detector.h"
#include "settings_store.h"
#include "vision_types.h"

/**
 * @brief Consistent copy of the most recent pipeline results.
 *
 * All boxes are in **camera frame coordinates** (e.g. 0-639 x 0-479 at VGA).
 */
struct PipelineSnapshot {
    uint32_t frameId = 0;          ///< Increments with every processed frame.
    uint32_t timestampMs = 0;      ///< millis() when the frame was captured.
    float fps = 0.0f;              ///< Smoothed processing rate.
    uint32_t processingUs = 0;     ///< Time spent decoding and detecting the last frame.
    uint16_t frameWidth = 0;       ///< Camera frame width.
    uint16_t frameHeight = 0;      ///< Camera frame height.
    uint16_t gridWidth = 0;        ///< Detection grid width.
    uint16_t gridHeight = 0;       ///< Detection grid height.
    float foregroundRatio = 0.0f;  ///< Fraction of the grid marked foreground.
    uint8_t objectCount = 0;       ///< Number of valid entries in #objects.
    vision::BoundingBox objects[config::kMaxObjects];  ///< Detected objects, largest first.
    vision::DistanceReading primary;                   ///< Distance reading of the largest object.
};

/**
 * @brief Owns the vision task and shares its results with the web server.
 *
 * Producer: the vision task, pinned to config::kVisionTaskCore.
 * Consumers: HTTP handlers, which call snapshot() and copyLatestJpeg().
 * A FreeRTOS mutex protects all shared state.
 */
class VisionPipeline {
public:
    /** @brief Creates an idle pipeline. Call begin() to start it. */
    VisionPipeline();
    /** @brief Stops the vision task and frees its buffers. */
    ~VisionPipeline();
    // All other methods may only be called after begin() returned true.

    VisionPipeline(const VisionPipeline&) = delete;
    VisionPipeline& operator=(const VisionPipeline&) = delete;

    /**
     * @brief Starts the vision task.
     * @param settings Initial settings.
     * @return `true` if the task was created.
     */
    bool begin(const AppSettings& settings);

    /**
     * @brief Applies new settings; the task picks them up on its next frame.
     * @param settings The settings to apply.
     */
    void applySettings(const AppSettings& settings);

    /** @return A copy of the current settings. */
    AppSettings settings() const;

    /** @return A consistent copy of the latest results. */
    PipelineSnapshot snapshot() const;

    /**
     * @brief Copies the latest JPEG frame.
     * @param[out] out     Receives the JPEG bytes (resized as needed).
     * @param[in,out] frameId On input, the last frame the caller has; on output, the returned
     * frame.
     * @return `true` if a frame newer than @p frameId was copied.
     */
    bool copyLatestJpeg(std::vector<uint8_t>& out, uint32_t& frameId) const;

    /** @brief Asks the task to rebuild the background model on the next frame. */
    void requestBackgroundReset();

    /**
     * @brief Calibrates the focal length with the current largest object.
     *
     * Place the reference object (of width AppSettings::distance.objectWidthM)
     * at @p knownDistanceM, wait until it is detected, then call this.
     *
     * @param knownDistanceM True distance to the object in metres.
     * @param[out] focalPx   The new focal length in pixels.
     * @return `true` on success; `false` if no object is detected or the input is invalid.
     */
    bool calibrate(float knownDistanceM, float& focalPx);

private:
    static void taskEntry(void* arg);
    void run();
    bool decodeToGray(const uint8_t* jpeg, size_t length);
    void publish(const PipelineSnapshot& snap, const uint8_t* jpeg, size_t length);

    mutable SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t task_ = nullptr;

    // Shared state (guarded by mutex_).
    AppSettings settings_;
    bool settingsDirty_ = false;
    bool resetRequested_ = false;
    PipelineSnapshot snapshot_;
    uint8_t* jpegBuffer_ = nullptr;
    size_t jpegCapacity_ = 0;
    size_t jpegLength_ = 0;

    // Task-local state (used only by the vision task).
    vision::MotionDetector detector_;
    vision::DistanceEstimator estimator_;
    std::vector<uint8_t> gray_;
    uint16_t gridWidth_ = 0;
    uint16_t gridHeight_ = 0;
    uint8_t gridScale_ = 1;
    uint8_t jpegScale_ = 0;  ///< jpg_scale_t value
};
