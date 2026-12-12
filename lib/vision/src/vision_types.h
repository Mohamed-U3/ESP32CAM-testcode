/**
 * @file vision_types.h
 * @brief Plain data types shared by the hardware-independent vision library.
 *
 * Nothing in this file depends on Arduino or ESP-IDF, so the whole `vision`
 * library can be compiled and unit-tested on a desktop machine
 * (`pio test -e native`).
 */
#pragma once

#include <cstdint>

/**
 * @namespace vision
 * @brief Hardware-independent image processing and distance estimation.
 */
namespace vision {

/**
 * @brief Axis-aligned bounding box of a detected object.
 *
 * Coordinates are expressed in the pixel grid of the image the box was
 * produced from (top-left origin, x to the right, y downwards).
 */
struct BoundingBox {
    uint16_t x = 0;           ///< Left edge (inclusive).
    uint16_t y = 0;           ///< Top edge (inclusive).
    uint16_t width = 0;       ///< Width in pixels (>= 1 for a valid box).
    uint16_t height = 0;      ///< Height in pixels (>= 1 for a valid box).
    uint32_t pixelCount = 0;  ///< Number of foreground pixels inside the blob.

    /** @return Area of the rectangle in pixels (width x height). */
    uint32_t area() const { return static_cast<uint32_t>(width) * height; }

    /** @return Horizontal centre of the box. */
    float centerX() const { return x + width * 0.5f; }

    /** @return Vertical centre of the box. */
    float centerY() const { return y + height * 0.5f; }

    /**
     * @brief Returns a copy of this box scaled by an integer factor.
     *
     * Used to map boxes found on the down-scaled detection grid back to the
     * full camera frame. @c pixelCount is scaled by `factor * factor`.
     *
     * @param factor Scale factor (e.g. 8 for an 80x60 grid of a 640x480 frame).
     * @return The scaled bounding box.
     */
    BoundingBox scaled(uint16_t factor) const {
        BoundingBox b;
        b.x = static_cast<uint16_t>(x * factor);
        b.y = static_cast<uint16_t>(y * factor);
        b.width = static_cast<uint16_t>(width * factor);
        b.height = static_cast<uint16_t>(height * factor);
        b.pixelCount = pixelCount * factor * factor;
        return b;
    }
};

}  // namespace vision
