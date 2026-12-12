/**
 * @file motion_detector.h
 * @brief Background-subtraction object detector for small grayscale frames.
 *
 * The detector keeps a running-average background model and marks pixels
 * that differ from it as foreground. Foreground pixels are cleaned with a
 * 3x3 dilation and grouped into objects with 8-connected component labelling
 * (two-pass, union-find). Each object comes back as a vision::BoundingBox.
 *
 * It is designed for the ESP32: integer-only arithmetic in the hot path,
 * all memory allocated once in begin(), and O(width x height) per frame.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "vision_types.h"

namespace vision {

/**
 * @brief Tunable parameters of the MotionDetector.
 */
struct MotionDetectorConfig {
    /** Minimum absolute grey-level difference (0-255) for a pixel to count as foreground. */
    uint8_t diffThreshold = 25;

    /**
     * Background learning rate for background pixels, as a power of two:
     * alpha = 1 / 2^shift. 4 gives alpha = 1/16 (adapts in about one second at 15 fps).
     */
    uint8_t backgroundLearnShift = 4;

    /**
     * Learning rate for foreground pixels (alpha = 1 / 2^shift). Kept much slower
     * so a stationary object is absorbed into the background only after a while.
     */
    uint8_t foregroundLearnShift = 8;

    /** Blobs with fewer foreground pixels than this are discarded as noise. */
    uint16_t minBlobPixels = 6;

    /**
     * If more than this fraction of the frame turns foreground at once, it is
     * treated as a global change (lights switched, camera moved) and the
     * background is re-initialised instead of reporting a giant object.
     */
    float globalChangeRatio = 0.60f;

    /** Apply a 3x3 dilation to merge fragmented blobs. */
    bool dilate = true;
};

/**
 * @brief Detects moving or newly appearing objects in a stream of grayscale frames.
 *
 * Typical usage:
 * @code
 * vision::MotionDetector detector;
 * detector.begin(80, 60);
 * vision::BoundingBox boxes[8];
 * size_t n = detector.process(grayPixels, boxes, 8);
 * @endcode
 *
 * @note Not thread-safe. Call it from a single task.
 */
class MotionDetector {
public:
    /** Largest supported frame (width x height), limited by 16-bit labels. */
    static constexpr uint32_t kMaxPixels = 65535;

    /**
     * @brief Constructs a detector. Call begin() before processing frames.
     * @param config Initial configuration.
     */
    explicit MotionDetector(const MotionDetectorConfig& config = MotionDetectorConfig());

    /**
     * @brief Allocates internal buffers for the given frame size.
     *
     * Calling begin() again with another size reallocates and resets the model.
     *
     * @param width  Frame width in pixels (> 0).
     * @param height Frame height in pixels (> 0).
     * @return `true` on success, `false` if the size is zero or exceeds #kMaxPixels.
     */
    bool begin(uint16_t width, uint16_t height);

    /**
     * @brief Processes one frame and returns the detected objects.
     *
     * The first frame after begin() or reset() only initialises the background
     * and always returns 0.
     *
     * @param gray   Pointer to `width * height` 8-bit luminance pixels, row-major.
     * @param out    Output array that receives up to @p maxOut boxes, sorted by
     *               decreasing pixel count (largest object first).
     * @param maxOut Capacity of @p out.
     * @return Number of boxes written to @p out.
     */
    size_t process(const uint8_t* gray, BoundingBox* out, size_t maxOut);

    /** @brief Discards the background model; the next frame becomes the new background. */
    void reset();

    /**
     * @brief Replaces the configuration. Takes effect on the next frame.
     * @param config New configuration.
     */
    void setConfig(const MotionDetectorConfig& config) { config_ = config; }

    /** @return The active configuration. */
    const MotionDetectorConfig& config() const { return config_; }

    /** @return Frame width given to begin(). */
    uint16_t width() const { return width_; }

    /** @return Frame height given to begin(). */
    uint16_t height() const { return height_; }

    /** @return `true` once the background model has been initialised. */
    bool hasBackground() const { return primed_; }

    /** @return Fraction (0-1) of foreground pixels in the last processed frame. */
    float lastForegroundRatio() const { return lastForegroundRatio_; }

    /**
     * @brief Foreground mask from the last frame (0 = background, 255 = foreground).
     * @return Pointer to `width * height` bytes, or `nullptr` before begin().
     */
    const uint8_t* foregroundMask() const { return mask_.empty() ? nullptr : mask_.data(); }

private:
    /** Running bounding box of a connected component. */
    struct Blob {
        uint16_t minX, minY, maxX, maxY;
        uint32_t count;
    };

    void primeBackground(const uint8_t* gray);
    uint32_t buildMask(const uint8_t* gray);
    void updateBackground(const uint8_t* gray);
    void dilateMask();
    size_t labelAndExtract(BoundingBox* out, size_t maxOut);
    uint16_t findRoot(uint16_t label);
    void unite(uint16_t a, uint16_t b);

    MotionDetectorConfig config_;
    uint16_t width_ = 0;
    uint16_t height_ = 0;
    bool primed_ = false;
    float lastForegroundRatio_ = 0.0f;

    std::vector<uint16_t> background_;  ///< Background in Q8.8 fixed point.
    std::vector<uint8_t> mask_;         ///< Foreground mask (0/255).
    std::vector<uint8_t> scratch_;      ///< Temporary buffer for dilation.
    std::vector<uint16_t> labels_;      ///< Per-pixel component labels.
    std::vector<uint16_t> parent_;      ///< Union-find parent table.
    std::vector<uint16_t> rootToBlob_;  ///< Map from root label to blob index.
    std::vector<Blob> blobs_;           ///< Blobs found in the current frame.
};

}  // namespace vision
